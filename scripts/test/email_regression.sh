#!/bin/bash
# 邮箱注册回归（E1.5：6 位验证码）
#
# 前提：
#   1) oj_server 跑在 $OJ_BASE（默认 http://127.0.0.1:8080），日志写到 $OJ_LOG（默认 /tmp/oj.log）；
#   2) 发信后端必须是 log（conf/mail.conf 里 backend = log），否则验证码拿不到。
# 覆盖：发码（归一化/格式/已注册/60 秒冷却）、错误验证码、错误次数上限、
#       正确注册、用户名重复、邮箱登录、注册即可提交、未验证账号禁止提交。
set -u

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BASE="${OJ_BASE:-http://127.0.0.1:8080}"
LOG="${OJ_LOG:-/tmp/oj.log}"
# 数据库连接参数：环境变量 / /etc/my-oj/db.env 优先，默认本机开发库
. "$ROOT/scripts/test/db_env.sh"

PASS=0; FAIL=0
ok()   { PASS=$((PASS+1)); printf '[ OK ] %s\n' "$1"; }
bad()  { FAIL=$((FAIL+1)); printf '[FAIL] %s\n' "$1"; }
check(){ if [ "$2" = "$3" ]; then ok "$1"; else bad "$1（期望 $3，实际 $2）"; fi; }

if [ ! -f "$LOG" ]; then echo "[STOP] 找不到日志 $LOG"; exit 1; fi
curl -s -m 3 -o /dev/null "$BASE/all_questions" || { echo "[STOP] $BASE 不可达"; exit 1; }

# 本脚本靠日志抽验证码：发信后端必须是 log（curl 后端会把码发到真实邮箱）
CFG_BACKEND=$(grep -E '^[[:space:]]*backend[[:space:]]*=' "$ROOT/apps/oj_server/conf/mail.conf" 2>/dev/null \
    | head -1 | sed 's/.*=[[:space:]]*//' | tr -d '\r')
if [ "$CFG_BACKEND" != "log" ] && [ "${OJ_MAIL_BACKEND:-}" != "log" ]; then
    echo "[STOP] 当前发信后端是 '${CFG_BACKEND:-未配置}'，本脚本需要 log 后端才能从日志抽验证码。"
    echo "       用 OJ_MAIL_BACKEND=log 启动 oj_server（环境变量优先级高于 conf），"
    echo "       或把 apps/oj_server/conf/mail.conf 的 backend 改成 log 后重启。"
    exit 1
fi

TS="$(date +%s)_$RANDOM"
U="otpreg_$TS";      E="$U@example.com"
U2="otpreg2_$TS";    E2="$U2@example.com"
U3="otpreg3_$TS";    E3="$U3@example.com"
ULEGACY="legacy_$TS"

cleanup() {
    for n in "$U" "$U2" "$U3" "$ULEGACY"; do
        mysql_oj -N -B -e "DELETE t FROM email_token t JOIN user u ON u.id=t.user_id WHERE u.username='$n'" 2>/dev/null
        mysql_oj -N -B -e "DELETE t FROM email_token t WHERE t.email IN ('$E','$E2','$E3')" 2>/dev/null
        mysql_oj -N -B -e "DELETE i FROM user_identity i JOIN user u ON u.id=i.user_id WHERE u.username='$n'" 2>/dev/null
        mysql_oj -N -B -e "DELETE FROM submission WHERE user_id IN (SELECT id FROM user WHERE username='$n')" 2>/dev/null
        mysql_oj -N -B -e "DELETE FROM user WHERE username='$n'" 2>/dev/null
    done
}
trap cleanup EXIT

json() { python3 - "$1" "$2" <<'PY'
import json,sys
try: d=json.load(open(sys.argv[1]))
except Exception: print("PARSE_ERROR"); raise SystemExit
print(eval(sys.argv[2], {"d": d}))
PY
}

send_code() { # send_code <email> <outfile> -> prints http code
    curl -s -m 8 -o "$2" -w '%{http_code}' -X POST "$BASE/register/send-code" \
        -H 'Content-Type: application/json' -d "{\"email\":\"$1\"}"
}
register() { # register <username> <email> <code> <outfile>
    curl -s -m 10 -o "$4" -w '%{http_code}' -X POST "$BASE/register" \
        -H 'Content-Type: application/json' \
        -d "{\"username\":\"$1\",\"password\":\"Test12345\",\"email\":\"$2\",\"code\":\"$3\"}"
}
code_from_log() { # 从日志里取该邮箱最后一封验证码
    grep -a "to=$1" "$LOG" | tail -1 | sed -n 's/.*验证码是：\([0-9]\{6\}\).*/\1/p'
}

echo "== 1) 发送验证码"
code=$(send_code "$E" /tmp/em_s1.json)
check "新邮箱发码 200" "$code" "200"
check "发码 code=0" "$(json /tmp/em_s1.json 'd["code"]')" "0"
C1=$(code_from_log "$E")
check "日志里能取到 6 位验证码" "${#C1}" "6"

code=$(send_code "not-an-email" /tmp/em_s2.json)
check "非法邮箱 400" "$code" "400"
check "非法邮箱 code=1001" "$(json /tmp/em_s2.json 'd["code"]')" "1001"

code=$(send_code "$E" /tmp/em_s3.json)
check "60 秒内重发 429" "$code" "429"
check "重发 code=1007" "$(json /tmp/em_s3.json 'd["code"]')" "1007"

echo "== 2) 验证码校验与注册"
code=$(register "$U" "$E" "000000" /tmp/em_r1.json)
check "错误验证码 400" "$code" "400"
check "错误验证码 code=1009" "$(json /tmp/em_r1.json 'd["code"]')" "1009"

code=$(register "$U" "${E^^}" "$C1" /tmp/em_r2.json)
check "正确验证码注册 200" "$code" "200"
check "注册 code=0" "$(json /tmp/em_r2.json 'd["code"]')" "0"
check "注册后 verified=1" "$(json /tmp/em_r2.json 'd["data"]["verified"]')" "1"
check "邮箱落库小写" "$(mysql_oj -N -B -e "SELECT i.value FROM user_identity i JOIN user u ON u.id=i.user_id WHERE u.username='$U' AND i.type='email' AND i.is_primary=1" 2>/dev/null)" "$E"
check "身份表 verified=1" "$(mysql_oj -N -B -e "SELECT i.verified FROM user_identity i JOIN user u ON u.id=i.user_id WHERE u.username='$U' AND i.type='email' AND i.is_primary=1" 2>/dev/null)" "1"

code=$(register "$U" "$E" "$C1" /tmp/em_r3.json)
check "验证码一次性（复用 400）" "$code" "400"

code=$(send_code "$E" /tmp/em_s4.json)
check "已注册邮箱发码 400" "$code" "400"
check "已注册邮箱 code=1006" "$(json /tmp/em_s4.json 'd["code"]')" "1006"

echo "== 3) 用户名重复"
send_code "$E2" /tmp/em_s5.json >/dev/null
C2=$(code_from_log "$E2")
code=$(register "$U" "$E2" "$C2" /tmp/em_r4.json)
check "用户名重复 400" "$code" "400"
check "用户名重复 code=1002" "$(json /tmp/em_r4.json 'd["code"]')" "1002"

echo "== 4) 邮箱登录与提交"
code=$(curl -s -c /tmp/em_cookie -o /tmp/em_l1.json -w '%{http_code}' -X POST "$BASE/login" \
    -H 'Content-Type: application/json' -d "{\"account\":\"${E^^}\",\"password\":\"Test12345\"}")
check "邮箱登录 200" "$code" "200"
check "登录 code=0" "$(json /tmp/em_l1.json 'd["code"]')" "0"
check "/me 带 verified=1" "$(curl -s -b /tmp/em_cookie "$BASE/me" | python3 -c 'import json,sys;print(json.load(sys.stdin)["data"]["verified"])')" "1"

code=$(curl -s -b /tmp/em_cookie -o /tmp/em_j1.json -w '%{http_code}' -X POST "$BASE/judge/13" \
    -H 'Content-Type: application/json' --data-binary @/tmp/oj_regress_payload/acm_ac.json 2>/dev/null)
check "注册后可直接提交 200" "$code" "200"

echo "== 5) 错误次数上限"
send_code "$E3" /tmp/em_s6.json >/dev/null
C3=$(code_from_log "$E3")
for i in 1 2 3 4 5; do register "x${i}_$TS" "$E3" "00000$i" /tmp/em_bad.json >/dev/null; done
code=$(register "$U3" "$E3" "$C3" /tmp/em_r5.json)
check "错 5 次后正确验证码也被拒 400" "$code" "400"
check "被拒 code=1009" "$(json /tmp/em_r5.json 'd["code"]')" "1009"

echo "== 6) 未验证账号禁止提交（历史账号/手工造）"
mysql_oj -N -B -e "INSERT INTO user(username,password_hash,role,status) SELECT '$ULEGACY', password_hash, 0, 0 FROM user WHERE username='$U'" 2>/dev/null
LEGID=$(mysql_oj -N -B -e "SELECT id FROM user WHERE username='$ULEGACY'" 2>/dev/null)
mysql_oj -N -B -e "INSERT INTO user_identity(user_id,type,value,verified,is_primary) VALUES($LEGID,'email','$ULEGACY@example.com',0,1)" 2>/dev/null
curl -s -c /tmp/em_cookie2 -o /dev/null -X POST "$BASE/login" -H 'Content-Type: application/json' \
    -d "{\"account\":\"$ULEGACY\",\"password\":\"Test12345\"}"
code=$(curl -s -b /tmp/em_cookie2 -o /tmp/em_j2.json -w '%{http_code}' -X POST "$BASE/judge/13" \
    -H 'Content-Type: application/json' --data-binary @/tmp/oj_regress_payload/acm_ac.json 2>/dev/null)
check "未验证提交 403" "$code" "403"
check "未验证 code=4004" "$(json /tmp/em_j2.json 'd["code"]')" "4004"

# E1 存量补验证通路：未验证账号可让系统重发一次性验证链接
code=$(curl -s -m 8 -b /tmp/em_cookie2 -o /tmp/em_resend.json -w '%{http_code}' \
    -X POST -d '' "$BASE/resend-verify")
check "重发验证邮件 200" "$code" "200"
LINK=$(grep -o 'http://[^ ]*verify-email?token=[A-Za-z0-9]*' "$LOG" | tail -1)
if [ -n "$LINK" ]; then ok "日志里拿到验证链接"; else bad "日志里没有验证链接"; fi
code=$(curl -s -m 8 -o /tmp/em_ver.html -w '%{http_code}' "$LINK")
check "验证链接 200" "$code" "200"
check "页面提示验证成功" "$(grep -c '验证成功' /tmp/em_ver.html)" "1"
check "库里 verified=1" "$(mysql_oj -N -B -e "SELECT verified FROM user_identity WHERE value='$ULEGACY@example.com'" 2>/dev/null)" "1"
code=$(curl -s -m 8 -o /dev/null -w '%{http_code}' "$LINK")
check "验证链接只能用一次 400" "$code" "400"
code=$(curl -s -b /tmp/em_cookie2 -o /tmp/em_j3.json -w '%{http_code}' -X POST "$BASE/judge/13" \
    -H 'Content-Type: application/json' --data-binary @/tmp/oj_regress_payload/acm_ac.json 2>/dev/null)
check "补验证后可提交 200" "$code" "200"

echo
echo "== 小结：PASS=$PASS FAIL=$FAIL"
[ "$FAIL" -eq 0 ]
