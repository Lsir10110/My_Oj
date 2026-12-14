#!/bin/bash
# M4-4b / A2 题目状态回归（自包含；只造两个临时账号与两份临时题单，结束时清理）
#
# 覆盖：匿名"—"、登录状态（通过/尝试过）、AC 优先、仅草稿不显示状态、
#       保存/删除/切换语言草稿不改变状态、提交过（含在途、CE/SE/WA）即"尝试过"、
#       TESTQ 排除、账号隔离、题单完成度（只算 AC）、已下线条目、
#       题库/题目页/题单页/首页接口、分页状态、无"未开始"文案。
# 用法：bash scripts/test/problem_status_regression.sh
# 前提：oj_server 在 $OJ_BASE（默认 http://127.0.0.1:8080），数据库连接见 db_env.sh。
set -u

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BASE="${OJ_BASE:-http://127.0.0.1:8080}"
. "$ROOT/scripts/test/db_env.sh"

PASS=0; FAIL=0
ok()    { PASS=$((PASS+1)); printf '[ OK ] %s\n' "$1"; }
bad()   { FAIL=$((FAIL+1)); printf '[FAIL] %s\n' "$1"; }
item()  { ITEM_NAME="$1"; ITEM_BAD=0; ITEM_DETAIL=""; }
sub()   { if [ "$2" = "$3" ]; then :; else ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - $1（期望 $3，实际 $2）"; fi; }
finish() { if [ "$ITEM_BAD" -eq 0 ]; then ok "$ITEM_NAME"; else bad "$ITEM_NAME"; printf '%b\n' "$ITEM_DETAIL"; fi; }

U1=statusu1; U2=statusu2; PASSWD=Test12345
TAG="__m44b_$$"
TMP=/tmp/oj_status_check.$$
J1="$TMP.u1.jar"; J2="$TMP.u2.jar"
PAGE="$TMP.page.html"; JSON="$TMP.body.json"; TMPL="$TMP.tpl.html"

cleanup() {
    local ids setids
    ids=$(mysql_oj -N -B -e "SELECT id FROM user WHERE username IN ('$U1','$U2')" 2>/dev/null | tr '\n' ',' | sed 's/,$//')
    [ -n "$ids" ] && mysql_oj -N -B -e "DELETE FROM user_draft WHERE user_id IN ($ids)" 2>/dev/null
    [ -n "$ids" ] && mysql_oj -N -B -e "DELETE FROM submission WHERE user_id IN ($ids) AND question_number<>'TESTQ'" 2>/dev/null
    [ -n "$ids" ] && mysql_oj -N -B -e "DELETE FROM submission WHERE user_id IN ($ids)" 2>/dev/null
    setids=$(mysql_oj -N -B -e "SELECT id FROM problem_set WHERE title LIKE '${TAG}%'" 2>/dev/null | tr '\n' ',' | sed 's/,$//')
    [ -n "$setids" ] && mysql_oj -N -B -e "DELETE FROM problem_set_item WHERE set_id IN ($setids)" 2>/dev/null
    [ -n "$setids" ] && mysql_oj -N -B -e "DELETE FROM problem_set WHERE id IN ($setids)" 2>/dev/null
    [ -n "$ids" ] && mysql_oj -N -B -e "DELETE FROM user WHERE id IN ($ids)" 2>/dev/null
    rm -f "$TMP".* 2>/dev/null
}
trap cleanup EXIT

curl -s -m 3 -o /dev/null "$BASE/" || { echo "[STOP] $BASE 不可达"; exit 1; }
cleanup >/dev/null 2>&1

# ---------- 准备账号与题目 ----------
HASH=$(mysql_oj -N -B -e "SELECT password_hash FROM user WHERE username IN ('admin01','regress01') AND password_hash<>'' LIMIT 1" 2>/dev/null)
[ -n "$HASH" ] || { echo "[STOP] 找不到可复用的测试账号密码哈希"; exit 1; }
mysql_oj -N -B -e "INSERT INTO user (username,password_hash,role,status) VALUES ('$U1','$HASH',0,0) ON DUPLICATE KEY UPDATE role=0,status=0" 2>/dev/null
mysql_oj -N -B -e "INSERT INTO user (username,password_hash,role,status) VALUES ('$U2','$HASH',0,0) ON DUPLICATE KEY UPDATE role=0,status=0" 2>/dev/null
U1_ID=$(mysql_oj -N -B -e "SELECT id FROM user WHERE username='$U1'")
U2_ID=$(mysql_oj -N -B -e "SELECT id FROM user WHERE username='$U2'")
[ -n "$U1_ID" ] && [ -n "$U2_ID" ] || { echo "[STOP] 测试账号创建失败"; exit 1; }
P1=$(mysql_oj -N -B -e "SELECT number FROM problem WHERE status=0 ORDER BY number LIMIT 1" 2>/dev/null)
P2=$(mysql_oj -N -B -e "SELECT number FROM problem WHERE status=0 ORDER BY number LIMIT 1 OFFSET 1" 2>/dev/null)
P3=$(mysql_oj -N -B -e "SELECT number FROM problem WHERE status=0 ORDER BY number LIMIT 1 OFFSET 2" 2>/dev/null)
[ -n "$P1" ] && [ -n "$P2" ] && [ -n "$P3" ] || { echo "[STOP] 题目不足"; exit 1; }

login() { # jar user
    local code
    code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' -c "$1" -H 'Content-Type: application/json' \
        -d "{\"username\":\"$2\",\"password\":\"$PASSWD\"}" "$BASE/login")
    [ "$code" = "200" ]
}
login "$J1" "$U1" || { echo "[STOP] $U1 登录失败"; exit 1; }
login "$J2" "$U2" || { echo "[STOP] $U2 登录失败"; exit 1; }

# 页面抓取：$1=path $2=jar(可空) $3=输出文件 → 打印 http code
page() {
    local path=$1 jar=$2 out=$3
    if [ -n "$jar" ]; then
        curl -s -m 10 -b "$jar" -o "$out" -w '%{http_code}' "$BASE$path"
    else
        curl -s -m 10 -o "$out" -w '%{http_code}' "$BASE$path"
    fi
}
# 行内状态文案：$1=题号 $2=html 文件 → 通过/尝试过/—/?
row_status() {
    python3 - "$1" "$2" <<'PY' 2>/dev/null || echo "?"
import sys, re
num, path = sys.argv[1], sys.argv[2]
h = open(path, encoding='utf-8', errors='replace').read()
m = re.search(r'<tr data-id="%s">(.*?)</tr>' % re.escape(num), h, re.S)
if not m:
    print('?'); raise SystemExit
row = m.group(1)
for text in ('尝试过', '通过'):
    if '>' + text + '<' in row:
        print(text); break
else:
    print('—')
PY
}
# 任何页面上是否出现某字符：$1=子串 $2=文件
has() { grep -q -- "$1" "$2" 2>/dev/null; }
# 插入一条已判完提交
add_sub() { # user_id number state verdict status [code]
    local state=${3:-done} verdict=${4:-AC} status=${5:-0} code=${6:-"int main(){}"}
    mysql_oj -N -B -e "INSERT INTO submission (user_id,question_number,verdict,status,reason,cpu_limit,mem_limit,time_ms,memory_kb,state,code,create_time,judge_time,finish_time) VALUES ($1,'$2','$verdict',$status,'测试',1,32768,5,3400,'$state','$code',NOW(),NOW(),NOW())" 2>/dev/null
}
# 插入待判提交
add_pending() { add_sub "$1" "$2" pending PENDING 0; }
# 删除某用户某题提交
del_sub() { mysql_oj -N -B -e "DELETE FROM submission WHERE user_id=$1 AND question_number='$2'" 2>/dev/null; }

# ---------- 1) 匿名：题库状态列"—"，不出现三态文案 ----------
item "匿名题库：状态列为—且无三态文案"
code=$(page "/all_questions" "" "$PAGE"); sub "状态码" "$code" "200"
sub "P1 状态" "$(row_status "$P1" "$PAGE")" "—"
for w in 通过 尝试过 尝试中 未通过 未开始; do
    if has "$w" "$PAGE"; then ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - 匿名题库不应出现「$w」"; fi
done
finish

# ---------- 2) 匿名题目页无状态徽标 ----------
item "匿名题目页无状态徽标"
code=$(page "/question/$P1" "" "$PAGE"); sub "状态码" "$code" "200"
for c in st-pass st-attempted st-trying st-failed; do
    if has "$c" "$PAGE"; then ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - 匿名题目页不应出现 $c"; fi
done
finish

# ---------- 3) 新用户三题均"—" ----------
item "新用户题库三题均为—"
code=$(page "/all_questions" "$J1" "$PAGE"); sub "状态码" "$code" "200"
sub "P1" "$(row_status "$P1" "$PAGE")" "—"
sub "P2" "$(row_status "$P2" "$PAGE")" "—"
sub "P3" "$(row_status "$P3" "$PAGE")" "—"
if has "未开始" "$PAGE"; then ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - 页面不应出现「未开始」"; fi
finish

# ---------- 4) 新用户题目页无徽标 ----------
item "新用户题目页无状态徽标"
code=$(page "/question/$P1" "$J1" "$PAGE"); sub "状态码" "$code" "200"
if has "st-pass" "$PAGE" || has "st-attempted" "$PAGE" || has "st-trying" "$PAGE" || has "st-failed" "$PAGE"; then
    ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - 未尝试题目不应有状态徽标"
fi
finish

# ---------- 5) AC → 通过（题库 + 题目页） ----------
add_sub "$U1_ID" "$P1" done AC 0
item "AC 后题库/题目页显示通过"
code=$(page "/all_questions" "$J1" "$PAGE"); sub "题库状态码" "$code" "200"
sub "P1 题库状态" "$(row_status "$P1" "$PAGE")" "通过"
code=$(page "/question/$P1" "$J1" "$PAGE"); sub "题目页状态码" "$code" "200"
sub "题目页徽标" "$(has 'st-pass' "$PAGE" && has '通过' "$PAGE" && echo yes || echo no)" "yes"
finish

# ---------- 6) 非 AC → 尝试过 ----------
add_sub "$U1_ID" "$P2" done WA 1
item "非 AC 提交显示尝试过"
code=$(page "/all_questions" "$J1" "$PAGE"); sub "状态码" "$code" "200"
sub "P2 状态" "$(row_status "$P2" "$PAGE")" "尝试过"
code=$(page "/question/$P2" "$J1" "$PAGE")
sub "题目页徽标" "$(has 'st-attempted' "$PAGE" && has '尝试过' "$PAGE" && echo yes || echo no)" "yes"
finish

# ---------- 7) AC 优先：AC 之后再 WA 仍"通过" ----------
add_sub "$U1_ID" "$P1" done WA 1
item "AC 优先：后续 WA 不改变通过"
code=$(page "/all_questions" "$J1" "$PAGE"); sub "状态码" "$code" "200"
sub "P1 状态" "$(row_status "$P1" "$PAGE")" "通过"
finish

# ---------- 8) 仅草稿：不显示状态；保存/删除/切换语言均不改变 ----------
item "仅草稿不显示状态；保存/删除/切换语言均不改变"
code=$(curl -s -m 5 -b "$J1" -X POST -H 'Content-Type: application/json' \
    -d '{"code":"int main(){return 0;}"}' -o "$JSON" -w '%{http_code}' "$BASE/api/draft/$P3?language=cpp")
sub "保存 C++ 草稿" "$code" "200"
code=$(curl -s -m 5 -b "$J1" -X POST -H 'Content-Type: application/json' \
    -d '{"code":"print(1)"}' -o "$JSON" -w '%{http_code}' "$BASE/api/draft/$P3?language=python3")
sub "保存 Python 草稿" "$code" "200"
code=$(page "/all_questions" "$J1" "$PAGE"); sub "状态码" "$code" "200"
sub "P3 状态" "$(row_status "$P3" "$PAGE")" "—"
code=$(page "/question/$P3" "$J1" "$PAGE")
sub "题目页无状态徽标" "$(if has 'st-pass' "$PAGE" || has 'st-attempted' "$PAGE"; then echo yes; else echo no; fi)" "no"
code=$(curl -s -m 5 -b "$J1" -X DELETE -o "$JSON" -w '%{http_code}' "$BASE/api/draft/$P3?language=cpp")
sub "删除 C++ 草稿" "$code" "200"
code=$(curl -s -m 5 -b "$J1" -X DELETE -o "$JSON" -w '%{http_code}' "$BASE/api/draft/$P3?language=python3")
sub "删除 Python 草稿" "$code" "200"
code=$(page "/all_questions" "$J1" "$PAGE")
sub "P3 删除草稿后仍为—" "$(row_status "$P3" "$PAGE")" "—"
finish

# ---------- 8b) 已有非 AC 提交的题：草稿不改变"尝试过" ----------
code=$(curl -s -m 5 -b "$J1" -X POST -H 'Content-Type: application/json' \
    -d '{"code":"int main(){return 0;}"}' -o "$JSON" -w '%{http_code}' "$BASE/api/draft/$P2?language=cpp")
item "已判非 AC 的题有草稿仍显示尝试过"
sub "保存草稿" "$code" "200"
code=$(page "/all_questions" "$J1" "$PAGE")
sub "P2 状态" "$(row_status "$P2" "$PAGE")" "尝试过"
code=$(curl -s -m 5 -b "$J1" -X DELETE -o "$JSON" -w '%{http_code}' "$BASE/api/draft/$P2?language=cpp")
sub "清理草稿" "$code" "200"
code=$(page "/all_questions" "$J1" "$PAGE")
sub "P2 删除草稿后仍尝试过" "$(row_status "$P2" "$PAGE")" "尝试过"
finish

# ---------- 9) AC 题保存/切换语言草稿仍为通过 ----------
item "AC 题保存/切换语言草稿仍为通过"
code=$(curl -s -m 5 -b "$J1" -X POST -H 'Content-Type: application/json' \
    -d '{"code":"int main(){return 0;}"}' -o "$JSON" -w '%{http_code}' "$BASE/api/draft/$P1?language=cpp")
sub "保存 C++ 草稿" "$code" "200"
code=$(curl -s -m 5 -b "$J1" -X POST -H 'Content-Type: application/json' \
    -d '{"code":"print(1)"}' -o "$JSON" -w '%{http_code}' "$BASE/api/draft/$P1?language=python3")
sub "保存 Python 草稿" "$code" "200"
code=$(page "/all_questions" "$J1" "$PAGE")
sub "P1 状态" "$(row_status "$P1" "$PAGE")" "通过"
code=$(page "/question/$P1" "$J1" "$PAGE")
sub "题目页徽标" "$(has 'st-pass' "$PAGE" && has '通过' "$PAGE" && ! has 'st-attempted' "$PAGE" && echo yes || echo no)" "yes"
code=$(curl -s -m 5 -b "$J1" -X DELETE -o "$JSON" -w '%{http_code}' "$BASE/api/draft/$P1?language=cpp")
sub "删除 C++ 草稿" "$code" "200"
code=$(curl -s -m 5 -b "$J1" -X DELETE -o "$JSON" -w '%{http_code}' "$BASE/api/draft/$P1?language=python3")
sub "删除 Python 草稿" "$code" "200"
code=$(page "/all_questions" "$J1" "$PAGE")
sub "P1 删除草稿后仍通过" "$(row_status "$P1" "$PAGE")" "通过"
finish

# ---------- 10) 提交过（含在途）即尝试过；判完 CE/SE/WA 仍是尝试过 ----------
add_pending "$U1_ID" "$P3"
item "在途提交即尝试过，判完 CE/SE/WA 仍为尝试过"
code=$(page "/all_questions" "$J1" "$PAGE")
sub "P3 状态（pending）" "$(row_status "$P3" "$PAGE")" "尝试过"
for verdict in CE SE WA; do
    mysql_oj -N -B -e "UPDATE submission SET state='done',verdict='$verdict',status=1,judge_time=NOW(),finish_time=NOW() WHERE user_id=$U1_ID AND question_number='$P3'" 2>/dev/null
    code=$(page "/all_questions" "$J1" "$PAGE")
    sub "P3 状态（$verdict）" "$(row_status "$P3" "$PAGE")" "尝试过"
done
finish

# ---------- 11) TESTQ 不计入状态 ----------
mysql_oj -N -B -e "INSERT INTO submission (user_id,question_number,verdict,status,reason,cpu_limit,mem_limit,time_ms,memory_kb,state,code,create_time,judge_time,finish_time) VALUES ($U1_ID,'TESTQ','AC',0,'测试',1,32768,5,3400,'done','x',NOW(),NOW(),NOW())" 2>/dev/null
item "TESTQ 批量重判临时题不计入三态"
code=$(page "/all_questions" "$J1" "$PAGE")
sub "P1 仍通过" "$(row_status "$P1" "$PAGE")" "通过"
sub "P2 仍尝试过" "$(row_status "$P2" "$PAGE")" "尝试过"
mysql_oj -N -B -e "DELETE FROM submission WHERE user_id=$U1_ID AND question_number='TESTQ'" 2>/dev/null
finish

# ---------- 12) 账号隔离 ----------
item "账号隔离：另一账号看不到别人的状态"
code=$(page "/all_questions" "$J2" "$PAGE"); sub "状态码" "$code" "200"
sub "P1" "$(row_status "$P1" "$PAGE")" "—"
sub "P2" "$(row_status "$P2" "$PAGE")" "—"
sub "P3" "$(row_status "$P3" "$PAGE")" "—"
finish

# ---------- 准备临时题单 ----------
mysql_oj -N -B -e "INSERT INTO problem_set (title,description,is_public,created_by,create_time,update_time) VALUES ('${TAG}_set','三态测试题单',1,0,NOW(),NOW())" 2>/dev/null
SET_ID=$(mysql_oj -N -B -e "SELECT id FROM problem_set WHERE title='${TAG}_set'")
mysql_oj -N -B -e "INSERT INTO problem_set_item (set_id,problem_number,position) VALUES ($SET_ID,$P1,0),($SET_ID,$P2,1),($SET_ID,$P3,2)" 2>/dev/null
mysql_oj -N -B -e "UPDATE problem_set SET update_time=NOW() WHERE id=$SET_ID" 2>/dev/null

# ---------- 13) 题单详情：完成度只算 AC + 三态 ----------
item "题单详情完成度只算 AC，逐题三态正确"
code=$(page "/problem_set/$SET_ID" "$J1" "$PAGE"); sub "状态码" "$code" "200"
sub "完成度文案（1 / 3）" "$(has '>1 / 3<' "$PAGE" && echo yes || echo no)" "yes"
sub "P1 通过" "$(has '>通过<' "$PAGE" && echo yes || echo no)" "yes"
sub "P2 尝试过" "$(has '>尝试过<' "$PAGE" && echo yes || echo no)" "yes"
sub "P3 尝试过" "$(grep -c '>尝试过<' "$PAGE" | tr -d ' ')" "2"
finish

# ---------- 14) 匿名题单详情不显示完成度 ----------
item "匿名题单详情不显示完成度"
code=$(page "/problem_set/$SET_ID" "" "$PAGE"); sub "状态码" "$code" "200"
if has "已完成" "$PAGE"; then ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - 匿名不应显示已完成"; fi
if has "st-pass" "$PAGE" || has "st-attempted" "$PAGE"; then ITEM_BAD=1; ITEM_DETAIL="$ITEM_DETAIL\n       - 匿名不应出现状态胶囊"; fi
finish

# ---------- 15) 题单列表"已完成 X / Y" ----------
item "题单列表显示已完成 X / Y"
code=$(page "/problem_sets" "$J1" "$PAGE"); sub "状态码" "$code" "200"
sub "文案" "$(has '已完成 1 / 3' "$PAGE" && echo yes || echo no)" "yes"
finish

# ---------- 16) 首页题单接口带完成数 ----------
item "首页题单接口带 done_count/item_count/logged_in"
code=$(curl -s -m 5 -b "$J1" -o "$JSON" -w '%{http_code}' "$BASE/api/problem_sets"); sub "状态码" "$code" "200"
sub "接口字段" "$(python3 - "$SET_ID" "$JSON" <<'PY'
import json,sys
sid=int(sys.argv[1]); d=json.load(open(sys.argv[2]))
for x in d.get('data',[]):
    if int(x.get('id',0))==sid:
        print(x.get('done_count'),x.get('item_count'),x.get('logged_in'))
        break
else:
    print('missing')
PY
)" "1 3 True"
finish

# ---------- 17) 每日一题接口三态字段 ----------
item "每日一题接口带三态字段且匿名 logged_in=false"
code=$(curl -s -m 5 -b "$J1" -o "$JSON" -w '%{http_code}' "$BASE/api/daily"); sub "登录态状态码" "$code" "200"
sub "字段" "$(python3 - "$JSON" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))['data']
print(int(d.get('logged_in')),d.get('status') in (0,1,2),d.get('status_text') in ('—','通过','尝试过'),d.get('status_class') in ('','st-pass','st-attempted'))
PY
)" "1 True True True"
code=$(curl -s -m 5 -o "$JSON" -w '%{http_code}' "$BASE/api/daily"); sub "匿名状态码" "$code" "200"
sub "匿名 logged_in" "$(python3 -c 'import json,sys;print(int(json.load(open(sys.argv[1]))["data"].get("logged_in")))' "$JSON" 2>/dev/null)" "0"
finish

# ---------- 18) 推荐接口三态字段 ----------
item "推荐接口每条都带三态字段（登录/匿名）"
code=$(curl -s -m 5 -b "$J1" -o "$JSON" -w '%{http_code}' "$BASE/api/recommend?count=3"); sub "状态码" "$code" "200"
sub "字段完整性" "$(python3 - "$JSON" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))['data']
ok=all(('status' in x and 'status_text' in x and 'status_class' in x
        and x.get('status') in (0,1,2)
        and x.get('status_text') in ('—','通过','尝试过')
        and x.get('status_class') in ('','st-pass','st-attempted')) for x in d)
print(len(d)>0 and ok)
PY
)" "True"
finish

# ---------- 19) 已下线条目显示"已下线" ----------
mysql_oj -N -B -e "INSERT INTO problem_set (title,description,is_public,created_by,create_time,update_time) VALUES ('${TAG}_off','离线测试',1,0,NOW(),NOW())" 2>/dev/null
OFF_ID=$(mysql_oj -N -B -e "SELECT id FROM problem_set WHERE title='${TAG}_off'")
mysql_oj -N -B -e "INSERT INTO problem_set_item (set_id,problem_number,position) VALUES ($OFF_ID,$P1,0),($OFF_ID,999999,1)" 2>/dev/null
item "已下线/已删除条目显示已下线"
code=$(page "/problem_set/$OFF_ID" "$J1" "$PAGE"); sub "状态码" "$code" "200"
sub "已下线" "$(has '已下线' "$PAGE" && echo yes || echo no)" "yes"
sub "题目已删除兜底" "$(has '（题目已删除）' "$PAGE" && echo yes || echo no)" "yes"
finish

# ---------- 20) 题库分页：状态只出现在当前页题目 ----------
item "分页状态下三态不串页"
code=$(page "/all_questions?p=1" "$J1" "$PAGE"); sub "状态码" "$code" "200"
sub "通过数量" "$(grep -c '>通过<' "$PAGE" | tr -d ' ')" "1"
sub "尝试过数量" "$(grep -c '>尝试过<' "$PAGE" | tr -d ' ')" "2"
finish

echo "----------------------------------------"
echo "PASS=$PASS FAIL=$FAIL（共 $((PASS+FAIL)) 项）"
[ "$FAIL" -eq 0 ] || exit 1
