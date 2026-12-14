#!/bin/bash
# ============================================================
# CI 无 root 集成回归入口（D2）
#
# 用 test_env.sh 在非 root、无 systemd 下启动临时 OJ/判题机，按顺序跑：
#   sync 判题回归 → async 异步/管理端/草稿/题目状态回归 → 故障注入（共享 CI 库模式）。
# 临时环境使用题库副本、随机端口与随机 token；不改仓库文件，不启动真实邮件后端。
#
# 用法：
#   ./scripts/test/ci_rootless.sh [--logdir DIR] [--skip-fault]
#
# 前置：
#   - 数据库是由 ci_db_init.sh 初始化的全新库（不能是生产库）；
#   - 已构建 apps/oj_server/oj_server 与 apps/compile_server/compile_server；
#   - 安装 curl、python3、mysql 客户端、g++、setsid；
#   - 默认需显式确认共用库；CI=true 时自动确认。故障注入还需要
#     OJ_DB_ROOT_USER/OJ_DB_ROOT_PASS（用于 F4 击杀连接）。
# ============================================================
set -u -o pipefail
umask 077

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TEST_ENV="$ROOT/scripts/test/test_env.sh"
FAULT="$ROOT/scripts/test/fault_injection_regression.sh"
. "$ROOT/scripts/test/db_env.sh"

LOGDIR=""
SKIP_FAULT=0
while [ $# -gt 0 ]; do
    case "$1" in
        --logdir) [ $# -ge 2 ] || { echo "选项 --logdir 缺少参数" >&2; exit 2; }; LOGDIR="$2"; shift 2 ;;
        --skip-fault) SKIP_FAULT=1; shift ;;
        -h|--help|'') sed -n '2,19p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "未知参数: $1（使用 --help 查看用法）" >&2; exit 2 ;;
    esac
done

PASS=0
FAIL=0
ENV_ACTIVE=0
ABORT=0
ACTIVE_WORKDIR=""
TMP_TAG="$(date +%Y%m%d-%H%M%S)-$$"
[ -n "$LOGDIR" ] || LOGDIR="/tmp/oj_ci_${TMP_TAG}"
mkdir -p "$LOGDIR" || { echo "[FATAL] 无法创建日志目录: $LOGDIR" >&2; exit 1; }

info() { echo "==> $*"; }
die() { echo "[FATAL] $*" >&2; exit 1; }
ok() { PASS=$((PASS + 1)); echo "  [PASS] $*"; }
bad() { FAIL=$((FAIL + 1)); echo "  [FAIL] $*"; }

if [ "$(id -u)" -eq 0 ]; then
    die "ci_rootless.sh 必须以普通用户运行（判题机沙箱拒绝 root）"
fi
for cmd in curl python3 mysql g++ setsid; do
    command -v "$cmd" >/dev/null 2>&1 || die "缺少命令: $cmd"
done
[ -x "$ROOT/apps/oj_server/oj_server" ] || die "缺少 oj_server，请先 make"
[ -x "$ROOT/apps/compile_server/compile_server" ] || die "缺少 compile_server，请先 make"

case "$OJ_DB_HOST" in
    127.0.0.1|localhost|::1) ;;
    *) die "ci_rootless.sh 只允许本机数据库（当前 OJ_DB_HOST=$OJ_DB_HOST）" ;;
esac
[ "$OJ_DB_NAME" = "l_oj" ] || die "ci_rootless.sh 要求 OJ_DB_NAME=l_oj（当前 $OJ_DB_NAME）"
mysql_oj -N -B -e "SELECT COUNT(*) FROM submission" >/dev/null 2>&1 \
    || die "数据库未初始化或不可连接（先用 ci_db_init.sh 初始化）"
if pgrep -x oj_server >/dev/null 2>&1; then
    if [ "${OJ_CI_ALLOW_EXISTING_OJ:-}" = "1" ]; then
        info "警告：检测到已有 oj_server；按 OJ_CI_ALLOW_EXISTING_OJ=1 继续（仅当目标库与现有实例隔离时使用）"
    else
        die "检测到已有 oj_server 进程；为避免与生产/其他实例争抢共享队列，请先停止再运行（隔离库本地演练可设 OJ_CI_ALLOW_EXISTING_OJ=1）"
    fi
fi

info "集成测试目标库: ${OJ_DB_USER}@${OJ_DB_HOST}:${OJ_DB_PORT}/${OJ_DB_NAME}"
info "日志目录: $LOGDIR"
if [ "${CI:-}" != "true" ] && [ "${OJ_CI_YES:-}" != "1" ]; then
    if [ ! -t 0 ]; then
        die "非交互环境需要 CI=true 或 OJ_CI_YES=1 确认会写入目标库"
    fi
    read -r -p "该脚本会写入目标库并清理 pending/judging 队列，继续？[y/N] " ans
    [ "$ans" = "y" ] || [ "$ans" = "Y" ] || die "已取消"
fi

stop_active_env() {
    local keep="${1:-0}"
    if [ "$ENV_ACTIVE" = "1" ] && [ -n "$ACTIVE_WORKDIR" ] && [ -d "$ACTIVE_WORKDIR" ]; then
        if [ "$keep" = "1" ]; then
            "$TEST_ENV" stop --workdir "$ACTIVE_WORKDIR" --keep >/dev/null 2>&1 || true
        else
            "$TEST_ENV" stop --workdir "$ACTIVE_WORKDIR" >/dev/null 2>&1 || true
        fi
    fi
    ENV_ACTIVE=0
    ACTIVE_WORKDIR=""
}

archive_logs() {
    local label="$1"
    [ -n "${OJ_TEST_WORKDIR:-}" ] && [ -d "$OJ_TEST_WORKDIR/logs" ] || return 0
    mkdir -p "$LOGDIR/${label}_env_logs" || return 0
    cp -a "$OJ_TEST_WORKDIR/logs/." "$LOGDIR/${label}_env_logs/" 2>/dev/null || true
}

cleanup() {
    local rc=$?
    trap - EXIT
    stop_active_env 0
    exit "$rc"
}
trap cleanup EXIT

start_env() {
    local mode="$1" out
    out="$("$TEST_ENV" start --mode "$mode")" || return 1
    eval "$out"
    ENV_ACTIVE=1
    ACTIVE_WORKDIR="$OJ_TEST_WORKDIR"
    return 0
}

# run_suite <名称> <阶段标签> <命令...>
run_suite() {
    local name="$1" label="$2"; shift 2
    local log="$LOGDIR/$name.log" rc
    ( cd "$ROOT" && "$@" ) > "$log" 2>&1
    rc=$?
    if [ "$rc" -eq 0 ] && ! grep -Eq '\[FAIL\]|FAIL=[1-9]' "$log"; then
        ok "$name（rc=0）"
    else
        bad "$name（rc=$rc，日志: $log）"
        tail -n 25 "$log" >&2 || true
    fi
    return 0
}

run_phase() {
    local mode="$1" label="$2"; shift 2
    info "启动 $mode 临时环境（$label）"
    if ! start_env "$mode"; then
        bad "$label：test_env 启动失败"
        return 1
    fi
    local suite
    for suite in "$@"; do
        case "$suite" in
            judge) run_suite "$label-judge" "$label" bash "$ROOT/scripts/test/judge_regression.sh" ;;
            async) run_suite "$label-async" "$label" bash "$ROOT/scripts/test/async_regression.sh" ;;
            admin) run_suite "$label-admin" "$label" bash "$ROOT/scripts/test/admin_regression.sh" ;;
            draft) run_suite "$label-draft" "$label" bash "$ROOT/scripts/test/draft_regression.sh" ;;
            status) run_suite "$label-status" "$label" bash "$ROOT/scripts/test/problem_status_regression.sh" ;;
            *) bad "未知 suite: $suite" ;;
        esac
    done
    archive_logs "$label"
    if "$TEST_ENV" stop --workdir "$ACTIVE_WORKDIR" >/dev/null 2>&1; then
        ok "$label：临时环境清理完成"
        ENV_ACTIVE=0
        ACTIVE_WORKDIR=""
        return 0
    fi
    bad "$label：临时环境清理失败（保留环境供退出时重试）"
    return 1
}

info "阶段 1：sync 临时环境 / 判题回归"
if ! run_phase sync sync judge; then
    ABORT=1
fi

if [ "$ABORT" = "0" ]; then
    info "阶段 2：async 临时环境 / 异步、管理端、草稿、题目状态"
    if ! run_phase async async async admin draft status; then
        ABORT=1
    fi
fi

if [ "$ABORT" = "1" ]; then
    info "临时环境启动/清理异常，跳过后续阶段"
elif [ "$SKIP_FAULT" = "1" ]; then
    info "跳过故障注入（--skip-fault）"
else
    info "阶段 3：故障注入（共享 CI 库模式）"
    if [ -z "${OJ_DB_ROOT_USER:-}" ]; then
        bad "故障注入缺少 OJ_DB_ROOT_USER（F4 需要 root 杀连接）"
    else
        ( cd "$ROOT" && CI=true bash "$FAULT" --shared-db ) > "$LOGDIR/fault-injection.log" 2>&1
        rc=$?
        if [ "$rc" -eq 0 ] && ! grep -Eq '\[FAIL\]|FAIL=[1-9]' "$LOGDIR/fault-injection.log"; then
            ok "fault-injection（rc=0）"
        else
            bad "fault-injection（rc=$rc，日志: $LOGDIR/fault-injection.log）"
            tail -n 25 "$LOGDIR/fault-injection.log" >&2 || true
        fi
    fi
fi

echo
echo "============================================================"
echo "  CI rootless integration: PASS=$PASS FAIL=$FAIL"
echo "  日志目录: $LOGDIR"
echo "============================================================"
[ "$FAIL" -eq 0 ]
