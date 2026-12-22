#!/bin/bash
# ============================================================
# M0-4 一键全量回归
#
# 用于完成一个大模块/单元修改后的联合测试；日常针对单点改动请只跑对应脚本或单测，
# 不必每次全量（约定见 docs/ROADMAP.md §0）。
#
# 把「同步/异步切换、log 邮件后端、日志落盘」固化成一条命令：
#   sudo ./scripts/test/run_regression.sh                    # 全量（同步 judge + 异步 admin/forum/profile/email/account）
#   sudo ./scripts/test/run_regression.sh --with-offline     # 额外跑 judge --offline（判题机真下线）
#   ./scripts/test/run_regression.sh --unit-only             # 只跑单测（不需要 root）
#   ./scripts/test/run_regression.sh --no-restart --mode async
#                                                    # 不碰服务，对已手工准备的环境回归
#   sudo ./scripts/test/run_regression.sh --cleanup       # 跑完清理回归临时账号（默认保留测试数据）
#
# 设计要点：
#   * 只有 managed 模式（默认）需要 root：它会停 systemd 的 oj_server，手工拉起
#     同步/异步两个相位，跑完再恢复 systemd 服务与 conf 原样（trap 保证）。
#   * 邮件后端全程用环境变量 OJ_MAIL_BACKEND=log（脚本开头导出），不修改生产 conf/mail.conf；
#     因此即使生产环境 conf/mail.conf 配的是 curl，回归也会走 log 后端，不会误发真实邮件。
#   * 阶段失败不中断，全部跑完后汇总；任一阶段失败则退出码非 0。
#   * 默认保留回归创建的临时账号/提交/帖子（项目未上线，保留数据可让下次回归更快；
#     需要干净库时加 --cleanup 或在跑完后手工执行 scripts/tools/cleanup_test_data.sh）。
#   * 日志目录默认 /tmp/oj_regression_<时间戳>/，每个脚本一份 .log。
#
# 依赖：curl、python3、mysql、g++（单测）、systemd（managed）、runuser（root）。
# ============================================================
set -u -o pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OJ_DIR="$ROOT/apps/oj_server"
CS_DIR="$ROOT/apps/compile_server"
BASE="http://127.0.0.1:8080"
# 数据库连接参数：环境变量 / /etc/my-oj/db.env 优先，默认本机开发库
. "$ROOT/scripts/test/db_env.sh"
# 全量回归与所有阶段脚本强制 log 发信后端：环境变量优先级高于 conf/mail.conf，
# 保证生产 SMTP 配置下跑回归不会真的发信。
export OJ_MAIL_BACKEND=log
RUNNER="http://127.0.0.1:8081"
TS="$(date +%Y%m%d-%H%M%S)"

MANAGED=1
NO_RESTART=0
WITH_OFFLINE=0
UNIT_ONLY=0
NO_UNIT=0
CLEANUP=0
MODE=""
LOGDIR=""
RESULTS=()
FAILCOUNT=0
SKIPCOUNT=0
OJ_PID=""
SNAP=""
CONF_TOUCHED=0
COMPILE_TOUCHED=0
ORIG_OJ_ACTIVE=""
ORIG_CS_ACTIVE=""
ORIG_CS_UNITS=""
MACHINE_ADDRS=()
RESTORED=0
SERVICE_MANAGED=0

usage() {
    sed -n '2,13p' "$0" | sed 's/^# \{0,1\}//'
    cat <<'EOF'
选项：
  --with-offline    额外覆盖「判题机真下线」（judge_regression.sh --offline）
  --no-restart      不管理系统服务；需 --mode sync|async，环境由操作者准备
  --mode MODE       sync 或 async，仅与 --no-restart 搭配
  --unit-only       只编译并运行单测
  --no-unit         跳过单测
  --logdir DIR      自定义日志目录（默认 /tmp/oj_regression_<时间戳>）
  --cleanup         跑完后清理回归临时账号及其数据（默认保留）
  -h, --help        显示本帮助
EOF
}

die() { echo "[FATAL] $*" >&2; exit 1; }
info() { echo; echo "==> $*"; }
has_cmd() { command -v "$1" >/dev/null 2>&1; }

wait_http() {
    local url="$1" n="${2:-80}" i
    for i in $(seq 1 "$n"); do
        curl -s -m 1 -o /dev/null "$url" && return 0
        sleep 0.25
    done
    return 1
}

wait_port_free() {
    local port="$1" i
    for i in $(seq 1 40); do
        curl -s -m 1 -o /dev/null "http://127.0.0.1:$port/" 2>/dev/null || return 0
        sleep 0.1
    done
    return 1
}

# 启动运行前记录的所有 compile_server systemd 单元（8081 主单元 + 8082/8083 实例）
start_all_compile_units() {
    local u
    for u in $ORIG_CS_UNITS; do
        systemctl start "$u" 2>/dev/null || true
    done
}

wait_all_machines() {
    local addr n="${1:-60}" ok=0 total=0
    for addr in "${MACHINE_ADDRS[@]}"; do
        total=$((total + 1))
        if wait_http "http://$addr/hello" "$n"; then
            ok=$((ok + 1))
        fi
    done
    echo "   判题机就绪：$ok/$total"
    [ "$ok" = "$total" ]
}

stop_manual_oj() {
    pkill -x oj_server 2>/dev/null || true
    local i
    for i in $(seq 1 50); do
        pgrep -x oj_server >/dev/null 2>&1 || break
        sleep 0.1
    done
    pgrep -x oj_server >/dev/null 2>&1 && pkill -9 -x oj_server 2>/dev/null
    wait_port_free 8080 || true
}

restore_service_machine_conf() {
    [ -n "$SNAP" ] && [ -f "$SNAP/service_machine.conf" ] || return 0
    cp -p "$SNAP/service_machine.conf" "$OJ_DIR/conf/service_machine.conf" 2>/dev/null || true
    CONF_TOUCHED=0
}

restore_managed_env() {
    [ "$RESTORED" = 1 ] && return 0
    stop_manual_oj
    pkill -f "fake_compile_server.py" 2>/dev/null || true
    systemctl stop oj-regression-cs 2>/dev/null || true
    systemctl reset-failed oj-regression-cs 2>/dev/null || true
    rm -rf /tmp/oj_regress_payload
    [ "$CONF_TOUCHED" = 1 ] && restore_service_machine_conf

    # 手工 compile_server（judge --offline 用）清掉，再按运行前记录恢复全部 systemd 实例
    pkill -x compile_server 2>/dev/null || true
    sleep 0.3
    start_all_compile_units
    wait_all_machines 60 || echo "[WARN] 有判题机未在 15s 内就绪"
    if [ "$ORIG_OJ_ACTIVE" = "active" ] || [ "${OJ_SERVICE_STOPPED:-0}" = 1 ]; then
        systemctl start oj_server 2>/dev/null || true
        if ! wait_http "$BASE/all_questions" 60; then
            echo "[FATAL] oj_server 未能在 15s 内恢复，请手工执行：systemctl restart oj_server" >&2
            return 1
        fi
    fi
    RESTORED=1
    return 0
}

cleanup() {
    local rc=$?
    trap - EXIT
    set +u
    if [ "$MANAGED" = 1 ] && [ "$SERVICE_MANAGED" = 1 ] && [ "$RESTORED" = 0 ]; then
        echo
        echo "==> 清理：恢复服务与配置"
        restore_managed_env || rc=1
    fi
    if [ -n "$LOGDIR" ]; then
        echo
        echo "日志目录：$LOGDIR"
    fi
    exit "$rc"
}
trap cleanup EXIT

# ---------- 参数 ----------
while [ $# -gt 0 ]; do
    case "$1" in
        --with-offline) WITH_OFFLINE=1 ;;
        --no-restart)   NO_RESTART=1 ;;
        --mode)         MODE="${2:-}"; shift ;;
        --unit-only)    UNIT_ONLY=1 ;;
        --cleanup)      CLEANUP=1 ;;
        --no-unit)      NO_UNIT=1 ;;
        --logdir)       LOGDIR="${2:-}"; shift ;;
        -h|--help)      usage; exit 0 ;;
        *) echo "未知参数：$1" >&2; usage >&2; exit 2 ;;
    esac
    shift
done

LOGDIR="${LOGDIR:-/tmp/oj_regression_$TS}"
SERVER_LOG="$LOGDIR/server.log"
BUILD_DIR="$LOGDIR/build"
mkdir -p "$LOGDIR" "$BUILD_DIR" || die "无法创建日志目录 $LOGDIR"
: > "$SERVER_LOG"
chmod 644 "$SERVER_LOG"

# ---------- 单测 ----------
run_units() {
    local name="unit" log="$LOGDIR/unit.log" rc=0 t
    info "▶ 单元测试（queue_model / seccomp / markdown / metric_alert / jwt）"
    local build_ok=1
    ( cd "$OJ_DIR" && g++ -std=c++11 -I. -Iinfra -Imodel -I../../libs/common -o "$BUILD_DIR/queue_model_test" \
          "$ROOT/scripts/test/queue_model_test.cc" -lmysqlclient -lpthread ) >>"$log" 2>&1 || build_ok=0
    ( cd "$OJ_DIR" && g++ -std=c++11 -I. -Iview -o "$BUILD_DIR/markdown_test" \
          "$ROOT/scripts/test/markdown_test.cc" ) >>"$log" 2>&1 || build_ok=0
    ( cd "$ROOT" && g++ -std=c++11 -o "$BUILD_DIR/seccomp_test" \
          "$ROOT/scripts/test/seccomp_test.cc" ) >>"$log" 2>&1 || build_ok=0
    ( cd "$OJ_DIR" && g++ -std=c++11 -I. -o "$BUILD_DIR/metric_alert_test" \
          "$ROOT/scripts/test/metric_alert_test.cc" ) >>"$log" 2>&1 || build_ok=0
    ( cd "$ROOT" && g++ -std=c++11 -o "$BUILD_DIR/test_jwt" \
          "$ROOT/scripts/test/test_jwt.cc" -ljsoncpp -lcrypto ) >>"$log" 2>&1 || build_ok=0
    if [ "$build_ok" = 0 ]; then
        echo "   [FAIL] 单测编译失败，见 $log"
        tail -n 12 "$log" | sed 's/^/   /'
        RESULTS+=("unit|1")
        FAILCOUNT=$((FAILCOUNT + 1))
        return 0
    fi
    for t in queue_model_test seccomp_test markdown_test metric_alert_test test_jwt; do
        echo "---- $t ----" >>"$log"
        if [ "$(id -u)" -eq 0 ] && [ "$MANAGED" = 1 ]; then
            runuser -u lsir -- env PATH="$PATH" HOME=/home/lsir "$BUILD_DIR/$t" >>"$log" 2>&1 || rc=1
        else
            "$BUILD_DIR/$t" >>"$log" 2>&1 || rc=1
        fi
    done
    grep -E '\[PASS\]|\[FAIL\]|^PASS|^FAIL' "$log" | tail -n 4 | sed 's/^/   /'
    RESULTS+=("$name|$rc")
    [ "$rc" -ne 0 ] && FAILCOUNT=$((FAILCOUNT + 1))
    return 0
}

record_skip() {
    SKIPCOUNT=$((SKIPCOUNT + 1))
    RESULTS+=("$1|SKIP")
    echo "   [SKIP] $2"
}

# run_phase <名字> <执行者 root|lsir> <命令...>
run_phase() {
    local name="$1" as="$2"; shift 2
    local log="$LOGDIR/$name.log" rc=0
    info "▶ $name"
    if [ "$as" = "lsir" ] && [ "$(id -u)" -eq 0 ]; then
        runuser -u lsir -- env PATH="$PATH" HOME=/home/lsir \
            OJ_LOG="$SERVER_LOG" OJ_BASE="$BASE" OJ_MAIL_BACKEND=log \
            OJ_START_CMD="${OJ_START_CMD:-}" "$@" >"$log" 2>&1
        rc=$?
    else
        env OJ_LOG="$SERVER_LOG" OJ_BASE="$BASE" OJ_MAIL_BACKEND=log \
            OJ_START_CMD="${OJ_START_CMD:-}" "$@" >"$log" 2>&1
        rc=$?
    fi
    # 不少脚本按"跑完即成功"退出（不把 FAIL 计数映射成退出码），所以这里再扫一遍日志，
    # 否则 forum/offline 出现失败断言时 runner 会误判全绿。
    if [ "$rc" -eq 0 ] && grep -qE '\[FAIL\]|FAIL=[1-9]' "$log" 2>/dev/null; then
        rc=97
        echo "   [FAIL] 日志里有失败断言（脚本退出码为 0），完整输出：$log"
    fi
    tail -n 4 "$log" | sed 's/^/   /'
    RESULTS+=("$name|$rc")
    if [ "$rc" -ne 0 ]; then
        FAILCOUNT=$((FAILCOUNT + 1))
        echo "   [FAIL] $name 退出码 $rc，完整输出：$log"
    fi
    return 0
}

# ---------- 服务管理（managed） ----------
start_oj() {
    local mode="$1"
    stop_manual_oj
    if [ "$(id -u)" -eq 0 ]; then
        runuser -u lsir -- env -C "$OJ_DIR" PATH="$PATH" HOME=/home/lsir \
            OJ_ASYNC_JUDGE="$mode" OJ_MAIL_BACKEND=log \
            "$OJ_DIR/oj_server" >>"$SERVER_LOG" 2>&1 &
    else
        ( cd "$OJ_DIR" && OJ_ASYNC_JUDGE="$mode" OJ_MAIL_BACKEND=log \
              "$OJ_DIR/oj_server" >>"$SERVER_LOG" 2>&1 & )
    fi
    if ! wait_http "$BASE/all_questions" 80; then
        tail -n 20 "$SERVER_LOG" | sed 's/^/   /'
        die "oj_server（mode=$mode）未在 20s 内就绪，见 $SERVER_LOG"
    fi
    local n
    n=$(pgrep -x oj_server 2>/dev/null | wc -l)
    [ "$n" -eq 1 ] || die "期望 1 个 oj_server 进程，实际 $n（检查 systemd 服务是否已停）"
    echo "   oj_server 已就绪（OJ_ASYNC_JUDGE=$mode，日志 $SERVER_LOG）"
}

# ---------- 参数校验 ----------
if [ "$NO_RESTART" = 1 ]; then
    MANAGED=0
    [ -n "$MODE" ] || die "--no-restart 需要配合 --mode sync|async"
    case "$MODE" in sync|async) ;; *) die "--mode 只能是 sync 或 async" ;; esac
elif [ "$NO_RESTART" = 0 ] && [ "$UNIT_ONLY" = 0 ]; then
    [ "$(id -u)" -eq 0 ] || die "全量回归需要 root（sudo）。没有 sudo 时可用：--unit-only 或 --no-restart --mode ..."
fi

# ---------- 单测阶段（不需要服务） ----------
[ "$NO_UNIT" = 0 ] && run_units
if [ "$UNIT_ONLY" = 1 ]; then
    echo
    echo "== 汇总：unit=${FAILCOUNT} 个失败项 =="
    [ "$FAILCOUNT" -eq 0 ] && echo "  结果：全部通过" || echo "  结果：有失败"
    exit "$([ "$FAILCOUNT" -eq 0 ] && echo 0 || echo 1)"
fi

# ---------- no-restart：只跑与现有服务模式兼容的脚本 ----------
if [ "$NO_RESTART" = 1 ]; then
    for c in curl python3 mysql; do has_cmd "$c" || die "缺少命令：$c"; done
    wait_http "$BASE/all_questions" 20 || die "$BASE 不可达，请先准备服务"
    LOG_BACKEND=$(grep -E '^[[:space:]]*backend[[:space:]]*=' "$OJ_DIR/conf/mail.conf" 2>/dev/null | head -1 | sed 's/.*=//' | tr -d ' \r')
    [ -f "$SERVER_LOG" ] && [ -s "$SERVER_LOG" ] || echo "   [WARN] $SERVER_LOG 为空，email/account 可能拿不到验证码"
    if [ "$MODE" = "sync" ]; then
        run_phase judge lsir bash "$ROOT/scripts/test/judge_regression.sh"
        if [ "$(id -u)" -eq 0 ]; then
            run_phase scale root bash "$ROOT/scripts/test/scale_check.sh"
        else
            record_skip scale "scale_check 需要 root（systemctl 控制判题机实例）"
        fi
    else
        run_phase async lsir bash "$ROOT/scripts/test/async_regression.sh"
        run_phase admin lsir bash "$ROOT/scripts/test/admin_regression.sh"
        run_phase forum lsir bash "$ROOT/scripts/test/forum_regression.sh"
        run_phase profile lsir bash "$ROOT/scripts/test/profile_regression.sh"
        run_phase problemlist lsir bash "$ROOT/scripts/test/problemlist_regression.sh"
        run_phase draft lsir bash "$ROOT/scripts/test/draft_regression.sh"
        run_phase problem_status lsir bash "$ROOT/scripts/test/problem_status_regression.sh"
        if [ "$LOG_BACKEND" = "log" ] || [ "${OJ_MAIL_BACKEND:-}" = "log" ]; then
            run_phase email lsir bash "$ROOT/scripts/test/email_regression.sh"
            run_phase account lsir bash "$ROOT/scripts/test/account_regression.sh"
        else
            record_skip email "conf 后端=$LOG_BACKEND 且未设 OJ_MAIL_BACKEND=log"
            record_skip account "conf 后端=$LOG_BACKEND 且未设 OJ_MAIL_BACKEND=log"
        fi
    fi
    record_skip offline_regression "--no-restart 不管理服务，offline_regression 会重启 oj_server"
    echo
    echo "== 汇总 =="
    for r in "${RESULTS[@]}"; do echo "   ${r%%|*}  ${r##*|}"; done
    echo "   失败项：$FAILCOUNT，跳过：$SKIPCOUNT"
    exit "$([ "$FAILCOUNT" -eq 0 ] && echo 0 || echo 1)"
fi

# ---------- managed 前置检查 ----------
for c in curl python3 mysql g++ systemctl runuser; do has_cmd "$c" || die "缺少命令：$c"; done
[ -x "$OJ_DIR/oj_server" ] || die "缺少 $OJ_DIR/oj_server，请先编译"
[ -x "$CS_DIR/compile_server" ] || die "缺少 $CS_DIR/compile_server，请先编译"
[ -f "$CS_DIR/conf/judge_token" ] || die "缺少 $CS_DIR/conf/judge_token"
[ -f "$OJ_DIR/conf/service_machine.conf" ] || die "缺少 service_machine.conf"
mysql_oj -N -B -e "SELECT 1" >/dev/null 2>&1 || die "MySQL 连接失败（${OJ_DB_USER}@${OJ_DB_HOST}:${OJ_DB_PORT}/${OJ_DB_NAME}）"
wait_http "$BASE/all_questions" 20 || die "当前 oj_server 不可达；managed 模式需要先有一个可运行实例（用于记录原始状态）"

# 判题机配置通常不止 8081：记录 conf 里的全部地址，并在开跑前确认它们已启动。
# 注意 service_machine.conf 是 oj_server 启动时一次性加载的，改完必须重启 oj_server。
while IFS= read -r line; do
    line="$(printf '%s' "$line" | tr -d ' \r')"
    case "$line" in ''|\#*) continue ;; esac
    MACHINE_ADDRS+=("$line")
done < "$OJ_DIR/conf/service_machine.conf"
[ "${#MACHINE_ADDRS[@]}" -ge 1 ] || die "service_machine.conf 里没有可用判题机"
ORIG_CS_UNITS=$(systemctl list-units --all --no-legend 'compile_server*' 2>/dev/null \
    | awk '{print $1}' | grep -E '^compile_server(@[0-9]+\.service|\.service)$' | tr '\n' ' ')
echo "==> 判题机配置：${MACHINE_ADDRS[*]}"
wait_all_machines 20 || die "有判题机未启动；请先 systemctl start 对应 compile_server 实例"

ORIG_OJ_ACTIVE=$(systemctl is-active oj_server 2>/dev/null || true)
ORIG_CS_ACTIVE=$(systemctl is-active compile_server 2>/dev/null || true)
echo "==> 原始状态：oj_server=${ORIG_OJ_ACTIVE:-unknown} compile_server=${ORIG_CS_ACTIVE:-unknown}"

SNAP=$(mktemp -d /tmp/oj_regression_snap.XXXXXX) || die "mktemp 失败"
cp -p "$OJ_DIR/conf/mail.conf" "$SNAP/mail.conf" 2>/dev/null || true
cp -p "$OJ_DIR/conf/service_machine.conf" "$SNAP/service_machine.conf" || die "备份 service_machine.conf 失败"
ORIG_CONF_SHA=$(sha256sum "$OJ_DIR/conf/service_machine.conf" | awk '{print $1}')

# 测试脚本靠"发验证码 -> 从日志读码 -> 注册账号"准备数据；上一次中断或手工调试可能
# 留下测试域名的验证码行，60s 冷却/20 封每小时的限制会让下一次全量回归拿不到验证码。
# 这里只清测试域名的记录（不影响正式账号），保证回归可重复执行。
mysql_oj -e "DELETE FROM email_token WHERE email LIKE '%@example.com' OR email LIKE '%@oj.invalid' OR email LIKE '%@my-oj.local'" >/dev/null 2>&1 || true

SERVICE_MANAGED=1
OJ_SERVICE_STOPPED=1
systemctl stop oj_server 2>/dev/null || true
stop_manual_oj
start_all_compile_units
if ! wait_all_machines 60; then
    die "判题机未全部就绪，无法回归（先检查 systemctl status compile_server*）"
fi

# ---------- 同步相位：judge ----------
# 注意：admin_regression.sh 的判题断言按异步语义写的（从 /judge 响应拿 submission_id
# 再轮询 DB），同步模式下 /judge 不返回 submission_id，会假失败；所以 admin 放到异步相位。
info "阶段 A：同步模式（judge）"
start_oj 0
run_phase judge lsir bash "$ROOT/scripts/test/judge_regression.sh"
stop_manual_oj

# ---------- 扩容自检：使用 conf 里已配置的 N 台常驻实例 ----------
info "阶段 B：扩容自检（${#MACHINE_ADDRS[@]} 台判题机）"
if [ "${#MACHINE_ADDRS[@]}" -ge 2 ]; then
    start_oj 0
    run_phase scale root bash "$ROOT/scripts/test/scale_check.sh"
    stop_manual_oj
else
    record_skip scale "conf 里只有 1 台判题机，无法测横向扩容"
fi

# ---------- 可选：判题机真下线（judge --offline） ----------
if [ "$WITH_OFFLINE" = 1 ]; then
    info "阶段 C：判题机真下线（judge --offline）"
    COMPILE_TOUCHED=1
    systemctl stop compile_server 2>/dev/null || true
    pkill -x compile_server 2>/dev/null || true
    wait_port_free 8081 || die "8081 仍被占用"
    systemctl reset-failed oj-regression-cs 2>/dev/null || true
    MANUAL_CS=0
    if systemd-run --unit=oj-regression-cs --uid=ojrun --gid=ojrun \
           --working-directory="$CS_DIR" "$CS_DIR/compile_server" 8081 \
           >"$LOGDIR/compile_manual.log" 2>&1; then
        wait_http "$RUNNER/hello" 40 && MANUAL_CS=1
    fi
    if [ "$MANUAL_CS" = 0 ]; then
        echo "   [WARN] 无法启动临时 compile_server，跳过 judge --offline"
        record_skip judge_offline "临时 compile_server 启动失败，见 compile_manual.log"
        systemctl stop oj-regression-cs 2>/dev/null || true
        systemctl reset-failed oj-regression-cs 2>/dev/null || true
        systemctl start compile_server 2>/dev/null || true
        wait_http "$RUNNER/hello" 60 || true
        COMPILE_TOUCHED=0
    else
        # 判题机真下线 = "全部判题机都不可用"。多台常驻实例时，把 conf 临时收成一台再测，
        # 否则 pkill 之后其余实例可能先恢复，请求未必真的全下线，断言会偶发失败。
        head -1 "$SNAP/service_machine.conf" > "$OJ_DIR/conf/service_machine.conf"
        CONF_TOUCHED=1
        start_oj 0
        run_phase judge_offline root env OJ_START_CMD="systemctl start compile_server" \
            bash "$ROOT/scripts/test/judge_regression.sh" --offline
        stop_manual_oj
        rm -rf /tmp/oj_regress_payload
        systemctl stop oj-regression-cs 2>/dev/null || true
        systemctl reset-failed oj-regression-cs 2>/dev/null || true
        # judge --offline 的 pkill 会 SIGTERM 掉所有 compile_server（含 8082/8083），
        # systemd 对 SIGTERM 视为正常停止、不会自动拉起，所以这里必须全部显式恢复。
        start_all_compile_units
        COMPILE_TOUCHED=0
        restore_service_machine_conf
        wait_all_machines 60 || echo "[WARN] 判题机恢复超时"
    fi
fi

# ---------- 离线假判题机（无需 g++/root/真实判题机） ----------
info "阶段 D：离线假判题机（offline_regression.sh）"
stop_manual_oj
run_phase offline lsir bash "$ROOT/scripts/test/offline_regression.sh"
stop_manual_oj
pkill -f "fake_compile_server.py" 2>/dev/null || true
restore_service_machine_conf

# ---------- 异步相位：async + admin + forum + profile + problemlist + draft + problem_status + email + account ----------
info "阶段 E：异步模式（async / admin / forum / profile / problemlist / draft / problem_status / email / account）"
start_oj 1
run_phase async lsir bash "$ROOT/scripts/test/async_regression.sh"
run_phase admin lsir bash "$ROOT/scripts/test/admin_regression.sh"
run_phase forum lsir bash "$ROOT/scripts/test/forum_regression.sh"
run_phase profile lsir bash "$ROOT/scripts/test/profile_regression.sh"
run_phase problemlist lsir bash "$ROOT/scripts/test/problemlist_regression.sh"
run_phase draft lsir bash "$ROOT/scripts/test/draft_regression.sh"
run_phase problem_status lsir bash "$ROOT/scripts/test/problem_status_regression.sh"
run_phase email lsir bash "$ROOT/scripts/test/email_regression.sh"
run_phase account lsir bash "$ROOT/scripts/test/account_regression.sh"
stop_manual_oj

# ---------- 恢复与兜底清理 ----------
info "恢复：service_machine.conf / mail.conf / systemd 服务"
restore_service_machine_conf
if [ -f "$SNAP/mail.conf" ] && ! cmp -s "$SNAP/mail.conf" "$OJ_DIR/conf/mail.conf"; then
    echo "   [WARN] mail.conf 被改动，按备份恢复"
    cp -p "$SNAP/mail.conf" "$OJ_DIR/conf/mail.conf"
fi
restore_managed_env || die "服务恢复失败，请手工 systemctl restart oj_server"
echo "   oj_server $(systemctl is-active oj_server) / compile_server $(systemctl is-active compile_server)"
wait_all_machines 30 && echo "   全部判题机已恢复" || echo "   [WARN] 有判题机未恢复"
echo "   配置文件校验：$(sha256sum "$OJ_DIR/conf/service_machine.conf" | awk '{print $1}' | sed 's/^/sha256=/' )"
[ "$(sha256sum "$OJ_DIR/conf/service_machine.conf" | awk '{print $1}')" = "$ORIG_CONF_SHA" ] \
    && echo "   service_machine.conf 已恢复原样" \
    || echo "   [WARN] service_machine.conf 与原始校验和不一致"

# 测试遗留兜底：queue_model 自己的 TESTQ 临时行（先清事件再清提交）
mysql_oj -e "DELETE je FROM judge_event je JOIN submission s ON s.id=je.submission_id WHERE s.question_number='TESTQ'; DELETE FROM submission WHERE question_number='TESTQ'" >/dev/null 2>&1 || true
    mysql_oj -N -B -e "DELETE i FROM problem_set_item i JOIN problem_set s ON s.id=i.set_id WHERE s.title LIKE '\\_\\_m42test\\_%'" 2>/dev/null || true
    mysql_oj -N -B -e "DELETE FROM problem_set WHERE title LIKE '\\_\\_m42test\\_%'" 2>/dev/null || true

# M1-4：本 runner 自建的临时账号（judge/async 的 regress01、admin/forum/scale 的 admin01）
# 以及它们产生的提交/帖子/审计/令牌。项目未上线，默认保留这些数据：下次回归能直接复用
# 账号，少发验证码、少清理，跑得更快。需要干净库（发布前/专项验证）时加 --cleanup。
if [ "$CLEANUP" = 1 ] && [ -x "$ROOT/scripts/tools/cleanup_test_data.sh" ]; then
    # root 跑 runner 时降权到 lsir 执行：备份目录/文件保持由站点用户持有，后续手工维护不需要 sudo。
    if [ "$(id -u)" -eq 0 ]; then
        runuser -u lsir -- bash "$ROOT/scripts/tools/cleanup_test_data.sh" --apply --quiet \
            --user regress01 --user admin01 >"$LOGDIR/cleanup.log" 2>&1 \
            || echo "   [WARN] 回归临时账号清理失败，见 $LOGDIR/cleanup.log"
    else
        bash "$ROOT/scripts/tools/cleanup_test_data.sh" --apply --quiet \
            --user regress01 --user admin01 >"$LOGDIR/cleanup.log" 2>&1 \
            || echo "   [WARN] 回归临时账号清理失败，见 $LOGDIR/cleanup.log"
    fi
elif [ "$CLEANUP" = 1 ]; then
    echo "   [WARN] 缺少 scripts/tools/cleanup_test_data.sh，回归临时账号未清理"
else
    echo "   [INFO] 默认保留回归测试数据（--cleanup 可在跑完后清理）"
fi

# ---------- 汇总 ----------
echo
echo "================ 回归汇总 ================"
for r in "${RESULTS[@]}"; do
    printf '  %-18s %s\n' "${r%%|*}" "${r##*|}"
done
echo "  失败项：$FAILCOUNT    跳过：$SKIPCOUNT"
[ "$FAILCOUNT" -eq 0 ] && echo "  结果：全部通过" || echo "  结果：有失败，见 $LOGDIR"
echo "=========================================="
exit "$([ "$FAILCOUNT" -eq 0 ] && echo 0 || echo 1)"
