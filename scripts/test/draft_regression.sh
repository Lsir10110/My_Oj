#!/bin/bash
# M4-4a / A1 草稿接口回归（自包含；复用 regress01 / admin01 测试账号，缺失时用已有哈希重建）
#
# 覆盖：未登录 401、非法 JSON/题号/语言/超长正文、题目不存在 404、保存/读取/覆盖、
#       默认 cpp、双语言隔离、删除只影响当前语言、限频按语言隔离、用户隔离、
#       64KB 与 128KB 边界、600 份配额、封禁 403、no-store 响应头。
# 用法：bash scripts/test/draft_regression.sh
# 前提：oj_server 在 $OJ_BASE（默认 http://127.0.0.1:8080），数据库连接见 db_env.sh。
# 说明：脚本只在 user_draft 里操作测试账号的行，结束时清理，不删除账号本人。
set -u

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BASE="${OJ_BASE:-http://127.0.0.1:8080}"
. "$ROOT/scripts/test/db_env.sh"

PASS=0; FAIL=0
ok()    { PASS=$((PASS+1)); printf '[ OK ] %s\n' "$1"; }
bad()   { FAIL=$((FAIL+1)); printf '[FAIL] %s\n' "$1"; }
item()  { ITEM_NAME="$1"; ITEM_BAD=0; ITEM_DETAIL=""; }
sub()   { if [ "$2" = "$3" ]; then :; else ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - $1（期望 $3，实际 $2）"; fi; }
subq()  { if [ "$2" = "$3" ]; then :; else ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - $1（期望 $3，实际 $2）"; fi; }
finish() { if [ "$ITEM_BAD" -eq 0 ]; then ok "$ITEM_NAME"; else bad "$ITEM_NAME"; printf '%b\n' "$ITEM_DETAIL"; fi; }

TAG="__a1draft_$$"
USER=regress01; ADMIN=admin01; PASSWD=Test12345
TMP=/tmp/oj_draft_check.$$
UJAR="$TMP.user.jar"; AJAR="$TMP.admin.jar"
BODY="$TMP.body.json"; PAGE="$TMP.page.html"
CODE_FILE="$TMP.code.txt"; BIG_FILE="$TMP.big.txt"; HUGE_FILE="$TMP.huge.txt"
cleanup() {
    mysql_oj -N -B -e "DELETE FROM user_draft WHERE user_id IN (SELECT id FROM user WHERE username IN ('$USER','$ADMIN'))" 2>/dev/null
    mysql_oj -N -B -e "UPDATE user SET status=0 WHERE username='$ADMIN'" 2>/dev/null
    rm -f "$TMP".* 2>/dev/null
}
trap cleanup EXIT

curl -s -m 3 -o /dev/null "$BASE/api/draft/13" || { echo "[STOP] $BASE 不可达"; exit 1; }
cleanup >/dev/null 2>&1

# ---------- 准备账号（复用密码哈希；仅用于登录，不删账号） ----------
HASH=$(mysql_oj -N -B -e "SELECT password_hash FROM user WHERE username IN ('admin01','regress01') AND password_hash<>'' LIMIT 1" 2>/dev/null)
[ -n "$HASH" ] || { echo "[STOP] 找不到可复用的测试账号密码哈希"; exit 1; }
mysql_oj -N -B -e "INSERT INTO user (username,password_hash,role,status) VALUES ('$USER','$HASH',0,0) ON DUPLICATE KEY UPDATE role=0,status=0" 2>/dev/null
mysql_oj -N -B -e "INSERT INTO user (username,password_hash,role,status) VALUES ('$ADMIN','$HASH',0,0) ON DUPLICATE KEY UPDATE status=0" 2>/dev/null
USER_ID=$(mysql_oj -N -B -e "SELECT id FROM user WHERE username='$USER'")
ADMIN_ID=$(mysql_oj -N -B -e "SELECT id FROM user WHERE username='$ADMIN'")
[ -n "$USER_ID" ] && [ -n "$ADMIN_ID" ] || { echo "[STOP] 测试账号创建失败"; exit 1; }

login() { # jar user -> 0=ok
    local code
    code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' -c "$1" -H 'Content-Type: application/json' \
        -d "{\"username\":\"$2\",\"password\":\"$PASSWD\"}" "$BASE/login")
    [ "$code" = "200" ]
}
login "$UJAR" "$USER" || { echo "[STOP] $USER 登录失败"; exit 1; }
login "$AJAR" "$ADMIN" || { echo "[STOP] $ADMIN 登录失败"; exit 1; }

# 取请求体：$1=method $2=path $3=jar(可空) $4=body(可空) → 打印 http code，响应写到 $BODY
req() {
    local method=$1 path=$2 jar=$3 data=$4 code
    if [ -n "$data" ]; then
        if [ -n "$jar" ]; then
            code=$(curl -s -m 5 -X "$method" -b "$jar" -o "$BODY" -w '%{http_code}' \
                -H 'Content-Type: application/json' --data-binary "$data" "$BASE$path")
        else
            code=$(curl -s -m 5 -X "$method" -o "$BODY" -w '%{http_code}' \
                -H 'Content-Type: application/json' --data-binary "$data" "$BASE$path")
        fi
    else
        if [ -n "$jar" ]; then
            code=$(curl -s -m 5 -X "$method" -b "$jar" -o "$BODY" -w '%{http_code}' "$BASE$path")
        else
            code=$(curl -s -m 5 -X "$method" -o "$BODY" -w '%{http_code}' "$BASE$path")
        fi
    fi
    echo "$code"
}
json_code() { python3 -c 'import json,sys;print(json.load(open(sys.argv[1])).get("code"))' "$BODY" 2>/dev/null || echo "?"; }
json_field() { python3 -c 'import json,sys
try: print(json.load(open(sys.argv[1]))["data"].get(sys.argv[2]))
except Exception: print("?")' "$BODY" "$1" 2>/dev/null || echo "?"; }

# ---------- 1) 未登录：GET/POST/DELETE 均 401 ----------
item "未登录读写草稿被拒（401/4001）"
code=$(req GET "/api/draft/13?language=python3" "" "")
sub "GET 状态码" "$code" "401"
subq "GET code" "$(json_code)" "4001"
code=$(req POST "/api/draft/13?language=python3" "" '{"code":"int main(){}"}')
sub "POST 状态码" "$code" "401"
code=$(req DELETE "/api/draft/13?language=python3" "" "")
sub "DELETE 状态码" "$code" "401"
finish

# ---------- 2) 无草稿时 GET 返回 exists=false，且回显语言 ----------
item "无草稿：GET 200/0、exists=false、缺省语言 cpp"
code=$(req GET "/api/draft/15" "$UJAR" "")
sub "状态码" "$code" "200"
subq "code" "$(json_code)" "0"
subq "exists" "$(json_field exists)" "False"
subq "缺省 language" "$(json_field language)" "cpp"
code=$(req GET "/api/draft/15?language=python3" "$UJAR" "")
sub "python3 状态码" "$code" "200"
subq "python3 language" "$(json_field language)" "python3"
finish

# ---------- 3) 非法 JSON / 非法题号 / 非法语言 → 400 ----------
item "非法 JSON、题号与语言返回 400"
code=$(req POST "/api/draft/13" "$UJAR" 'not-json')
sub "非法 JSON" "$code" "400"
subq "code" "$(json_code)" "1003"
code=$(req POST "/api/draft/13" "$UJAR" '{"code":123}')
sub "code 非字符串" "$code" "400"
code=$(req POST "/api/draft/abc" "$UJAR" '{"code":"x"}')
sub "非数字题号路由" "$code" "404"
code=$(req GET "/api/draft/13?language=ruby" "$UJAR" "")
sub "非法语言 GET" "$code" "400"
subq "非法语言 code" "$(json_code)" "1006"
code=$(req POST "/api/draft/13?language=java" "$UJAR" '{"code":"x"}')
sub "非法语言 POST" "$code" "400"
subq "非法语言 POST code" "$(json_code)" "1006"
code=$(req DELETE "/api/draft/13?language=ruby" "$UJAR" "")
sub "非法语言 DELETE" "$code" "400"
finish

# ---------- 4) 题目不存在 → 404/1004 ----------
item "题目不存在：404/1004"
code=$(req POST "/api/draft/999999?language=python3" "$UJAR" '{"code":"x"}')
sub "状态码" "$code" "404"
subq "code" "$(json_code)" "1004"
finish

# ---------- 5) 保存 C++ + 读取（含中文/引号/换行转义） ----------
item "保存 C++ 草稿并可原样读回（UTF-8/引号/换行）"
printf '%s' '#include <iostream>
int main() {
    std::cout << "你好，OJ" << std::endl;   // 草稿
    return 0;
}' >"$CODE_FILE"
python3 -c 'import json,sys; print(json.dumps({"code": open(sys.argv[1]).read()}))' "$CODE_FILE" >"$TMP.req.json"
code=$(req POST "/api/draft/13" "$UJAR" "$(cat "$TMP.req.json")")
sub "保存状态码" "$code" "200"
subq "返回 code" "$(json_code)" "0"
subq "返回 language" "$(json_field language)" "cpp"
code=$(req GET "/api/draft/13" "$UJAR" "")
sub "读取状态码" "$code" "200"
subq "exists" "$(json_field exists)" "True"
if python3 -c 'import json,sys
d=json.load(open(sys.argv[1]))["data"]
ok = d.get("code")==open(sys.argv[2]).read() and d.get("number")==13 and d.get("language")=="cpp"
sys.exit(0 if ok else 1)' "$BODY" "$CODE_FILE"; then :; else ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - C++ 草稿正文/题号/语言回读不一致"; fi
finish

# ---------- 6) 同一题写 Python：两语言互不覆盖 ----------
item "同一题 C++/Python 双语言隔离"
sleep 1.1
code=$(req POST "/api/draft/13?language=python3" "$UJAR" '{"code":"print(\"hello from python\")"}')
sub "保存 Python" "$code" "200"
subq "返回 language" "$(json_field language)" "python3"
code=$(req GET "/api/draft/13?language=python3" "$UJAR" "")
subq "Python exists" "$(json_field exists)" "True"
if python3 -c 'import json,sys
d=json.load(open(sys.argv[1]))["data"]
sys.exit(0 if d.get("code")=="print(\"hello from python\")" and d.get("language")=="python3" else 1)' "$BODY"; then :; else ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - Python 草稿回读不一致"; fi
code=$(req GET "/api/draft/13" "$UJAR" "")
subq "C++ exists" "$(json_field exists)" "True"
if python3 -c 'import json,sys
d=json.load(open(sys.argv[1]))["data"]
sys.exit(0 if d.get("code")==open(sys.argv[2]).read() and d.get("language")=="cpp" else 1)' "$BODY" "$CODE_FILE"; then :; else ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - 写 Python 后 C++ 草稿被覆盖"; fi
finish

# ---------- 7) 旧请求不带 language：默认 cpp，且不动 Python ----------
item "旧请求缺省 cpp：只覆盖 C++，Python 保留"
sleep 1.1
code=$(req POST "/api/draft/13" "$UJAR" '{"code":"legacy-default-cpp"}')
sub "状态码" "$code" "200"
subq "返回 language" "$(json_field language)" "cpp"
code=$(req GET "/api/draft/13" "$UJAR" "")
if python3 -c 'import json,sys
d=json.load(open(sys.argv[1]))["data"]
sys.exit(0 if d.get("code")=="legacy-default-cpp" and d.get("language")=="cpp" else 1)' "$BODY"; then :; else ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - 缺省语言未落到 cpp"; fi
code=$(req GET "/api/draft/13?language=python3" "$UJAR" "")
if python3 -c 'import json,sys
d=json.load(open(sys.argv[1]))["data"]
sys.exit(0 if d.get("code")=="print(\"hello from python\")" else 1)' "$BODY"; then :; else ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - 旧请求覆盖了 Python 草稿"; fi
finish

# ---------- 8) 限频：同一题同一语言 1 秒内重复保存 429；不同语言不串 ----------
item "限频按 用户+题号+语言 隔离"
sleep 1.1
code=$(req POST "/api/draft/13" "$UJAR" '{"code":"rate-cpp"}')
sub "cpp 首次" "$code" "200"
code=$(req POST "/api/draft/13?language=python3" "$UJAR" '{"code":"rate-python"}')
sub "python 紧接保存" "$code" "200"
code=$(req POST "/api/draft/13" "$UJAR" '{"code":"rate-cpp-blocked"}')
sub "cpp 紧接再存" "$code" "429"
subq "cpp 429 code" "$(json_code)" "4290"
code=$(req POST "/api/draft/13?language=python3" "$UJAR" '{"code":"rate-python-blocked"}')
sub "python 紧接再存" "$code" "429"
finish

# ---------- 9) 删除只影响当前语言 ----------
item "删除只清当前语言：C++ 删除后 Python 仍在"
code=$(req DELETE "/api/draft/13" "$UJAR" "")
sub "删除 C++" "$code" "200"
subq "deleted" "$(json_field deleted)" "True"
code=$(req GET "/api/draft/13" "$UJAR" "")
subq "C++ exists" "$(json_field exists)" "False"
code=$(req GET "/api/draft/13?language=python3" "$UJAR" "")
subq "Python exists" "$(json_field exists)" "True"
code=$(req DELETE "/api/draft/13?language=python3" "$UJAR" "")
sub "删除 Python" "$code" "200"
code=$(req DELETE "/api/draft/13?language=python3" "$UJAR" "")
sub "重复删除" "$code" "200"
code=$(req GET "/api/draft/13?language=python3" "$UJAR" "")
subq "Python 删除后 exists" "$(json_field exists)" "False"
finish

# ---------- 10) 限频按用户+题号隔离 ----------
item "不同题号可连续保存（限频不串题）"
sleep 1.1
code1=$(req POST "/api/draft/13?language=python3" "$UJAR" '{"code":"a"}')
code2=$(req POST "/api/draft/14?language=python3" "$UJAR" '{"code":"b"}')
sub "题号 13" "$code1" "200"
sub "题号 14" "$code2" "200"
finish

# ---------- 11) 用户隔离 ----------
item "草稿按用户隔离"
code=$(req GET "/api/draft/14?language=python3" "$AJAR" "")
sub "另一用户 GET 状态" "$code" "200"
subq "另一用户 exists" "$(json_field exists)" "False"
sleep 1.1
code=$(req POST "/api/draft/14?language=python3" "$AJAR" '{"code":"admin-draft"}')
sub "另一用户保存" "$code" "200"
code=$(req GET "/api/draft/14?language=python3" "$UJAR" "")
if python3 -c 'import json,sys
sys.exit(0 if json.load(open(sys.argv[1]))["data"].get("code")=="b" else 1)' "$BODY"; then :; else ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - 用户草稿被他人写入污染"; fi
finish

# ---------- 12) 64KB 边界与 128KB 请求体 ----------
item "64KB 正文上限：65537 字节拒绝"
python3 -c 'print("a"*65537, end="")' >"$BIG_FILE"
python3 -c 'import json,sys; print(json.dumps({"code": open(sys.argv[1]).read()}))' "$BIG_FILE" >"$TMP.big.json"
code=$(req POST "/api/draft/15?language=python3" "$UJAR" "$(cat "$TMP.big.json")")
sub "状态码" "$code" "400"
subq "code" "$(json_code)" "1002"
finish

item "128KB 请求体上限：413"
python3 -c 'print("b"*140000, end="")' >"$HUGE_FILE"
code=$(req POST "/api/draft/15?language=python3" "$UJAR" "@$HUGE_FILE")
sub "状态码" "$code" "413"
finish

# ---------- 13) 600 份配额（语言 × 题目） ----------
item "600 份配额：超额新题 400/1005，覆盖已有仍 200"
mysql_oj -N -B -e "DELETE FROM user_draft WHERE user_id=$ADMIN_ID" 2>/dev/null
VALUES=""
for i in $(seq 900001 900599); do VALUES="$VALUES($ADMIN_ID,'$i','cpp','x'),"; done
mysql_oj -N -B -e "INSERT IGNORE INTO user_draft (user_id,question_number,language,code) VALUES ${VALUES%,}" 2>/dev/null
N=$(mysql_oj -N -B -e "SELECT COUNT(*) FROM user_draft WHERE user_id=$ADMIN_ID")
sub "预置行数" "$N" "599"
sleep 1.1
# 第 600 份：真实题目 13 的 cpp（此时尚不存在该用户的草稿，允许落库）
code=$(req POST "/api/draft/13" "$AJAR" '{"code":"quota-base"}')
sub "到达上限前可保存" "$code" "200"
sleep 1.1
# 已到 600 份，再给新题 14 建草稿必须被拒
code=$(req POST "/api/draft/14" "$AJAR" '{"code":"over-quota"}')
sub "超额新题" "$code" "400"
subq "code" "$(json_code)" "1005"
if grep -q '600' "$BODY"; then :; else ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - 配额提示未带 600"; fi
sleep 1.1
# 覆盖已有 cpp 草稿仍允许
code=$(req POST "/api/draft/13" "$AJAR" '{"code":"overwrite-ok"}')
sub "覆盖已有 cpp" "$code" "200"
sleep 1.1
# 新语言仍算新草稿，达到上限应拒绝
code=$(req POST "/api/draft/13?language=python3" "$AJAR" '{"code":"over-quota-py"}')
sub "同题新语言也受配额" "$code" "400"
subq "新语言 code" "$(json_code)" "1005"
mysql_oj -N -B -e "DELETE FROM user_draft WHERE user_id=$ADMIN_ID" 2>/dev/null
finish

# ---------- 14) 封禁用户 403 ----------
item "封禁用户读写草稿：403/4003"
mysql_oj -N -B -e "UPDATE user SET status=1 WHERE id=$USER_ID" 2>/dev/null
code=$(req GET "/api/draft/13?language=python3" "$UJAR" "")
sub "GET 状态码" "$code" "403"
subq "code" "$(json_code)" "4003"
code=$(req POST "/api/draft/13?language=python3" "$UJAR" '{"code":"x"}')
sub "POST 状态码" "$code" "403"
mysql_oj -N -B -e "UPDATE user SET status=0 WHERE id=$USER_ID" 2>/dev/null
finish

# ---------- 15) 响应不缓存 ----------
item "草稿响应带 Cache-Control: no-store"
hdr=$(curl -s -m 5 -D - -o /dev/null -b "$UJAR" "$BASE/api/draft/13?language=python3" | tr -d '\r' | grep -i '^Cache-Control:' || true)
case "$hdr" in *no-store*) : ;; *) ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - 缺少 no-store（实际：${hdr:-无}）";; esac
finish

echo
echo "PASS=$PASS FAIL=$FAIL"
[ "$FAIL" -eq 0 ]
