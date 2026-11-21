#!/bin/bash
# 邮箱验证回归（E1）
#
# 前提：
#   1) oj_server 跑在 $OJ_BASE（默认 http://127.0.0.1:8080），且日志写到 $OJ_LOG（默认 /tmp/oj.log）；
#   2) 发信后端用 log（默认就是 log；不要配 conf/mail.conf 的 curl 后端）。
# 覆盖：注册（含邮箱归一化/唯一/格式）、未验证禁止提交、点链接验证、链接一次性、
#       验证后可提交、已验证不能重发、注册后 60 秒内重发被拒、坏令牌 400。
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BASE="${OJ_BASE:-http://127.0.0.1:8080}"
LOG="${OJ_LOG:-/tmp/oj.log}"
DB="mysql -uoj -poj123456 -D l_oj -N -B"

PASS=0; FAIL=0
ok()   { PASS=$((PASS+1)); printf '[ OK ] %s\n' "$1"; }
bad()  { FAIL=$((FAIL+1)); printf '[FAIL] %s\n' "$1"; }
check(){ if [ "$2" = "$3" ]; then ok "$1"; else bad "$1（期望 $3，实际 $2）"; fi; }

if [ ! -f "$LOG" ]; then
    echo "[STOP] 找不到 oj_server 日志 $LOG，无法抽取验证链接"
    exit 1
fi
if ! curl -s -m 3 -o /dev/null "$BASE/all_questions"; then
    echo "[STOP] $BASE 不可达"
    exit 1
fi

U="mailreg_$(date +%s)_$RANDOM"
E_LOWER="$U@example.com"
E_MIXED="$U@Example.COM"
U2="mailreg2_$(date +%s)_$RANDOM"

cleanup() {
    $DB -e "DELETE t FROM email_token t JOIN user u ON u.id=t.user_id WHERE u.username IN ('$U','$U2')" 2>/dev/null
    $DB -e "DELETE i FROM user_identity i JOIN user u ON u.id=i.user_id WHERE u.username IN ('$U','$U2')" 2>/dev/null
    $DB -e "DELETE FROM submission WHERE user_id IN (SELECT id FROM user WHERE username IN ('$U','$U2'))" 2>/dev/null
    $DB -e "DELETE FROM user WHERE username IN ('$U','$U2')" 2>/dev/null
}
trap cleanup EXIT

json() { # json <file> <py expr on d>
    python3 - "$1" "$2" <<'PY'
import json,sys
try:
    d=json.load(open(sys.argv[1]))
except Exception:
    print("PARSE_ERROR"); raise SystemExit
print(eval(sys.argv[2], {"d": d}))
PY
}

echo "== 1) 注册与邮箱规则"
code=$(curl -s -m 5 -o /tmp/em_r1.json -w '%{http_code}' -X POST "$BASE/register" \
    -H 'Content-Type: application/json' \
    -d "{\"username\":\"$U\",\"password\":\"Test12345\",\"email\":\"$E_MIXED\"}")
check "注册返回 200" "$code" "200"
check "注册 code=0" "$(json /tmp/em_r1.json 'd["code"]')" "0"
check "邮箱归一化为小写" "$(json /tmp/em_r1.json 'd["data"]["email"]')" "$E_LOWER"

code=$(curl -s -m 5 -o /tmp/em_r2.json -w '%{http_code}' -X POST "$BASE/register" \
    -H 'Content-Type: application/json' \
    -d "{\"username\":\"${U}_x\",\"password\":\"Test12345\",\"email\":\"$E_LOWER\"}")
check "同邮箱（大小写不同）被拒 1006" "$(json /tmp/em_r2.json 'd["code"]')" "1006"

code=$(curl -s -m 5 -o /tmp/em_r3.json -w '%{http_code}' -X POST "$BASE/register" \
    -H 'Content-Type: application/json' \
    -d "{\"username\":\"${U}_y\",\"password\":\"Test12345\",\"email\":\"nope\"}")
check "非法邮箱被拒 1001" "$(json /tmp/em_r3.json 'd["code"]')" "1001"

echo "== 2) 未验证禁止提交"
curl -s -m 5 -o /tmp/em_login.json -c /tmp/em_cookie -X POST "$BASE/login" \
    -H 'Content-Type: application/json' \
    -d "{\"username\":\"$U\",\"password\":\"Test12345\"}"
check "登录 code=0" "$(json /tmp/em_login.json 'd["code"]')" "0"
check "登录返回 verified=0" "$(json /tmp/em_login.json 'd["data"]["verified"]')" "0"

code=$(curl -s -m 5 -o /tmp/em_j1.json -w '%{http_code}' -b /tmp/em_cookie -X POST "$BASE/judge/13" \
    -H 'Content-Type: application/json' -d '{"code":"int main(){}"}')
check "未验证提交 403" "$code" "403"
check "未验证提交 code=4004" "$(json /tmp/em_j1.json 'd["code"]')" "4004"

echo "== 3) 点链接验证"
# 从日志里取这个用户最后一封验证邮件里的链接（log 后端把 body 打到日志）
LINK=$(grep "to=$E_LOWER" "$LOG" | tail -1 | grep -o "http://[^ ]*verify-email?token=[0-9a-f]\{64\}" | head -1)
if [ -z "$LINK" ]; then
    bad "日志里找不到验证链接（检查 OJ_LOG 与发信后端是否为 log）"
else
    ok "从日志取到验证链接"
    code=$(curl -s -m 5 -o /tmp/em_v1.html -w '%{http_code}' "$LINK")
    check "验证链接 200" "$code" "200"
    grep -q "验证成功" /tmp/em_v1.html && ok "页面显示验证成功" || bad "页面没有'验证成功'"
    check "库里 verified=1" "$($DB -e "SELECT i.verified FROM user u JOIN user_identity i ON i.user_id=u.id WHERE u.username='$U'")" "1"

    code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' "$LINK")
    check "同一链接二次使用 400" "$code" "400"
fi

echo "== 4) 验证后可提交 / 不能重复验证"
code=$(curl -s -m 8 -o /tmp/em_j2.json -w '%{http_code}' -b /tmp/em_cookie -X POST "$BASE/judge/13" \
    -H 'Content-Type: application/json' \
    -d '{"code":"#include <iostream>\nint main(){long long a,b;std::cin>>a>>b;std::cout<<a+b<<\"\\n\";}"}')
check "验证后提交 200" "$code" "200"
check "验证后提交 status=0" "$(json /tmp/em_j2.json 'd["status"]')" "0"

code=$(curl -s -m 5 -o /tmp/em_rs.json -w '%{http_code}' -b /tmp/em_cookie -X POST "$BASE/resend-verify" -d '')
check "已验证不能重发 400" "$code" "400"

echo "== 5) 重发冷却 / 坏令牌"
curl -s -m 5 -o /dev/null -X POST "$BASE/register" -H 'Content-Type: application/json' \
    -d "{\"username\":\"$U2\",\"password\":\"Test12345\",\"email\":\"$U2@example.com\"}"
curl -s -m 5 -o /dev/null -c /tmp/em_cookie2 -X POST "$BASE/login" -H 'Content-Type: application/json' \
    -d "{\"username\":\"$U2\",\"password\":\"Test12345\"}"
code=$(curl -s -m 5 -o /tmp/em_cd.json -w '%{http_code}' -b /tmp/em_cookie2 -X POST "$BASE/resend-verify" -d '')
check "注册后立即重发 429" "$code" "429"
check "冷却提示 code=1007" "$(json /tmp/em_cd.json 'd["code"]')" "1007"

uid2=$($DB -e "SELECT id FROM user WHERE username='$U2'")
$DB -e "UPDATE email_token SET create_time=DATE_SUB(NOW(), INTERVAL 120 SECOND) WHERE user_id=$uid2" 2>/dev/null
code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' -b /tmp/em_cookie2 -X POST "$BASE/resend-verify" -d '')
check "把令牌时间往前拨后重发 200" "$code" "200"

code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' "$BASE/verify-email?token=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef")
check "伪造令牌 400" "$code" "400"
code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' "$BASE/verify-email?token=short")
check "残缺令牌 400" "$code" "400"

echo
echo "== 小结：PASS=$PASS FAIL=$FAIL"
[ "$FAIL" -eq 0 ] || exit 1
