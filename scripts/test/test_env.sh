#!/bin/bash
# ============================================================
# 无 root / 无 systemd 的临时测试环境（D1-a）
#
# 在普通用户下启动一套独立的 compile_server + oj_server：
#   - 只监听 127.0.0.1 的临时端口，默认 18080/18081，拒绝生产端口 8080/8081-8083
#   - 题库目录复制到临时目录，assets 符号链接，conf 临时生成
#   - 随机 JWT / 判题 token；日志、cookie、pid 都在临时目录
#   - 数据库沿用 db_env.sh 解析出的库（默认本机开发库），启动时会打印目标库
#   - 启动后只向标准输出打印一行 source '<env.sh>'，用法：
#       eval "$(./scripts/test/test_env.sh start --mode async)"
#       ./scripts/test/test_env.sh stop
#
# 注意：临时环境不做迁移，不做数据清理；数据库是共享的本机开发库。
# admin/async 回归通过环境变量拿到题库与邮件配置副本，直接在本环境跑。
# ============================================================
set -u -o pipefail
umask 077

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OJ_DIR="$ROOT/apps/oj_server"
CS_DIR="$ROOT/apps/compile_server"
OJ_BIN="$OJ_DIR/oj_server"
CS_BIN="$CS_DIR/compile_server"

DEFAULT_OJ_PORT=18080
DEFAULT_COMPILE_PORTS="18081"

# shellcheck source=db_env.sh
. "$ROOT/scripts/test/db_env.sh"
export OJ_DB_HOST OJ_DB_PORT OJ_DB_USER OJ_DB_PASS OJ_DB_NAME
export OJ_MAIL_BACKEND=log

STARTED_OK=0
CLEANUP_WORKDIR=""

info() { echo "==> $*" >&2; }

die() {
    echo "[FATAL] $*" >&2
    exit 1
}

usage() {
    cat <<'EOF'
用法（必须在普通用户下执行）：
  test_env.sh start [--mode sync|async] [--oj-port 18080]
                    [--compile-ports "18081 18082"] [--workdir /tmp/...]
                    [--db-name l_oj]
  test_env.sh stop [--workdir /tmp/...] [--keep]
  test_env.sh status [--workdir /tmp/...]
  test_env.sh selftest

start 只向 stdout 打印一行 source '<临时目录>/env.sh'，请配合 eval 使用：
  eval "$(./scripts/test/test_env.sh start --mode sync)"
  ./scripts/test/judge_regression.sh
  ./scripts/test/test_env.sh stop

stop 默认停止并删除临时目录；--keep 保留日志/conf/题库副本。
selftest 会用 sync 和 async 各跑一遍启动、探活、token 校验和清理。
EOF
}

is_port() {
    case "${1:-}" in
        ''|*[!0-9]*) return 1 ;;
    esac
    [ "$1" -ge 1 ] && [ "$1" -le 65535 ]
}

is_reserved_port() {
    case "${1:-}" in
        8080|8081|8082|8083) return 0 ;;
        *) return 1 ;;
    esac
}

# 0 = 端口有监听/被占用，1 = 可用
port_in_use() {
    local port="$1"
    if command -v ss >/dev/null 2>&1; then
        if ss -ltnH "sport = :$port" 2>/dev/null | grep -q .; then
            return 0
        fi
        return 1
    fi
    python3 - "$port" <<'PY' >/dev/null 2>&1
import socket
import sys
s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
try:
    s.bind(("127.0.0.1", int(sys.argv[1])))
except OSError:
    sys.exit(0)
finally:
    s.close()
sys.exit(1)
PY
}

rand_hex() {
    local bytes="$1"
    if command -v openssl >/dev/null 2>&1; then
        openssl rand -hex "$bytes"
    else
        od -An -tx1 -N "$bytes" /dev/urandom | tr -d ' \n'
    fi
}

wait_http() {
    local url="$1" tries="${2:-80}" i
    for ((i = 0; i < tries; i++)); do
        if curl -s -m 1 -o /dev/null "$url"; then
            return 0
        fi
        sleep 0.25
    done
    return 1
}

wait_port_free() {
    local port="$1" i
    for ((i = 0; i < 100; i++)); do
        if ! port_in_use "$port"; then
            return 0
        fi
        sleep 0.1
    done
    return 1
}

# 只停属于本临时环境的进程：核对 /proc/<pid>/cwd 和 cmdline，
# 防止 pid 复用或 env 文件拿错时误杀生产服务。
stop_pid_file() {
    local file="$1" expected_cwd="$2" expected_bin="$3" label="$4"
    local pid sid cmd cwd i
    [ -f "$file" ] || return 0
    pid="$(cat "$file" 2>/dev/null || true)"
    [ -n "$pid" ] || return 0
    case "$pid" in
        *[!0-9]*) info "忽略非法 pid 文件: $file" >&2; return 0 ;;
    esac
    if ! kill -0 "$pid" 2>/dev/null; then
        rm -f "$file"
        return 0
    fi
    cwd="$(readlink "/proc/$pid/cwd" 2>/dev/null || true)"
    cmd="$(tr '\0' ' ' < "/proc/$pid/cmdline" 2>/dev/null || true)"
    if [ "$cwd" != "$expected_cwd" ] || [ -z "$cmd" ] || [[ "$cmd" != *"$expected_bin"* ]]; then
        info "跳过 $label (pid=$pid)：不属于当前临时环境（cwd=$cwd）" >&2
        return 0
    fi
    info "停止 $label (pid=$pid)"
    sid="$(ps -o sid= -p "$pid" 2>/dev/null | tr -d ' ' || true)"
    # start 用 setsid 让服务成为会话/进程组首；正常情况可整组停掉编译子进程。
    if [ -n "$sid" ] && [ "$sid" = "$pid" ]; then
        kill -TERM -- "-$pid" 2>/dev/null || kill -TERM "$pid" 2>/dev/null || true
    else
        kill -TERM "$pid" 2>/dev/null || true
    fi
    for ((i = 0; i < 100; i++)); do
        kill -0 "$pid" 2>/dev/null || break
        sleep 0.1
    done
    if kill -0 "$pid" 2>/dev/null; then
        info "$label 未在 10s 内退出，强制结束" >&2
        if [ -n "$sid" ] && [ "$sid" = "$pid" ]; then
            kill -KILL -- "-$pid" 2>/dev/null || true
        else
            kill -KILL "$pid" 2>/dev/null || true
        fi
        sleep 0.3
    fi
    rm -f "$file"
    return 0
}

stop_env() {
    local wd="$1" keep="${2:-0}" rc=0
    local ports="" p f
    [ -f "$wd/.oj_test_env" ] || {
        echo "[FATAL] 不是 test_env 创建的目录: $wd" >&2
        return 1
    }

    # 先停调度端，再停判题端，避免停机期间产生新的判题请求。
    if [ -f "$wd/run/oj.pid" ]; then
        stop_pid_file "$wd/run/oj.pid" "$wd/oj" "$OJ_BIN" "oj_server"
    fi
    for f in "$wd"/run/compile_*.pid; do
        [ -f "$f" ] || continue
        stop_pid_file "$f" "$wd/cs" "$CS_BIN" "compile_server"
    done

    if [ -f "$wd/env.sh" ]; then
        # shellcheck disable=SC1090
        ports="$( . "$wd/env.sh"; printf '%s %s' "$OJ_TEST_OJ_PORT" "$OJ_TEST_COMPILE_PORTS" )"
    fi
    for p in $ports; do
        [ -n "$p" ] || continue
        if ! wait_port_free "$p"; then
            info "端口 $p 仍被监听，暂不清理 $wd" >&2
            rc=1
        fi
    done

    if ls "$wd"/run/*.pid >/dev/null 2>&1; then
        info "仍有未能确认停止的进程，保留 $wd 供排查" >&2
        rc=1
    fi

    if [ "$rc" -ne 0 ]; then
        keep=1
    fi
    if [ "$keep" = 0 ]; then
        case "$wd" in
            /tmp/*) rm -rf -- "$wd" ;;
            *) info "工作目录不在 /tmp，拒绝自动清理: $wd" >&2 ;;
        esac
    else
        info "临时环境已停止，保留目录: $wd"
    fi
    return "$rc"
}

cleanup_start_failure() {
    local rc=$?
    if [ "${STARTED_OK:-0}" != "1" ] && [ -n "${CLEANUP_WORKDIR:-}" ] && \
       [ -f "$CLEANUP_WORKDIR/.oj_test_env" ]; then
        info "启动失败，清理临时环境: $CLEANUP_WORKDIR" >&2
        stop_env "$CLEANUP_WORKDIR" 0 >&2 || true
    fi
    exit "$rc"
}

start_cmd() {
    local mode="async" oj_port="$DEFAULT_OJ_PORT"
    local compile_ports="$DEFAULT_COMPILE_PORTS" workdir="" db_name=""
    while [ $# -gt 0 ]; do
        case "$1" in
            --mode|--oj-port|--compile-ports|--workdir|--db-name)
                [ $# -ge 2 ] || die "选项 $1 缺少参数"
                case "$1" in
                    --mode) mode="$2" ;;
                    --oj-port) oj_port="$2" ;;
                    --compile-ports) compile_ports="$2" ;;
                    --workdir) workdir="$2" ;;
                    --db-name) db_name="$2" ;;
                esac
                shift 2
                ;;
            -h|--help) usage; return 0 ;;
            *) die "未知参数: $1（使用 --help 查看用法）" ;;
        esac
    done

    case "$mode" in
        sync|async) ;;
        *) die "--mode 只能是 sync 或 async" ;;
    esac
    case "$oj_port" in
        ''|*[!0-9]*) die "--oj-port 必须是数字" ;;
    esac
    is_port "$oj_port" || die "--oj-port 超出范围: $oj_port"
    compile_ports="$(printf '%s' "$compile_ports" | tr ',' ' ')"
    [ -n "$compile_ports" ] || die "--compile-ports 不能为空"
    if [ -n "$db_name" ]; then
        if [ "$db_name" != "$(printf '%s' "$db_name" | tr -cd 'A-Za-z0-9_')" ]; then
            die "--db-name 只能包含字母、数字、下划线"
        fi
        export OJ_DB_NAME="$db_name"
    fi

    # 安全边界：root 下的 compile_server 会直接退出；也不允许碰生产端口。
    if [ "$(id -u)" -eq 0 ]; then
        die "不要以 root 启动临时环境（compile_server 也拒绝 root），请用普通用户运行"
    fi
    local p all_ports="$oj_port $compile_ports" seen=" "
    for p in $all_ports; do
        is_port "$p" || die "端口无效: $p"
        if is_reserved_port "$p"; then
            die "端口 $p 是生产端口（8080/8081-8083），临时环境拒绝使用"
        fi
        case "$seen" in
            *" $p "*) die "端口重复: $p" ;;
        esac
        seen="$seen$p "
        if port_in_use "$p"; then
            die "端口 $p 已被占用，拒绝启动（换一个 --oj-port/--compile-ports）"
        fi
    done

    for bin in "$OJ_BIN" "$CS_BIN"; do
        [ -x "$bin" ] || die "缺少可执行文件: $bin（请先 make）"
    done
    for cmd in curl mysql setsid; do
        command -v "$cmd" >/dev/null 2>&1 || die "缺少命令: $cmd"
    done
    if ! command -v ss >/dev/null 2>&1 && ! command -v python3 >/dev/null 2>&1; then
        die "需要 ss 或 python3 来检测端口占用"
    fi

    info "数据库: ${OJ_DB_USER}@${OJ_DB_HOST}:${OJ_DB_PORT}/${OJ_DB_NAME}（测试会写入这个库）"
    mysql_oj -N -B -e "SELECT 1" >/dev/null 2>&1 || die "无法连接数据库（见 db_env.sh / OJ_DB_*）"
    mysql_oj -N -B -e "SELECT 1 FROM problem LIMIT 1" >/dev/null 2>&1 || \
        die "数据库缺少 problem 表，请先完成迁移/导入题库"

    if [ -z "$workdir" ]; then
        workdir="$(mktemp -d /tmp/oj_test_env.XXXXXX)" || die "创建临时目录失败"
    else
        case "$workdir" in
            /tmp/*) ;;
            *) die "--workdir 必须位于 /tmp 下" ;;
        esac
        [ ! -e "$workdir" ] || die "--workdir 已存在: $workdir"
        mkdir -p "$workdir" || die "创建 --workdir 失败: $workdir"
    fi
    chmod 700 "$workdir"
    CLEANUP_WORKDIR="$workdir"
    STARTED_OK=0
    trap cleanup_start_failure EXIT

    cat > "$workdir/.oj_test_env" <<EOF
version=1
root=$ROOT
created=$(date '+%F %T')
EOF
    mkdir -p "$workdir/oj/conf" "$workdir/cs/temp" "$workdir/logs" "$workdir/run" || \
        die "创建临时工作目录失败: $workdir"

    info "复制题库到临时目录（不修改仓库 questions/）..."
    cp -a "$OJ_DIR/questions" "$workdir/oj/questions" || die "复制题库失败"
    rm -rf "$workdir/oj/questions/.staging" "$workdir/oj/questions/_deleted"
    ln -s "$OJ_DIR/assets" "$workdir/oj/assets" || die "创建 assets 符号链接失败"

    : > "$workdir/oj/conf/service_machine.conf"
    for p in $compile_ports; do
        echo "127.0.0.1: $p" >> "$workdir/oj/conf/service_machine.conf"
    done
    cat > "$workdir/oj/conf/mail.conf" <<EOF
# test_env.sh 生成，仅用于临时测试环境
backend = log
from = no-reply@oj.test
base_url = http://127.0.0.1:$oj_port
EOF

    local token jwt_secret first_runner="" pid log code
    token="$(rand_hex 16)"
    jwt_secret="$(rand_hex 32)"

    for p in $compile_ports; do
        log="$workdir/logs/compile_server_$p.log"
        ( cd "$workdir/cs" && exec setsid env OJ_JUDGE_TOKEN="$token" \
            "$CS_BIN" "$p" 127.0.0.1 ) </dev/null >>"$log" 2>&1 &
        pid=$!
        echo "$pid" > "$workdir/run/compile_$p.pid"
        if ! wait_http "http://127.0.0.1:$p/hello" 120; then
            tail -n 20 "$log" >&2
            die "compile_server($p) 未就绪"
        fi
        code="$(curl -s -m 2 -o /dev/null -w '%{http_code}' \
            -H "X-Judge-Token: $token" "http://127.0.0.1:$p/ping" || true)"
        if [ "$code" != "200" ]; then
            tail -n 20 "$log" >&2
            die "compile_server($p) 判题 token 校验失败（HTTP ${code:-000}）"
        fi
        info "compile_server 就绪: 127.0.0.1:$p (pid=$pid)"
        [ -n "$first_runner" ] || first_runner="http://127.0.0.1:$p"
    done

    local async_value=1 oj_log="$workdir/logs/oj_server.log"
    [ "$mode" = "sync" ] && async_value=0
    ( cd "$workdir/oj" && exec setsid env \
        OJ_ASYNC_JUDGE="$async_value" \
        OJ_MAIL_BACKEND=log \
        OJ_BASE_URL="http://127.0.0.1:$oj_port" \
        OJ_JWT_SECRET="$jwt_secret" \
        OJ_JUDGE_TOKEN="$token" \
        OJ_LISTEN_ADDR="127.0.0.1" \
        OJ_LISTEN_PORT="$oj_port" \
        "$OJ_BIN" ) </dev/null >>"$oj_log" 2>&1 &
    pid=$!
    echo "$pid" > "$workdir/run/oj.pid"
    if ! wait_http "http://127.0.0.1:$oj_port/all_questions" 160; then
        tail -n 30 "$oj_log" >&2
        die "oj_server 未就绪（日志: $oj_log）"
    fi
    if [ "$mode" = "async" ]; then
        grep -q "异步判题已开启" "$oj_log" || { tail -n 30 "$oj_log" >&2; die "异步判题未按预期开启"; }
    else
        grep -q "异步判题已关闭" "$oj_log" || { tail -n 30 "$oj_log" >&2; die "同步判题未按预期开启"; }
    fi
    info "oj_server 就绪: http://127.0.0.1:$oj_port (pid=$pid, mode=$mode)"

    {
        echo "# 由 scripts/test/test_env.sh 生成，勿提交"
        printf 'export OJ_TEST_ENV=1\n'
        printf 'export OJ_TEST_WORKDIR=%q\n' "$workdir"
        printf 'export OJ_TEST_MODE=%q\n' "$mode"
        printf 'export OJ_TEST_OJ_PORT=%q\n' "$oj_port"
        printf 'export OJ_TEST_COMPILE_PORTS=%q\n' "$compile_ports"
        printf 'export OJ_BASE=%q\n' "http://127.0.0.1:$oj_port"
        printf 'export OJ_RUNNER=%q\n' "$first_runner"
        printf 'export OJ_LOG=%q\n' "$oj_log"
        printf 'export OJ_SERVICE_CONF=%q\n' "$workdir/oj/conf/service_machine.conf"
        printf 'export OJ_QUESTIONS_DIR=%q\n' "$workdir/oj/questions"
        printf 'export OJ_MAIL_CONF=%q\n' "$workdir/oj/conf/mail.conf"
        printf 'export OJ_MAIL_BACKEND=log\n'
        printf 'export OJ_BASE_URL=%q\n' "http://127.0.0.1:$oj_port"
        printf 'export OJ_JUDGE_TOKEN=%q\n' "$token"
        printf 'export OJ_JWT_SECRET=%q\n' "$jwt_secret"
        printf 'export OJ_DB_HOST=%q\n' "$OJ_DB_HOST"
        printf 'export OJ_DB_PORT=%q\n' "$OJ_DB_PORT"
        printf 'export OJ_DB_USER=%q\n' "$OJ_DB_USER"
        printf 'export OJ_DB_PASS=%q\n' "$OJ_DB_PASS"
        printf 'export OJ_DB_NAME=%q\n' "$OJ_DB_NAME"
    } > "$workdir/env.sh"
    chmod 600 "$workdir/env.sh"

    STARTED_OK=1
    printf 'source %q\n' "$workdir/env.sh"
}

stop_cmd() {
    local workdir="" keep=0
    while [ $# -gt 0 ]; do
        case "$1" in
            --workdir) [ $# -ge 2 ] || die "选项 --workdir 缺少参数"; workdir="$2"; shift 2 ;;
            --keep) keep=1; shift ;;
            -h|--help) usage; return 0 ;;
            *) die "未知参数: $1（使用 --help 查看用法）" ;;
        esac
    done
    [ -n "$workdir" ] || workdir="${OJ_TEST_WORKDIR:-}"
    [ -n "$workdir" ] || die "未指定工作目录（--workdir 或先 source 临时环境 env.sh）"
    [ -d "$workdir" ] || die "工作目录不存在: $workdir"
    workdir="$(cd "$workdir" && pwd)" || die "无法进入工作目录"
    [ -f "$workdir/.oj_test_env" ] || die "不是 test_env 创建的目录: $workdir"
    stop_env "$workdir" "$keep"
}

status_cmd() {
    local workdir=""
    while [ $# -gt 0 ]; do
        case "$1" in
            --workdir) [ $# -ge 2 ] || die "选项 --workdir 缺少参数"; workdir="$2"; shift 2 ;;
            -h|--help) usage; return 0 ;;
            *) die "未知参数: $1（使用 --help 查看用法）" ;;
        esac
    done
    [ -n "$workdir" ] || workdir="${OJ_TEST_WORKDIR:-}"
    [ -n "$workdir" ] || die "未指定工作目录（--workdir 或先 source 临时环境 env.sh）"
    workdir="$(cd "$workdir" 2>/dev/null && pwd)" || die "工作目录不存在: $workdir"
    [ -f "$workdir/.oj_test_env" ] || die "不是 test_env 创建的目录: $workdir"
    # shellcheck disable=SC1090
    . "$workdir/env.sh"
    local rc=0 p
    echo "workdir: $workdir"
    echo "mode: $OJ_TEST_MODE"
    echo "oj_server: http://127.0.0.1:$OJ_TEST_OJ_PORT (pid $(cat "$workdir/run/oj.pid" 2>/dev/null))"
    if curl -s -m 3 -o /dev/null "$OJ_BASE/all_questions"; then
        echo "  [UP] $OJ_BASE/all_questions"
    else
        echo "  [DOWN] $OJ_BASE/all_questions"
        rc=1
    fi
    for p in $OJ_TEST_COMPILE_PORTS; do
        if curl -s -m 3 -o /dev/null "http://127.0.0.1:$p/hello"; then
            echo "  [UP] compile_server 127.0.0.1:$p"
        else
            echo "  [DOWN] compile_server 127.0.0.1:$p"
            rc=1
        fi
        if [ "$(curl -s -m 3 -o /dev/null -w '%{http_code}' -H "X-Judge-Token: ${OJ_JUDGE_TOKEN:-}" "http://127.0.0.1:$p/ping")" = "200" ]; then
            echo "  [UP] compile_server token 校验"
        else
            echo "  [DOWN] compile_server token 校验"
            rc=1
        fi
    done
    echo "日志: $OJ_LOG"
    return "$rc"
}

selftest_cmd() {
    local mode out failed=0 wd
    for mode in sync async; do
        echo "== test_env selftest: mode=$mode =="
        if ! out="$("$0" start --mode "$mode")"; then
            echo "  [FAIL] start 失败"
            return 1
        fi
        # shellcheck disable=SC1090
        eval "$out"
        wd="$OJ_TEST_WORKDIR"
        failed=0
        if curl -s -m 3 -o /dev/null "$OJ_BASE/all_questions"; then
            echo "  [PASS] oj_server $OJ_BASE"
        else
            echo "  [FAIL] oj_server 不可达"; failed=1
        fi
        if [ "$(readlink -f "$OJ_TEST_WORKDIR/oj/questions")" != "$(readlink -f "$OJ_DIR/questions")" ] && \
           [ -f "$OJ_TEST_WORKDIR/oj/questions/1/header.cpp" ]; then
            echo "  [PASS] 题库使用临时副本"
        else
            echo "  [FAIL] 题库副本隔离异常"; failed=1
        fi
        if [ "$(curl -s -m 2 -o /dev/null -w '%{http_code}' \
                -H "X-Judge-Token: ${OJ_JUDGE_TOKEN:-}" "$OJ_RUNNER/ping")" = "200" ] && \
           [ "$(curl -s -m 2 -o /dev/null -w '%{http_code}' "$OJ_RUNNER/ping")" = "401" ]; then
            echo "  [PASS] 判题 token 鉴权"
        else
            echo "  [FAIL] 判题 token 鉴权异常"; failed=1
        fi
        if [ "$mode" = "async" ]; then
            marker="异步判题已开启"
        else
            marker="异步判题已关闭"
        fi
        if grep -q "$marker" "$OJ_LOG"; then
            echo "  [PASS] 判题模式: $marker"
        else
            echo "  [FAIL] 判题模式未按预期启动"; failed=1
        fi
        if ! "$0" stop; then
            echo "  [FAIL] stop 失败"; failed=1
        fi
        if [ -e "$wd" ]; then
            echo "  [FAIL] 临时目录未清理: $wd"; failed=1
        fi
        for p in $OJ_TEST_OJ_PORT $OJ_TEST_COMPILE_PORTS; do
            if port_in_use "$p"; then
                echo "  [FAIL] 端口 $p 仍在监听"; failed=1
            fi
        done
        if [ "$failed" -ne 0 ]; then
            echo "  [FAIL] mode=$mode"
            return 1
        fi
        echo "  [PASS] mode=$mode 启动/探活/鉴权/清理"
    done
    echo "临时环境 selftest 全部通过"
}

cmd="${1:-}"
[ $# -gt 0 ] && shift
case "$cmd" in
    start) start_cmd "$@" ;;
    stop) stop_cmd "$@" ;;
    status) status_cmd "$@" ;;
    selftest) selftest_cmd "$@" ;;
    -h|--help|help|'') usage ;;
    *) die "未知命令: $cmd（使用 --help 查看用法）" ;;
esac
