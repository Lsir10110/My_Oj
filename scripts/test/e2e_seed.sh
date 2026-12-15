#!/bin/bash
# ============================================================
# 浏览器 E2E 账号准备（D2-c）
#
# 由 scripts/test/browser_e2e.sh 在临时环境中调用：
#   - 创建或复用 e2euser01 / e2eadmin01（密码固定，仅测试库使用）
#   - 设置 e2eadmin01 的管理员角色
#   - 清理这两个账号的草稿和提交，保证每次 E2E 的“— → 尝试过/通过”断言可重复
#
# 账号名与密码必须和 e2e/tests/helpers.js 保持一致。
# 只允许在 test_env 临时环境中运行（OJ_E2E_SAFE=1）。
# ============================================================
set -u

if [ "${OJ_E2E_SAFE:-}" != "1" ]; then
    echo "e2e_seed.sh 只允许由 browser_e2e.sh 在临时 test_env 中运行" >&2
    exit 1
fi

cd "$(dirname "$0")/../.." || exit 1
. "$(cd "$(dirname "$0")" && pwd)/db_env.sh"

OJ="${OJ_BASE_URL:-${OJ_BASE:-http://127.0.0.1:18080}}"
OJ_LOG="${OJ_LOG:-/tmp/oj.log}"
USER_PASS="Test12345"
ADMIN_PASS="Test12345"

fail() {
    echo "  [FAIL] $1" >&2
    exit 1
}

sql() { mysql_oj -N -B -e "$1" 2>/dev/null; }

reg_code() {
    local email="$1" i code
    curl -s -m 8 -o /dev/null -X POST "$OJ/register/send-code" \
        -H 'Content-Type: application/json' -d "{\"email\":\"$email\"}"
    for i in $(seq 1 20); do
        code=$(grep -a "to=$email" "$OJ_LOG" 2>/dev/null | tail -1 | \
            sed -n 's/.*验证码是：\([0-9]\{6\}\).*/\1/p')
        [ -n "$code" ] && { printf '%s\n' "$code"; return; }
        sleep 0.2
    done
}

ensure_account() {
    local username="$1" password="$2" role="$3"
    local email="${username}@example.com"
    local count uid rc resp

    count=$(sql "SELECT COUNT(*) FROM user WHERE username='$username'")
    [ -n "$count" ] || fail "无法查询 user 表（检查 db_env.sh / OJ_DB_*）"

    if [ "$count" = "0" ]; then
        rc=$(reg_code "$email")
        [ -n "$rc" ] || fail "读取 $email 验证码失败（OJ_LOG=$OJ_LOG，OJ_MAIL_BACKEND 应为 log）"
        resp=$(curl -s -m 8 -X POST "$OJ/register" -H 'Content-Type: application/json' \
            -d "{\"username\":\"$username\",\"password\":\"$password\",\"email\":\"$email\",\"code\":\"$rc\"}")
        count=$(sql "SELECT COUNT(*) FROM user WHERE username='$username'")
        if [ "$count" != "1" ]; then
            fail "注册 $username 失败：$resp"
        fi
    fi

    sql "UPDATE user SET role=$role, status=0 WHERE username='$username'" >/dev/null \
        || fail "设置 $username 角色失败"
    uid=$(sql "SELECT id FROM user WHERE username='$username'")
    [ -n "$uid" ] || fail "读取 $username 的 user.id 失败"

    sql "DELETE FROM user_draft WHERE user_id=$uid" >/dev/null || fail "清理 $username 草稿失败"
    sql "DELETE je FROM judge_event je JOIN submission s ON s.id=je.submission_id WHERE s.user_id=$uid" >/dev/null || fail "清理 $username 判题事件失败"
    sql "DELETE FROM submission WHERE user_id=$uid" >/dev/null || fail "清理 $username 提交失败"

    resp=$(curl -s -m 8 -X POST "$OJ/login" -H 'Content-Type: application/json' \
        -d "{\"username\":\"$username\",\"password\":\"$password\"}")
    case "$resp" in
        *'"code":0'*) ;;
        *) fail "$username 登录验证失败（密码不一致或账号异常）：$resp" ;;
    esac
    echo "  [OK] $username (uid=$uid, role=$role)"
}

echo "== 准备浏览器 E2E 账号 =="
ensure_account "e2euser01" "$USER_PASS" 0
ensure_account "e2eadmin01" "$ADMIN_PASS" 1
echo "账号就绪：e2euser01 / e2eadmin01（固定测试密码，仅用于临时库）"
