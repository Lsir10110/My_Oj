#!/bin/bash
# ============================================================
# 浏览器关键路径 E2E（D2-c / Playwright）
#
# 流程：启动 test_env（async）→ 准备 e2e 专用账号 → Playwright Chromium →
#       归档服务日志 → 停止临时环境并清理。
#
# 用法：
#   cd e2e && npm ci && npx playwright install chromium
#   ./scripts/test/browser_e2e.sh [--logdir /tmp/oj_e2e_logs]
#
# 说明：
#   - 非 root；需要 node、mysql、curl，以及 e2e/node_modules 里的 Playwright。
#   - 会话中不暴露生产端口；题库副本在 /tmp，不会改动仓库 questions/。
#   - 会在 OJ_DB_* 指向的测试库创建 e2euser01/e2eadmin01、写草稿和提交；
#     非 CI 运行默认会要求确认，请确认目标是独立测试库。
# ============================================================
set -u

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TEST_ENV="$ROOT/scripts/test/test_env.sh"
SEED="$ROOT/scripts/test/e2e_seed.sh"
E2E_DIR="$ROOT/e2e"
PLAYWRIGHT_BIN="$E2E_DIR/node_modules/.bin/playwright"
LOG_DIR="/tmp/oj_e2e_$(date +%Y%m%d_%H%M%S)"

usage() {
    cat <<EOF
用法: $0 [--logdir DIR]

  --logdir DIR   Playwright 与临时服务日志输出目录（默认 /tmp/oj_e2e_<时间戳>）

首次准备：
  cd "$E2E_DIR" && npm ci && npx playwright install chromium
EOF
}

die() { echo "[FAIL] $1" >&2; exit 1; }
info() { echo "[e2e] $1"; }

# 无 root 环境：如果在主目录或仓库内预装了 Chromium 运行库与中文字体，
# 自动接入动态库搜索路径和 fontconfig，避免每个测试命令都手工 export。
for _pw_deps in "$HOME/.local/share/oj-playwright" "$ROOT/.playwright-libs"; do
    _pw_libs="$_pw_deps/usr/lib/x86_64-linux-gnu"
    [ -d "$_pw_libs" ] || _pw_libs="$_pw_deps/root/usr/lib/x86_64-linux-gnu"
    if [ -d "$_pw_libs" ]; then
        export LD_LIBRARY_PATH="$_pw_libs${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
        [ -f "$_pw_deps/fonts.conf" ] && export FONTCONFIG_FILE="$_pw_deps/fonts.conf"
        break
    fi
done
unset _pw_deps _pw_libs

while [ $# -gt 0 ]; do
    case "$1" in
        --logdir)
            [ $# -ge 2 ] || die "--logdir 缺少参数"
            LOG_DIR="$2"
            shift 2
            ;;
        -h|--help) usage; exit 0 ;;
        *) die "未知参数: $1（--help 查看用法）" ;;
    esac
done

cd "$ROOT" || exit 1
[ "$(id -u)" -ne 0 ] || die "不要以 root 运行浏览器 E2E（test_env 会拒绝）"
for cmd in curl mysql node; do
    command -v "$cmd" >/dev/null 2>&1 || die "缺少命令: $cmd"
done
[ -x "$PLAYWRIGHT_BIN" ] || die "缺少 Playwright：先执行 cd e2e && npm ci && npx playwright install chromium"

# 目标库提醒/确认：脚本会创建测试账号并写提交，绝不能误指生产库。
. "$ROOT/scripts/test/db_env.sh"
info "浏览器 E2E 目标库: ${OJ_DB_USER}@${OJ_DB_HOST}:${OJ_DB_PORT}/${OJ_DB_NAME}"
if [ "${CI:-}" != "true" ] && [ "${OJ_E2E_YES:-}" != "1" ]; then
    if [ ! -t 0 ]; then
        die "非交互环境需要 CI=true 或 OJ_E2E_YES=1 确认会写入目标库"
    fi
    read -r -p "会创建 e2euser01/e2eadmin01 并写入草稿/提交，确认目标是独立测试库？[y/N] " ans
    case "$ans" in
        y|Y|yes|YES) ;;
        *) die "已取消" ;;
    esac
fi

mkdir -p "$LOG_DIR" || die "创建日志目录失败: $LOG_DIR"

ENV_STARTED=0
ENV_WORKDIR=""

archive_logs() {
    [ -n "$ENV_WORKDIR" ] && [ -d "$ENV_WORKDIR/logs" ] || return 0
    mkdir -p "$LOG_DIR/test_env_logs"
    cp -a "$ENV_WORKDIR/logs/." "$LOG_DIR/test_env_logs/" 2>/dev/null || true
}

cleanup() {
    archive_logs
    if [ "$ENV_STARTED" = "1" ]; then
        "$TEST_ENV" stop --workdir "$ENV_WORKDIR" >/dev/null 2>&1 || true
        ENV_STARTED=0
    fi
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

info "启动临时环境（async）..."
if ! ENV_SOURCE="$("$TEST_ENV" start --mode async)"; then
    die "test_env 启动失败"
fi
eval "$ENV_SOURCE"
ENV_STARTED=1
ENV_WORKDIR="${OJ_TEST_WORKDIR:-}"
export OJ_E2E_SAFE=1
info "临时环境: $OJ_BASE"

info "准备 E2E 测试账号..."
if ! "$SEED"; then
    die "E2E 账号准备失败"
fi

rm -rf "$E2E_DIR/test-results" "$E2E_DIR/playwright-report"
info "运行 Playwright Chromium..."
set -o pipefail
( cd "$E2E_DIR" && "$PLAYWRIGHT_BIN" test ) 2>&1 | tee "$LOG_DIR/playwright.log"
rc=${PIPESTATUS[0]}

archive_logs
if ! "$TEST_ENV" stop --workdir "$ENV_WORKDIR" >/dev/null 2>&1; then
    echo "[warn] 停止临时环境失败，请手工检查: $ENV_WORKDIR" >&2
fi
ENV_STARTED=0

if [ "$rc" -ne 0 ]; then
    echo "[FAIL] 浏览器 E2E 未通过；日志: $LOG_DIR" >&2
    echo "       若提示浏览器缺失，请执行: cd e2e && npx playwright install chromium" >&2
    exit "$rc"
fi
echo "[PASS] 浏览器 E2E 通过；日志: $LOG_DIR"
exit 0
