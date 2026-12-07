#!/bin/bash
# 账号安全回归（E2：找回密码 + 登录态改密）
#
# 前提：
#   1) oj_server 跑在 $OJ_BASE（默认 http://127.0.0.1:8080），日志写到 $OJ_LOG（默认 /tmp/oj.log）；
#   2) 发信后端必须是 log（conf/mail.conf 里 backend = log），否则验证码拿不到。
# 覆盖：找回密码发码（未知邮箱不泄露/冷却）、错误验证码、弱密码、重置成功、
#       旧密码与旧 cookie 失效、验证码一次性；改密（未登录/旧密码错/新旧相同/弱密码/
#       成功换发 cookie/旧 cookie 失效/新密码可登录）。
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

CFG_BACKEND=$(grep -E '^[[:space:]]*backend[[:space:]]*=' "$ROOT/apps/oj_server/conf/mail.conf" 2>/dev/null \
    | head -1 | sed 's/.*=[[:space:]]*//' | tr -d '\r')
if [ "$CFG_BACKEND" != "log" ] && [ "${OJ_MAIL_BACKEND:-}" != "log" ]; then
    echo "[STOP] 当前发信后端是 '${CFG_BACKEND:-未配置}'，本脚本需要 log 后端才能从日志抽验证码。"
    echo "       用 OJ_MAIL_BACKEND=log 启动 oj_server（环境变量优先级高于 conf），"
    echo "       或把 apps/oj_server/conf/mail.conf 的 backend 改成 log 后重启。"
    exit 1
fi

TS="$(date +%s)_$RANDOM"
U="acct_$TS";   E="$U@example.com"
OP="OldPass123"; NP="NewPass456"; NP2="ThirdPass789"

cleanup() {
    mysql_oj -N -B -e "DELETE t FROM email_token t WHERE t.email='$E' OR t.email='${E}b'" 2>/dev/null
    mysql_oj -N -B -e "DELETE i FROM user_identity i JOIN user u ON u.id=i.user_id WHERE u.username='$U'" 2>/dev/null
    mysql_oj -N -B -e "DELETE FROM submission WHERE user_id IN (SELECT id FROM user WHERE username='$U')" 2>/dev/null
    mysql_oj -N -B -e "DELETE FROM user WHERE username='$U'" 2>/dev/null
}
trap cleanup EXIT

json() { python3 - "$1" "$2" <<'PY'
import json,sys
try: d=json.load(open(sys.argv[1]))
except Exception: print("PARSE_ERROR"); raise SystemExit
print(eval(sys.argv[2], {"d": d}))
PY
}

code_from_log() { # code_from_log <email> [行内关键字]
    local email="$1" kw="${2:-}"
    if [ -n "$kw" ]; then
        grep "to=$email " "$LOG" | grep -- "$kw" | tail -1 | grep -o '验证码是：[0-9]\{6\}' | grep -o '[0-9]\{6\}'
    else
        grep "to=$email " "$LOG" | tail -1 | grep -o '验证码是：[0-9]\{6\}' | grep -o '[0-9]\{6\}'
    fi
}

post_json() { # post_json <path> <json> <outfile> -> http code
    curl -s -m 8 -o "$3" -w '%{http_code}' -X POST "$BASE$1" \
        -H 'Content-Type: application/json;charset=utf-8' -d "$2"
}

echo "== 1) 准备：注册一个已验证账号"
curl -s -m 8 -o /dev/null -X POST "$BASE/register/send-code" \
    -H 'Content-Type: application/json' -d "{\"email\":\"$E\"}"
REG_CODE=$(code_from_log "$E")
code=$(post_json /register "{\"username\":\"$U\",\"password\":\"$OP\",\"email\":\"$E\",\"code\":\"$REG_CODE\"}" /tmp/acct_reg.json)
check "注册 200" "$code" "200"
check "注册 code=0" "$(json /tmp/acct_reg.json 'd["code"]')" "0"
code=$(curl -s -c /tmp/acct_old.cookie -o /dev/null -w '%{http_code}' -X POST "$BASE/login" \
    -H 'Content-Type: application/json' -d "{\"account\":\"$U\",\"password\":\"$OP\"}")
check "原密码可登录" "$code" "200"

echo "== 2) 找回密码：发码"
code=$(post_json /reset/send-code '{"email":"nobody_9f3a@example.com"}' /tmp/acct_unknown.json)
check "未知邮箱也返回 200" "$code" "200"
check "未知邮箱话术一致" "$(json /tmp/acct_unknown.json 'd["msg"]')" "如果该邮箱已注册，验证码会发送到邮箱"
check "未知邮箱不落令牌" "$(mysql_oj -N -B -e "SELECT COUNT(*) FROM email_token WHERE email='nobody_9f3a@example.com'" 2>/dev/null)" "0"
code=$(post_json /reset/send-code "{\"email\":\"$E\"}" /tmp/acct_send.json)
check "已注册邮箱发码 200" "$code" "200"
RCODE=$(code_from_log "$E" "重置密码")
if [ -n "$RCODE" ]; then ok "日志里拿到重置验证码"; else bad "日志里没有重置验证码"; fi
code=$(post_json /reset/send-code "{\"email\":\"$E\"}" /tmp/acct_cooldown.json)
check "60 秒内重发 429" "$code" "429"
check "冷却 code=1007" "$(json /tmp/acct_cooldown.json 'd["code"]')" "1007"

echo "== 3) 找回密码：校验与重置"
code=$(post_json /reset "{\"email\":\"$E\",\"code\":\"000000\",\"password\":\"$NP\"}" /tmp/acct_bad.json)
check "错误验证码 400" "$code" "400"
check "错误验证码 code=1009" "$(json /tmp/acct_bad.json 'd["code"]')" "1009"
code=$(post_json /reset "{\"email\":\"$E\",\"code\":\"$RCODE\",\"password\":\"short\"}" /tmp/acct_weak.json)
check "弱密码 400" "$code" "400"
check "弱密码 code=1001" "$(json /tmp/acct_weak.json 'd["code"]')" "1001"
code=$(post_json /reset "{\"email\":\"$E\",\"code\":\"$RCODE\",\"password\":\"$NP\"}" /tmp/acct_reset.json)
check "重置成功 200" "$code" "200"
check "重置 code=0" "$(json /tmp/acct_reset.json 'd["code"]')" "0"
code=$(curl -s -o /dev/null -w '%{http_code}' -X POST "$BASE/login" \
    -H 'Content-Type: application/json' -d "{\"account\":\"$U\",\"password\":\"$OP\"}")
check "旧密码登录 401" "$code" "401"
code=$(curl -s -b /tmp/acct_old.cookie -o /dev/null -w '%{http_code}' "$BASE/me")
check "重置前签发的 cookie 失效 401" "$code" "401"
code=$(curl -s -c /tmp/acct_new.cookie -o /dev/null -w '%{http_code}' -X POST "$BASE/login" \
    -H 'Content-Type: application/json' -d "{\"account\":\"$E\",\"password\":\"$NP\"}")
check "新密码可登录" "$code" "200"
code=$(post_json /reset "{\"email\":\"$E\",\"code\":\"$RCODE\",\"password\":\"$NP2\"}" /tmp/acct_reuse.json)
check "验证码只能用一次 400" "$code" "400"

echo "== 4) 登录态改密"
code=$(post_json /account/password '{"old_password":"x","new_password":"y"}' /tmp/acct_anon.json)
check "未登录改密 401" "$code" "401"
code=$(curl -s -b /tmp/acct_new.cookie -o /tmp/acct_wo.json -w '%{http_code}' -X POST "$BASE/account/password" \
    -H 'Content-Type: application/json' -d "{\"old_password\":\"BadPass123\",\"new_password\":\"$NP2\"}")
check "旧密码错误 400" "$code" "400"
check "旧密码错误 code=1003" "$(json /tmp/acct_wo.json 'd["code"]')" "1003"
code=$(curl -s -b /tmp/acct_new.cookie -o /tmp/acct_same.json -w '%{http_code}' -X POST "$BASE/account/password" \
    -H 'Content-Type: application/json' -d "{\"old_password\":\"$NP\",\"new_password\":\"$NP\"}")
check "新旧密码相同 400" "$code" "400"
check "相同 code=1001" "$(json /tmp/acct_same.json 'd["code"]')" "1001"
code=$(curl -s -b /tmp/acct_new.cookie -o /dev/null -w '%{http_code}' -X POST "$BASE/account/password" \
    -H 'Content-Type: application/json' -d "{\"old_password\":\"$NP\",\"new_password\":\"abc\"}")
check "新密码太弱 400" "$code" "400"
cp /tmp/acct_new.cookie /tmp/acct_before_chg.cookie
code=$(curl -s -b /tmp/acct_new.cookie -c /tmp/acct_after_chg.cookie -o /tmp/acct_chg.json -w '%{http_code}' \
    -X POST "$BASE/account/password" -H 'Content-Type: application/json' \
    -d "{\"old_password\":\"$NP\",\"new_password\":\"$NP2\"}")
check "改密成功 200" "$code" "200"
check "改密 code=0" "$(json /tmp/acct_chg.json 'd["code"]')" "0"
code=$(curl -s -b /tmp/acct_before_chg.cookie -o /dev/null -w '%{http_code}' "$BASE/me")
check "改密前的 cookie 失效 401" "$code" "401"
code=$(curl -s -b /tmp/acct_after_chg.cookie -o /dev/null -w '%{http_code}' "$BASE/me")
check "改密响应下发的新 cookie 可用 200" "$code" "200"
code=$(curl -s -o /dev/null -w '%{http_code}' -X POST "$BASE/login" \
    -H 'Content-Type: application/json' -d "{\"account\":\"$U\",\"password\":\"$NP\"}")
check "改密前的密码登录 401" "$code" "401"
code=$(curl -s -o /dev/null -w '%{http_code}' -X POST "$BASE/login" \
    -H 'Content-Type: application/json' -d "{\"account\":\"$U\",\"password\":\"$NP2\"}")
check "最终密码可登录" "$code" "200"

echo "== 9) 换绑邮箱"
# “已占用邮箱”不能写死成 dev 库里的某个地址；从库里取一个不属于本测试账号的已验证邮箱。
# 这样在干净库/其它机器上也能复现 1006 分支。
OCCUPIED_EMAIL=$(mysql_oj -N -B -e "SELECT i.value FROM user_identity i JOIN user u ON u.id=i.user_id
    WHERE i.type='email' AND i.verified=1 AND u.username<>'$U' LIMIT 1;" 2>/dev/null)
[ -n "$OCCUPIED_EMAIL" ] || OCCUPIED_EMAIL="lsir@oj.invalid"
E2="${E}b"
code=$(curl -s -b /tmp/acct_after_chg.cookie -o /dev/null -w '%{http_code}' -X POST "$BASE/account/email/send-code" \
    -H 'Content-Type: application/json' -d "{\"email\":\"$E2\"}")
check "换绑：发送验证码 200" "$code" "200"
BIND_CODE=$(code_from_log "$E2" "换绑")
code=$(curl -s -b /tmp/acct_after_chg.cookie -o /tmp/acct_bind_dup.json -w '%{http_code}' -X POST "$BASE/account/email/send-code" \
    -H 'Content-Type: application/json' -d "{\"email\":\"$OCCUPIED_EMAIL\"}")
check "换绑：已占用邮箱 400" "$code" "400"
check "换绑：已占用 code=1006" "$(json /tmp/acct_bind_dup.json 'd["code"]')" "1006"
code=$(curl -s -b /tmp/acct_after_chg.cookie -o /tmp/acct_bind_pw.json -w '%{http_code}' -X POST "$BASE/account/email" \
    -H 'Content-Type: application/json' -d "{\"email\":\"$E2\",\"code\":\"$BIND_CODE\",\"password\":\"WrongPass1\"}")
check "换绑：密码错误 400" "$code" "400"
check "换绑：密码错误 code=1003" "$(json /tmp/acct_bind_pw.json 'd["code"]')" "1003"
code=$(curl -s -b /tmp/acct_after_chg.cookie -o /tmp/acct_bind_code.json -w '%{http_code}' -X POST "$BASE/account/email" \
    -H 'Content-Type: application/json' -d "{\"email\":\"$E2\",\"code\":\"000000\",\"password\":\"$NP2\"}")
check "换绑：验证码错误 400" "$code" "400"
check "换绑：验证码错误 code=1009" "$(json /tmp/acct_bind_code.json 'd["code"]')" "1009"
code=$(curl -s -b /tmp/acct_after_chg.cookie -o /tmp/acct_bind_ok.json -w '%{http_code}' -X POST "$BASE/account/email" \
    -H 'Content-Type: application/json' -d "{\"email\":\"$E2\",\"code\":\"$BIND_CODE\",\"password\":\"$NP2\"}")
check "换绑成功 200" "$code" "200"
check "换绑 code=0" "$(json /tmp/acct_bind_ok.json 'd["code"]')" "0"
code=$(curl -s -o /dev/null -w '%{http_code}' -X POST "$BASE/login" \
    -H 'Content-Type: application/json' -d "{\"account\":\"$E2\",\"password\":\"$NP2\"}")
check "新邮箱可登录 200" "$code" "200"
code=$(curl -s -o /dev/null -w '%{http_code}' -X POST "$BASE/login" \
    -H 'Content-Type: application/json' -d "{\"account\":\"$E\",\"password\":\"$NP2\"}")
check "旧邮箱不能登录 401" "$code" "401"
code=$(curl -s -o /dev/null -w '%{http_code}' -X POST "$BASE/account/email/send-code" \
    -H 'Content-Type: application/json' -d "{\"email\":\"x@example.com\"}")
check "换绑：未登录 401" "$code" "401"

echo
echo "== 小结：PASS=$PASS FAIL=$FAIL"
[ "$FAIL" -eq 0 ]
