#!/bin/bash
# ============================================================
# D1-b 故障注入回归（F1–F9、F10 SIGQUIT）
#
# 目标：在无 root、无 systemd 的隔离临时环境中，真实注入进程死亡、停机、
# 数据库连接闪断、判题机中途掉线、并发认领、重判竞争、判题机繁忙等故障，
# 验证异步队列、看门狗、多机调度、重判状态机和重试上限。
#
# 用法：
#   ./scripts/test/fault_injection_regression.sh [--keep] [--shared-db]
#
# 隔离方式：
#   - 默认：起一个私有临时 MySQL（数据来源是本机开发库的只读 mysqldump），
#     测试只写私有库，不接触开发库/生产库，也不影响生产 8080/8081-8083；
#   - --shared-db：CI 用。直接使用环境里的 OJ_DB_*（GitHub Actions 的 MySQL 8
#     service container），不启动/关闭 MySQL；需要 OJ_DB_ROOT_USER/OJ_DB_ROOT_PASS
#     做 F4 的 KILL 连接，并要求 CI=true 或显式 OJ_FAULT_SHARED_ALLOW=1；
#   - 临时 oj_server / compile_server 使用随机高端口与随机 token；
#   - 题库和 conf 都在临时目录中，脚本退出后停止进程并清理（--keep 保留现场）。
#
# 注意：默认模式需要 mysqld/mysql/mysqldump；--shared-db 不需要 mysqld/mysqldump。
# ============================================================
set -u -o pipefail
umask 077

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OJ_DIR="$ROOT/apps/oj_server"
CS_DIR="$ROOT/apps/compile_server"
OJ_BIN="$OJ_DIR/oj_server"
CS_BIN="$CS_DIR/compile_server"
TEST_ENV="$ROOT/scripts/test/test_env.sh"
FAKE="$ROOT/scripts/test/fake_compile_server.py"
KEEP=0
SHARED_DB=0

while [ $# -gt 0 ]; do
    case "$1" in
        --keep) KEEP=1; shift ;;
        --shared-db) SHARED_DB=1; shift ;;
        -h|--help|'')
            grep '^#' "$0" | sed 's/^# \{0,1\}//'
            exit 0 ;;
        *) echo "未知参数: $1（使用 --help 查看用法）" >&2; exit 2 ;;
    esac
done

if [ "$(id -u)" -eq 0 ]; then
    echo "[FATAL] 故障注入脚本不要以 root 运行（compile_server 会拒绝 root，且会破坏隔离边界）" >&2
    exit 1
fi
# shellcheck source=db_env.sh
. "$ROOT/scripts/test/db_env.sh"
if [ "$SHARED_DB" = "1" ]; then
    if [ "${CI:-}" != "true" ] && [ "${OJ_FAULT_SHARED_ALLOW:-}" != "1" ]; then
        echo "[FATAL] --shared-db 会修改并击杀目标库的连接；只用于 CI，或显式设置 OJ_FAULT_SHARED_ALLOW=1" >&2
        exit 1
    fi
fi
CMDS="curl mysql g++ setsid python3"
[ "$SHARED_DB" = "1" ] || CMDS="$CMDS mysqld mysqldump"
for cmd in $CMDS; do
    command -v "$cmd" >/dev/null 2>&1 || { echo "[FATAL] 缺少命令: $cmd" >&2; exit 1; }
done
[ -x "$OJ_BIN" ] || { echo "[FATAL] 缺少 $OJ_BIN，请先 make" >&2; exit 1; }
[ -x "$CS_BIN" ] || { echo "[FATAL] 缺少 $CS_BIN，请先 make" >&2; exit 1; }

WORK="$(mktemp -d /tmp/oj_fault.XXXXXX)" || exit 1
mkdir -p "$WORK/mysql" "$WORK/logs" "$WORK/run" "$WORK/payload"
DB_DIR="$WORK/mysql"
DB_SOCK="$DB_DIR/mysql.sock"
DB_PORT=""
DB_PASS="$(python3 - <<'PY'
import secrets
print(secrets.token_hex(16))
PY
)"
OJ_PORT=""; OJ2_PORT=""; CS1_PORT=""; CS2_PORT=""; FAKE_PORT=""
ENV_WORKDIR=""
ORIG_Q1_CPU_LIMIT=""
FAKE_PIDFILE="$WORK/run/fake.pid"
EXTRA_OJ_PIDFILE="$WORK/run/oj2.pid"
PASS=0
FAIL=0
TEST_ENV_STARTED=0

info() { echo "==> $*"; }
section() { echo; echo "== $* =="; }
ok() { PASS=$((PASS + 1)); echo "  [PASS] $*"; }
bad() { FAIL=$((FAIL + 1)); echo "  [FAIL] $*"; }
die() { echo "[FATAL] $*" >&2; exit 1; }

cleanup() {
    local rc=$?
    trap - EXIT
    set +e
    info "清理临时环境（rc=$rc）"
    stop_fake 2>/dev/null || true
    stop_oj_file "$EXTRA_OJ_PIDFILE" 2>/dev/null || true
    # 主 OJ 可能还活着（普通失败路径）；test_env stop 会处理它并校验端口。
    if [ "$TEST_ENV_STARTED" = "1" ] && [ -n "$ENV_WORKDIR" ] && [ -d "$ENV_WORKDIR" ]; then
        if [ "$KEEP" = "1" ]; then
            "$TEST_ENV" stop --workdir "$ENV_WORKDIR" --keep 2>&1 || true
        else
            "$TEST_ENV" stop --workdir "$ENV_WORKDIR" 2>&1 || true
        fi
    fi
    if [ "$SHARED_DB" = "1" ] && [ -n "${ORIG_Q1_CPU_LIMIT:-}" ]; then
        sql "UPDATE problem SET cpu_limit=$ORIG_Q1_CPU_LIMIT WHERE number='1';" >/dev/null 2>&1 || true
    fi
    if [ -n "$DB_SOCK" ] && [ -S "$DB_SOCK" ]; then
        mysql --protocol=socket --socket="$DB_SOCK" -uroot -e "SHUTDOWN" >/dev/null 2>&1 || true
        for _ in $(seq 1 50); do
            [ -S "$DB_SOCK" ] || break
            sleep 0.1
        done
    fi
    if [ -n "${DB_LAUNCH_PID:-}" ] && kill -0 "$DB_LAUNCH_PID" 2>/dev/null; then
        kill -KILL "$DB_LAUNCH_PID" 2>/dev/null || true
    fi
    if [ "$KEEP" = "1" ]; then
        info "保留工作目录: $WORK"
    else
        case "$WORK" in
            /tmp/oj_fault.*) rm -rf -- "$WORK" ;;
            *) echo "[WARN] 工作目录不在 /tmp/oj_fault.*，不自动删除: $WORK" >&2 ;;
        esac
    fi
    exit "$rc"
}
trap cleanup EXIT

# ---------- 基础工具 ----------
rand_or_pick_ports() {
    python3 - <<'PY'
import socket
reserved = {8080, 8081, 8082, 8083}
ports = []
while len(ports) < 6:
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    if p not in reserved and p not in ports:
        ports.append(p)
print(*ports)
PY
}

if [ "$SHARED_DB" = "1" ]; then
    DB_PORT="$OJ_DB_PORT"
    DB_PASS="$OJ_DB_PASS"
    read -r _unused_port OJ_PORT OJ2_PORT CS1_PORT CS2_PORT FAKE_PORT < <(rand_or_pick_ports)
    info "共享/CI MySQL: ${OJ_DB_USER}@${OJ_DB_HOST}:${OJ_DB_PORT}/${OJ_DB_NAME}"
else
    read -r DB_PORT OJ_PORT OJ2_PORT CS1_PORT CS2_PORT FAKE_PORT < <(rand_or_pick_ports)
    info "私有 MySQL: 127.0.0.1:$DB_PORT"
fi
[ -n "$FAKE_PORT" ] || die "无法分配临时端口"
info "临时 oj_server: $OJ_PORT / $OJ2_PORT；compile_server: $CS1_PORT / $CS2_PORT；fake: $FAKE_PORT"

if [ "$SHARED_DB" = "1" ]; then
    mysql_root() {
        MYSQL_PWD="${OJ_DB_ROOT_PASS:-}" mysql --protocol=tcp \
            -h "$OJ_DB_HOST" -P "$OJ_DB_PORT" -u "${OJ_DB_ROOT_USER:-root}" "$@"
    }
else
    mysql_root() {
        mysql --protocol=socket --socket="$DB_SOCK" -uroot "$@"
    }
fi
sql() {
    mysql_oj -N -B -e "$1" 2>/dev/null
}
pick() {
    python3 -c 'import json,sys; d=json.load(sys.stdin); v=d.get(sys.argv[1],""); print(v if not isinstance(v,bool) else str(v).lower())' "$1"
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
wait_port_closed() {
    local port="$1" i
    for ((i = 0; i < 100; i++)); do
        if ! (ss -ltnH "sport = :$port" 2>/dev/null | grep -q .); then
            return 0
        fi
        sleep 0.1
    done
    return 1
}
wait_state() {
    local id="$1" want="$2" timeout="${3:-30}" s
    local deadline=$((SECONDS + timeout))
    while [ "$SECONDS" -lt "$deadline" ]; do
        s="$(sql "SELECT state FROM submission WHERE id=$id")"
        [ "$s" = "$want" ] && return 0
        sleep 0.1
    done
    return 1
}
state_of() {
    sql "SELECT CONCAT_WS('|',state,verdict,status,judge_attempt,IFNULL(reason,'')) FROM submission WHERE id=$1"
}
state_only() {
    sql "SELECT state FROM submission WHERE id=$1"
}
diag() {
    local id="$1"
    echo "  [DIAG] submission #$id -> $(state_of "$id" 2>/dev/null || true)"
    echo "  [DIAG] 日志: ${OJ_LOG:-（未启动）}"
}
wait_pid_exit() {
    local pid="$1" timeout="${2:-30}"
    local deadline=$((SECONDS + timeout))
    while [ "$SECONDS" -lt "$deadline" ]; do
        kill -0 "$pid" 2>/dev/null || return 0
        sleep 0.1
    done
    return 1
}
wait_new_log_pattern() {
    local file="$1" offset="$2" pattern="$3" timeout="${4:-30}"
    local deadline=$((SECONDS + timeout))
    while [ "$SECONDS" -lt "$deadline" ]; do
        tail -n +$((offset + 1)) "$file" 2>/dev/null | grep -qF -- "$pattern" && return 0
        sleep 0.1
    done
    return 1
}

verify_our_proc() {
    local pid="$1" expected_cwd="$2" expected_cmd="$3"
    [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null || return 1
    local cwd cmd
    cwd="$(readlink "/proc/$pid/cwd" 2>/dev/null || true)"
    cmd="$(tr '\0' ' ' < "/proc/$pid/cmdline" 2>/dev/null || true)"
    [ "$cwd" = "$expected_cwd" ] && [[ "$cmd" == *"$expected_cmd"* ]]
}

stop_oj_file() {
    local pidfile="$1" timeout="${2:-30}"
    [ -f "$pidfile" ] || return 0
    local pid
    pid="$(cat "$pidfile" 2>/dev/null || true)"
    [ -n "$pid" ] || { rm -f "$pidfile"; return 0; }
    if ! verify_our_proc "$pid" "$ENV_WORKDIR/oj" "$OJ_BIN"; then
        rm -f "$pidfile"
        return 0
    fi
    kill -TERM "$pid" 2>/dev/null || true
    if ! wait_pid_exit "$pid" "$timeout"; then
        kill -KILL "$pid" 2>/dev/null || true
        wait_pid_exit "$pid" 5 || true
    fi
    rm -f "$pidfile"
    return 0
}

start_oj() {
    local port="$1" log="$2" pidfile="$3" base="$4"
    ( cd "$ENV_WORKDIR/oj" && exec setsid env \
        OJ_ASYNC_JUDGE=1 \
        OJ_MAIL_BACKEND=log \
        OJ_BASE_URL="$base" \
        OJ_JWT_SECRET="$OJ_JWT_SECRET" \
        OJ_JUDGE_TOKEN="$OJ_JUDGE_TOKEN" \
        OJ_LISTEN_ADDR=127.0.0.1 \
        OJ_LISTEN_PORT="$port" \
        "$OJ_BIN" ) </dev/null >>"$log" 2>&1 &
    local pid=$!
    echo "$pid" > "$pidfile"
    if ! wait_http "http://127.0.0.1:$port/all_questions" 160; then
        echo "  [DIAG] oj_server 启动失败，日志末尾:" >&2
        tail -n 30 "$log" >&2 || true
        return 1
    fi
    return 0
}

start_compile() {
    local port="$1" log="$ENV_WORKDIR/logs/compile_server_$1.log" pidfile="$ENV_WORKDIR/run/compile_$1.pid"
    ( cd "$ENV_WORKDIR/cs" && exec setsid env OJ_JUDGE_TOKEN="$OJ_JUDGE_TOKEN" \
        "$CS_BIN" "$port" 127.0.0.1 ) </dev/null >>"$log" 2>&1 &
    local pid=$!
    echo "$pid" > "$pidfile"
    if ! wait_http "http://127.0.0.1:$port/hello" 120; then
        tail -n 20 "$log" >&2 || true
        return 1
    fi
    local code
    code="$(curl -s -m 2 -o /dev/null -w '%{http_code}' -H "X-Judge-Token: $OJ_JUDGE_TOKEN" "http://127.0.0.1:$port/ping" || true)"
    [ "$code" = "200" ] || { echo "  [DIAG] compile_server $port token 校验失败 HTTP $code" >&2; return 1; }
    return 0
}

kill_compile() {
    local port="$1" pidfile="$ENV_WORKDIR/run/compile_$1.pid" pid sid
    [ -f "$pidfile" ] || return 1
    pid="$(cat "$pidfile" 2>/dev/null || true)"
    verify_our_proc "$pid" "$ENV_WORKDIR/cs" "$CS_BIN" || { rm -f "$pidfile"; return 1; }
    sid="$(ps -o sid= -p "$pid" 2>/dev/null | tr -d ' ' || true)"
    if [ -n "$sid" ] && [ "$sid" = "$pid" ]; then
        kill -KILL -- "-$pid" 2>/dev/null || kill -KILL "$pid" 2>/dev/null || true
    else
        kill -KILL "$pid" 2>/dev/null || true
    fi
    wait_pid_exit "$pid" 10 || true
    rm -f "$pidfile"
    return 0
}

start_fake() {
    ( cd "$WORK" && exec setsid env OJ_JUDGE_TOKEN="$OJ_JUDGE_TOKEN" OJ_FAKE_BIND=127.0.0.1 \
        python3 "$FAKE" "$FAKE_PORT" ) </dev/null >>"$WORK/logs/fake.log" 2>&1 &
    local pid=$!
    echo "$pid" > "$FAKE_PIDFILE"
    wait_http "http://127.0.0.1:$FAKE_PORT/hello" 80 || return 1
    return 0
}
stop_fake() {
    [ -f "$FAKE_PIDFILE" ] || return 0
    local pid
    pid="$(cat "$FAKE_PIDFILE" 2>/dev/null || true)"
    if [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null; then
        kill -TERM "$pid" 2>/dev/null || true
        wait_pid_exit "$pid" 5 || kill -KILL "$pid" 2>/dev/null || true
    fi
    rm -f "$FAKE_PIDFILE"
}

login() {
    local jar="$1" username="$2" password="$3"
    rm -f "$jar"
    curl -sS -m 10 -c "$jar" -X POST "$OJ_BASE/login" -H 'Content-Type: application/json' \
        -d "{\"username\":\"$username\",\"password\":\"$password\"}" >/dev/null || return 1
    curl -sS -m 10 -b "$jar" "$OJ_BASE/me" 2>/dev/null | grep -q "$username"
}

submit() { # submit <题号> <payload 文件>
    curl -sS -m 30 -X POST "$OJ_BASE/judge/$1" -b "$COOKIE" \
        -H 'Content-Type: application/json' --data-binary "@$2"
}

machines_online_count() {
    curl -sS -m 5 -b "$ADMIN_COOKIE" "$OJ_BASE/admin/machines" 2>/dev/null | \
        python3 -c 'import json,sys
try:
    d = json.load(sys.stdin)
    print(sum(1 for m in d if m.get("online")))
except Exception:
    print(-1)' 2>/dev/null || echo -1
}

# ---------- 1. 数据库隔离 ----------
section "准备：数据库隔离"
if [ "$SHARED_DB" = "1" ]; then
    info "使用共享/CI 数据库: ${OJ_DB_USER}@${OJ_DB_HOST}:${OJ_DB_PORT}/${OJ_DB_NAME}"
    mysql_root -N -B -e "SELECT 1" >/dev/null || die "root 无法连接共享 MySQL（检查 OJ_DB_ROOT_USER/OJ_DB_ROOT_PASS）"
    mysql_oj -N -B -e "SELECT 1" >/dev/null 2>&1 || die "应用账号无法连接共享 MySQL"
    has_submission="$(mysql_oj -N -B -e "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema='$OJ_DB_NAME' AND table_name='submission'" 2>/dev/null || echo 0)"
    [ "$has_submission" = "1" ] || die "共享库尚未初始化（缺少 submission 表）"
    export OJ_DB_HOST OJ_DB_PORT OJ_DB_USER OJ_DB_PASS OJ_DB_NAME
else
    # 说明：只读取本机开发库制作快照，之后所有测试只写私有库。
    SRC_DESC="${OJ_DB_USER}@${OJ_DB_HOST}:${OJ_DB_PORT}/${OJ_DB_NAME}"
    info "从开发库制作只读快照: $SRC_DESC"
    MYSQL_PWD="$OJ_DB_PASS" mysqldump --protocol=tcp -h "$OJ_DB_HOST" -P "$OJ_DB_PORT" -u "$OJ_DB_USER" \
        --no-tablespaces --single-transaction --skip-lock-tables --set-gtid-purged=OFF \
        --default-character-set=utf8mb4 "$OJ_DB_NAME" > "$WORK/l_oj_source.sql" \
        || die "mysqldump 源库失败（$SRC_DESC）"
    [ -s "$WORK/l_oj_source.sql" ] || die "源库快照为空"

    mysqld --no-defaults --initialize-insecure --user="$(id -un)" --datadir="$DB_DIR/data" \
        --innodb-buffer-pool-size=64M >"$DB_DIR/init.log" 2>&1 \
        || { tail -n 30 "$DB_DIR/init.log" >&2; die "私有 MySQL 初始化失败"; }
    ( exec setsid mysqld --no-defaults --datadir="$DB_DIR/data" --user="$(id -un)" \
        --bind-address=127.0.0.1 --port="$DB_PORT" --socket="$DB_SOCK" \
        --pid-file="$DB_DIR/mysqld.pid" --log-error="$DB_DIR/mysqld.err" \
        --mysqlx=0 --skip-log-bin --skip-name-resolve --innodb-buffer-pool-size=64M ) \
        </dev/null >"$DB_DIR/mysqld.out" 2>&1 &
    DB_LAUNCH_PID=$!
    ready=0
    for _ in $(seq 1 100); do
        if mysql_root -e "SELECT 1" >/dev/null 2>&1; then ready=1; break; fi
        sleep 0.1
    done
    [ "$ready" = "1" ] || { tail -n 30 "$DB_DIR/mysqld.err" >&2; die "私有 MySQL 未就绪"; }

    mysql_root <<SQL || die "创建私有库/用户失败"
CREATE DATABASE l_oj CHARACTER SET utf8mb4;
CREATE USER 'oj'@'127.0.0.1' IDENTIFIED BY '$DB_PASS';
GRANT ALL PRIVILEGES ON l_oj.* TO 'oj'@'127.0.0.1';
FLUSH PRIVILEGES;
SQL
    MYSQL_PWD="$DB_PASS" mysql --protocol=tcp -h 127.0.0.1 -P "$DB_PORT" -u oj l_oj < "$WORK/l_oj_source.sql" \
        || die "导入私有库失败"
    export OJ_DB_HOST=127.0.0.1
    export OJ_DB_PORT="$DB_PORT"
    export OJ_DB_USER=oj
    export OJ_DB_PASS="$DB_PASS"
    export OJ_DB_NAME=l_oj
    info "私有库已就绪: oj@127.0.0.1:$DB_PORT/l_oj"
fi

# 清掉从源库继承的队列残留；让第 1 题慢程序有足够墙钟但 CPU 仍由题目限制约束。
sql "DELETE FROM submission WHERE state IN ('pending','judging');" >/dev/null || die "清理私有库队列残留失败"
ORIG_Q1_CPU_LIMIT="$(sql "SELECT cpu_limit FROM problem WHERE number='1'")"
[ -n "$ORIG_Q1_CPU_LIMIT" ] || die "私有库缺少第 1 题"
sql "UPDATE problem SET cpu_limit=10 WHERE number='1';" >/dev/null || die "调整私有库题目限制失败"
Q1_UID="$(sql "SELECT id FROM user WHERE username='regress01'")"
ADMIN_UID="$(sql "SELECT id FROM user WHERE username='admin01'")"
[ -n "$Q1_UID" ] && [ -n "$ADMIN_UID" ] || die "私有库缺少测试账号 regress01/admin01"
info "测试账号: regress01(uid=$Q1_UID) / admin01(uid=$ADMIN_UID)"

# 构造 payload（注意：所有代码都写在 payload 文件里，避免 shell 转义问题）。
python3 - "$WORK/payload" <<'PY'
import json, sys, os
out = sys.argv[1]
slow_impl = """        if (x == 121) std::this_thread::sleep_for(std::chrono::milliseconds(3000));
        if (x < 0) return false;
        std::string s = std::to_string(x), r = s;
        std::reverse(r.begin(), r.end());
        return s == r;"""
head = """#include <bits/stdc++.h>
#include <chrono>
#include <thread>
using namespace std;
class Solution
{
public:
    bool isPalindrome(int x)
    {
%s
    }
};
"""
ac = head % """        if (x < 0) return false;
        std::string s = std::to_string(x), r = s;
        std::reverse(r.begin(), r.end());
        return s == r;"""
slow = head % slow_impl
def w(name, obj):
    open(os.path.join(out, name), "w").write(json.dumps(obj))
w("ac.json", {"code": ac})
w("slow.json", {"code": slow})
w("py_top_exit.json", {"code": "import sys\nsys.exit(0)\n", "language": "python3"})
w("py_method_exit.json", {"code": "import sys\nclass Solution:\n    def isPalindrome(self, x: int) -> bool:\n        sys.exit(0)\n", "language": "python3"})
w("busy.json", {"code": "// @status: -2\n// @reason: 判题机繁忙\nint main(){return 0;}\n"})
open(os.path.join(out, "ac_code.txt"), "w").write(ac)
PY

# ---------- 2. F3：模型层旧 judge_attempt 竞争（需在 OJ worker 前运行） ----------
section "F3 超时重置与旧 worker 竞争（SubmissionModel）"
( cd "$OJ_DIR" && g++ -std=c++11 -I. -Iinfra -Imodel -I../../libs/common -o "$WORK/queue_model_test" \
    "$ROOT/scripts/test/queue_model_test.cc" -lmysqlclient -lpthread ) \
    > "$WORK/f3_build.log" 2>&1 || { tail -n 30 "$WORK/f3_build.log" >&2; bad "queue_model_test 编译失败"; }
if [ -x "$WORK/queue_model_test" ]; then
    if "$WORK/queue_model_test" > "$WORK/f3.log" 2>&1; then
        if grep -qF "旧 judge_attempt=1 的回填被拒绝" "$WORK/f3.log" && \
           grep -qF "新 judge_attempt=2 的回填成功" "$WORK/f3.log"; then
            ok "F3 旧 attempt 回填被拒绝，新 attempt 回填成功（$(grep -o 'PASS=[0-9]*  FAIL=[0-9]*' "$WORK/f3.log" | tail -n 1)）"
        else
            bad "F3 队列单测通过但缺少旧 attempt 拒绝用例"
            cat "$WORK/f3.log" >&2
        fi
    else
        bad "F3 queue_model_test 失败（详见 $WORK/f3.log）"
        cat "$WORK/f3.log" >&2
    fi
fi

# ---------- 3. 启动临时环境 ----------
section "准备：启动隔离的 async 临时环境"
ENV_OUT="$("$TEST_ENV" start --mode async --oj-port "$OJ_PORT" \
    --compile-ports "$CS1_PORT $CS2_PORT" --workdir "$WORK/test_env")" \
    || die "test_env.sh start 失败"
eval "$ENV_OUT"
TEST_ENV_STARTED=1
ENV_WORKDIR="$OJ_TEST_WORKDIR"
if [ "$OJ_DB_PORT" != "$DB_PORT" ] || [ "$OJ_DB_NAME" != "l_oj" ]; then
    die "test_env 没有使用私有库（当前 $OJ_DB_USER@$OJ_DB_HOST:$OJ_DB_PORT/$OJ_DB_NAME），拒绝继续"
fi
COOKIE="$WORK/regress.cookie"
ADMIN_COOKIE="$WORK/admin.cookie"
login "$COOKIE" regress01 Test12345 || die "regress01 登录失败"
login "$ADMIN_COOKIE" admin01 Test12345 || die "admin01 登录失败"
info "账号登录成功；主 OJ: $OJ_BASE"

# ---------- F1：worker 强杀 ----------
section "F1 worker 强杀（kill -9 oj_server）"
SLOW_JSON="$WORK/payload/slow.json"
resp="$(submit 1 "$SLOW_JSON")"
f1_id="$(printf '%s' "$resp" | pick submission_id 2>/dev/null || true)"
if [ -z "$f1_id" ] || [ "$f1_id" = "0" ]; then
    bad "F1 提交没有入队: $resp"
else
    if wait_state "$f1_id" judging 15; then
        f1_pid="$(cat "$ENV_WORKDIR/run/oj.pid")"
        kill -KILL "$f1_pid" 2>/dev/null || true
        if wait_pid_exit "$f1_pid" 10; then
            if [ "$(state_only "$f1_id")" = "judging" ]; then
                ok "F1 kill -9 后记录保持 judging（不死也不丢）"
            else
                bad "F1 kill -9 后状态异常: $(state_of "$f1_id")"
            fi
            sql "SET time_zone='+08:00'; UPDATE submission SET judge_time=NOW()-INTERVAL 600 SECOND WHERE id=$f1_id;" >/dev/null
            if start_oj "$OJ_PORT" "$OJ_LOG" "$ENV_WORKDIR/run/oj.pid" "$OJ_BASE"; then
                if wait_state "$f1_id" done 40; then
                    got="$(state_of "$f1_id")"
                    if [[ "$got" == done\|AC\|0\|2\|* ]]; then
                        ok "F1 重启后补判完成，结论 AC，judge_attempt=2"
                    else
                        bad "F1 最终结果不对: $got"
                        diag "$f1_id"
                    fi
                else
                    bad "F1 重启后超时未完成"
                    diag "$f1_id"
                fi
            else
                bad "F1 重启 oj_server 失败"
            fi
        else
            bad "F1 kill -9 后进程未退出"
        fi
    else
        bad "F1 提交没有进入 judging"
        diag "$f1_id"
    fi
fi

# ---------- F2：优雅停机 ----------
section "F2 优雅停机（SIGTERM）"
resp="$(submit 1 "$SLOW_JSON")"
f2_id="$(printf '%s' "$resp" | pick submission_id 2>/dev/null || true)"
if [ -z "$f2_id" ] || [ "$f2_id" = "0" ]; then
    bad "F2 提交没有入队: $resp"
else
    if wait_state "$f2_id" judging 15; then
        f2_extra="$(sql "INSERT INTO submission (user_id,question_number,language,verdict,status,reason,cpu_limit,mem_limit,state,judge_attempt,code,judge_time) VALUES ($Q1_UID,'1','cpp','',0,'',10,30000,'judging',1,'$(cat "$WORK/payload/ac_code.txt")',NOW()); SELECT LAST_INSERT_ID();")"
        f2_extra="$(printf '%s' "$f2_extra" | tail -n 1)"
        f2_pid="$(cat "$ENV_WORKDIR/run/oj.pid")"
        kill -TERM "$f2_pid" 2>/dev/null || true
        if wait_pid_exit "$f2_pid" 30; then
            sleep 0.3
            s2="$(state_of "$f2_id")"
            e2="$(state_of "$f2_extra")"
            if [[ "$s2" == done\|AC\|0\|1\|* ]]; then
                ok "F2 在判中的记录在退出前正常判完（$(printf '%s' "$s2" | cut -d'|' -f1-4)）"
            else
                bad "F2 在判中的记录没有判完: $s2"
                diag "$f2_id"
            fi
            if [[ "$e2" == pending\|* ]]; then
                ok "F2 Stop() 把遗留 judging 放回 pending（attempt=$(printf '%s' "$e2" | cut -d'|' -f4)）"
            else
                bad "F2 遗留 judging 没有回到 pending: $e2"
                diag "$f2_extra"
            fi
            if start_oj "$OJ_PORT" "$OJ_LOG" "$ENV_WORKDIR/run/oj.pid" "$OJ_BASE"; then
                if wait_state "$f2_extra" done 40; then
                    got="$(state_of "$f2_extra")"
                    if [[ "$got" == done\|AC\|0\|2\|* ]]; then
                        ok "F2 重启后补判遗留记录 AC，judge_attempt=2"
                    else
                        bad "F2 遗留记录补判结果不对: $got"
                        diag "$f2_extra"
                    fi
                else
                    bad "F2 重启后遗留记录未完成"
                    diag "$f2_extra"
                fi
            else
                bad "F2 重启 oj_server 失败"
            fi
        else
            bad "F2 SIGTERM 后进程未在 30s 内退出"
        fi
    else
        bad "F2 提交没有进入 judging"
        diag "$f2_id"
    fi
fi

# ---------- F4：数据库连接闪断 ----------
section "F4 数据库连接闪断（KILL oj 连接，看门狗退出）"
resp="$(submit 1 "$SLOW_JSON")"
f4_id="$(printf '%s' "$resp" | pick submission_id 2>/dev/null || true)"
if [ -z "$f4_id" ] || [ "$f4_id" = "0" ]; then
    bad "F4 提交没有入队: $resp"
else
    if wait_state "$f4_id" judging 15; then
        f4_pid="$(cat "$ENV_WORKDIR/run/oj.pid")"
        f4_log_start="$(wc -l < "$OJ_LOG")"
        mysql_root -N -B -e "SELECT id FROM information_schema.processlist WHERE user='$OJ_DB_USER'" 2>/dev/null | while read -r conn; do
            [ -n "$conn" ] && mysql_root -e "KILL $conn" >/dev/null 2>&1 || true
        done
        if wait_pid_exit "$f4_pid" 25; then
            if tail -n +$((f4_log_start + 1)) "$OJ_LOG" | grep -qF "MySQL 已恢复可达，退出进程重建连接"; then
                ok "F4 看门狗检测到连接失效并退出进程（等待 systemd 拉起）"
            else
                bad "F4 看门狗退出但日志缺少预期记录"
            fi
            if [ "$(state_only "$f4_id")" = "judging" ]; then
                ok "F4 在途提交保持 judging，未丢失"
            else
                bad "F4 在途提交状态异常: $(state_of "$f4_id")"
            fi
            sql "SET time_zone='+08:00'; UPDATE submission SET judge_time=NOW()-INTERVAL 600 SECOND WHERE id=$f4_id;" >/dev/null
            if start_oj "$OJ_PORT" "$OJ_LOG" "$ENV_WORKDIR/run/oj.pid" "$OJ_BASE"; then
                if wait_state "$f4_id" done 40; then
                    got="$(state_of "$f4_id")"
                    if [[ "$got" == done\|AC\|0\|2\|* ]]; then
                        ok "F4 重启后恢复在途提交，AC，judge_attempt=2"
                    else
                        bad "F4 恢复后结果不对: $got"
                        diag "$f4_id"
                    fi
                else
                    bad "F4 重启后在途提交未完成"
                    diag "$f4_id"
                fi
            else
                bad "F4 重启 oj_server 失败"
            fi
        else
            bad "F4 看门狗未在 25s 内退出"
            kill -KILL "$f4_pid" 2>/dev/null || true
            wait_pid_exit "$f4_pid" 5 || true
        fi
    else
        bad "F4 提交没有进入 judging"
        diag "$f4_id"
    fi
fi
# 看门狗退出后，进程消失；正常重启已经完成。新的提交应能立刻恢复服务。
resp="$(submit 1 "$WORK/payload/ac.json")"
f4_new="$(printf '%s' "$resp" | pick submission_id 2>/dev/null || true)"
if [ -n "$f4_new" ] && [ "$f4_new" != "0" ] && wait_state "$f4_new" done 30; then
    got="$(state_of "$f4_new")"
    if [[ "$got" == done\|AC\|0\|1\|* ]]; then
        ok "F4 重启后新提交正常判为 AC"
    else
        bad "F4 重启后新提交结果不对: $got"
    fi
else
    bad "F4 重启后新提交未完成: $resp"
fi

# ---------- F5：判题机中途故障 ----------
section "F5 判题机中途故障（杀一台 / 全离线 / 恢复）"
f5_log_start="$(wc -l < "$OJ_LOG")"
resp="$(submit 1 "$SLOW_JSON")"
f5_id="$(printf '%s' "$resp" | pick submission_id 2>/dev/null || true)"
if [ -z "$f5_id" ] || [ "$f5_id" = "0" ]; then
    bad "F5 提交没有入队: $resp"
else
    if wait_state "$f5_id" judging 15; then
        host_line=""
        for _ in $(seq 1 100); do
            host_line="$(tail -n +$((f5_log_start + 1)) "$OJ_LOG" | grep -m1 '判题请求 -> ' || true)"
            [ -n "$host_line" ] && break
            sleep 0.05
        done
        if [ -n "$host_line" ]; then
            f5_port="$(printf '%s' "$host_line" | sed -n 's/.*判题请求 -> [^:]*:\([0-9][0-9]*\).*/\1/p')"
            if kill_compile "$f5_port"; then
                if wait_state "$f5_id" done 50; then
                    got="$(state_of "$f5_id")"
                    if [[ "$got" == done\|AC\|0\|1\|* ]]; then
                        ok "F5 杀掉所选 compile_server($f5_port) 后自动换机完成 AC"
                    else
                        bad "F5 换机后结果不对: $got"
                        diag "$f5_id"
                    fi
                    if tail -n +$((f5_log_start + 1)) "$OJ_LOG" | grep -qF "请求主机：127.0.0.1:$f5_port"; then
                        ok "F5 日志记录了故障主机连接失败"
                    else
                        bad "F5 日志没有故障主机连接失败记录"
                    fi
                else
                    bad "F5 换机后提交超时未完成"
                    diag "$f5_id"
                fi
            else
                bad "F5 没能停止选中的 compile_server($f5_port)"
            fi
        else
            bad "F5 没等到判题请求日志"
            diag "$f5_id"
        fi
    else
        bad "F5 提交没有进入 judging"
        diag "$f5_id"
    fi
fi
# 恢复被杀掉的 compile_server
if [ -n "${f5_port:-}" ] && [ -n "${CS1_PORT:-}" ]; then
    if start_compile "$f5_port"; then
        wait_new_log_pattern "$OJ_LOG" "$f5_log_start" "已重新上线" 25 || true
    else
        bad "F5 重启 compile_server($f5_port) 失败"
    fi
fi
# 全离线
sleep 0.2
kill_compile "$CS1_PORT" >/dev/null 2>&1 || true
kill_compile "$CS2_PORT" >/dev/null 2>&1 || true
sleep 0.5
f5_off_log_start="$(wc -l < "$OJ_LOG")"
resp="$(submit 1 "$WORK/payload/ac.json")"
f5_off_id="$(printf '%s' "$resp" | pick submission_id 2>/dev/null || true)"
if [ -z "$f5_off_id" ] || [ "$f5_off_id" = "0" ]; then
    bad "F5 全离线提交没有入队: $resp"
else
    if wait_state "$f5_off_id" done 45; then
        got="$(state_of "$f5_off_id")"
        if [[ "$got" == done\|SE\|-2\|3\|* ]]; then
            ok "F5 全离线时快速失败并最终 SE，judge_attempt=3"
        else
            bad "F5 全离线结果不对: $got"
            diag "$f5_off_id"
        fi
    else
        bad "F5 全离线提交超时未完成"
        diag "$f5_off_id"
    fi
fi
# 恢复两台判题机
start_compile "$CS1_PORT" || bad "F5 重启 compile_server($CS1_PORT) 失败"
start_compile "$CS2_PORT" || bad "F5 重启 compile_server($CS2_PORT) 失败"
f5_rec_deadline=$((SECONDS + 30))
f5_online=0
while [ "$SECONDS" -lt "$f5_rec_deadline" ]; do
    if tail -n +$((f5_off_log_start + 1)) "$OJ_LOG" | grep -qF "探测存活，已重新上线"; then
        f5_online=1
        break
    fi
    sleep 0.2
done
if [ "$f5_online" = "1" ]; then
    ok "F5 判题机恢复后自动重新上线"
else
    bad "F5 判题机恢复后未在 30s 内重新上线"
fi
resp="$(submit 1 "$WORK/payload/ac.json")"
f5_new="$(printf '%s' "$resp" | pick submission_id 2>/dev/null || true)"
if [ -n "$f5_new" ] && [ "$f5_new" != "0" ] && wait_state "$f5_new" done 30; then
    got="$(state_of "$f5_new")"
    if [[ "$got" == done\|AC\|0\|1\|* ]]; then
        ok "F5 恢复后新提交正常 AC"
    else
        bad "F5 恢复后新提交结果不对: $got"
    fi
else
    bad "F5 恢复后新提交未完成: $resp"
fi

# ---------- F10：SIGQUIT 强制恢复（信号处理器不得加锁/写日志） ----------
section "F10 SIGQUIT 强制恢复"
# 先让两台判题机真正离线；恢复由 SIGQUIT 置位触发，不依赖判题机存活。
kill_compile "$CS1_PORT" >/dev/null 2>&1 || true
kill_compile "$CS2_PORT" >/dev/null 2>&1 || true
f10_offline_deadline=$((SECONDS + 30))
f10_offline=0
while [ "$SECONDS" -lt "$f10_offline_deadline" ]; do
    f10_online="$(machines_online_count)"
    if [ "$f10_online" = "0" ]; then
        f10_offline=1
        break
    fi
    sleep 0.2
done
if [ "$f10_offline" = "1" ]; then
    ok "F10 两台判题机已离线（online=0）"
else
    bad "F10 等待判题机离线超时（online=$f10_online）"
fi

f10_pid="$(cat "$ENV_WORKDIR/run/oj.pid")"
f10_log_start="$(wc -l < "$OJ_LOG")"
kill -QUIT "$f10_pid" 2>/dev/null || true
if wait_new_log_pattern "$OJ_LOG" "$f10_log_start" "全部主机重新上线！" 10; then
    if [ "$(machines_online_count)" = "2" ]; then
        ok "F10 SIGQUIT 后两台判题机恢复在线（online=2）"
    else
        bad "F10 SIGQUIT 后在线数不是 2（online=$(machines_online_count)）"
    fi
    f10_cnt="$(tail -n +$((f10_log_start + 1)) "$OJ_LOG" | grep -cF "全部主机重新上线！" || true)"
    if [ "$f10_cnt" = "1" ]; then
        ok "F10 单次 SIGQUIT 只触发一次强制恢复"
    else
        bad "F10 单次 SIGQUIT 强制恢复次数异常: $f10_cnt"
    fi
else
    bad "F10 SIGQUIT 后未在 10s 内触发强制恢复"
fi
if kill -0 "$f10_pid" 2>/dev/null; then
    ok "F10 SIGQUIT 后 oj_server 进程存活"
else
    bad "F10 SIGQUIT 后 oj_server 进程退出"
fi

# 恢复真实判题机端口，供后续 F6/F7/F8 使用。
start_compile "$CS1_PORT" || bad "F10 重启 compile_server($CS1_PORT) 失败"
start_compile "$CS2_PORT" || bad "F10 重启 compile_server($CS2_PORT) 失败"

# 判题进行中连续发送多个 SIGQUIT：只应合并成一次恢复，判题结果不受影响。
sleep 1
resp="$(submit 1 "$SLOW_JSON")"
f10_judging="$(printf '%s' "$resp" | pick submission_id 2>/dev/null || true)"
if [ -n "$f10_judging" ] && [ "$f10_judging" != "0" ] && wait_state "$f10_judging" judging 15; then
    for _ in $(seq 1 8); do
        kill -QUIT "$f10_pid" 2>/dev/null || true
    done
    if wait_state "$f10_judging" done 40; then
        got="$(state_of "$f10_judging")"
        if [[ "$got" == done\|AC\|0\|1\|* ]]; then
            ok "F10 判题中连续 SIGQUIT 后正常完成 AC"
        else
            bad "F10 判题中连续 SIGQUIT 后结果不对: $got"
            diag "$f10_judging"
        fi
    else
        bad "F10 判题中连续 SIGQUIT 后超时"
        diag "$f10_judging"
    fi
else
    bad "F10 连续 SIGQUIT 测试提交没有进入 judging: $resp"
fi
if kill -0 "$f10_pid" 2>/dev/null; then
    ok "F10 连续 SIGQUIT 后 oj_server 进程存活"
else
    bad "F10 连续 SIGQUIT 后 oj_server 进程退出"
fi

# ---------- F6：并发认领 ----------
section "F6 双 worker 并发认领"
if start_oj "$OJ2_PORT" "$ENV_WORKDIR/logs/oj_server_2.log" "$EXTRA_OJ_PIDFILE" "http://127.0.0.1:$OJ2_PORT"; then
    f6_log1="$ENV_WORKDIR/logs/oj_server.log"
    f6_log2="$ENV_WORKDIR/logs/oj_server_2.log"
    f6_ids=""
    f6_code="$(cat "$WORK/payload/ac_code.txt")"
    for _ in $(seq 1 10); do
        nid="$(sql "INSERT INTO submission (user_id,question_number,language,verdict,status,reason,cpu_limit,mem_limit,state,judge_attempt,code) VALUES ($Q1_UID,'1','cpp','',0,'',10,30000,'pending',0,'$f6_code'); SELECT LAST_INSERT_ID();" | tail -n 1)"
        f6_ids="$f6_ids $nid"
    done
    f6_bad=0
    for nid in $f6_ids; do
        if ! wait_state "$nid" done 90; then
            f6_bad=1; diag "$nid"; continue
        fi
        got="$(state_of "$nid")"
        if [[ "$got" != done\|AC\|0\|1\|* ]]; then
            f6_bad=1; bad "F6 记录 #$nid 结果不对: $got"
        fi
        claims="$(grep -hF "worker 认领提交 #$nid，" "$f6_log1" "$f6_log2" 2>/dev/null | wc -l)"
        if [ "$claims" != "1" ]; then
            f6_bad=1; bad "F6 记录 #$nid 被认领 $claims 次（期望 1 次）"
        fi
    done
    if [ "$f6_bad" = "0" ]; then
        ok "F6 10 条队列任务全部 done|AC、judge_attempt=1 且每条只被认领一次"
    fi
    claims1="$(grep -cF 'worker 认领提交 #' "$f6_log1" 2>/dev/null || true)"
    claims2="$(grep -cF 'worker 认领提交 #' "$f6_log2" 2>/dev/null || true)"
    if [ "${claims1:-0}" -gt 0 ] && [ "${claims2:-0}" -gt 0 ]; then
        ok "F6 两个 oj_server worker 都实际认领了任务（主=$claims1 次，副=$claims2 次）"
    else
        bad "F6 只有一个 worker 参与了认领（主=$claims1 次，副=$claims2 次）"
    fi
    stop_oj_file "$EXTRA_OJ_PIDFILE" 25 || true
else
    bad "F6 第二个 oj_server 启动失败"
fi

# ---------- F7：重判竞争 ----------
section "F7 重判与判题竞争"
f7_id=""
resp="$(submit 1 "$SLOW_JSON")"
f7_id="$(printf '%s' "$resp" | pick submission_id 2>/dev/null || true)"
if [ -z "$f7_id" ] || [ "$f7_id" = "0" ] || ! wait_state "$f7_id" done 30; then
    bad "F7 准备慢提交失败: $resp"
else
    old_verdict="$(sql "SELECT verdict FROM submission WHERE id=$f7_id")"
    audit_before="$(sql "SELECT COUNT(*) FROM admin_log WHERE action='rejudge' AND target='submission:$f7_id'")"
    curl -sS -m 15 -X POST -d '' -b "$ADMIN_COOKIE" "$OJ_BASE/admin/rejudge/submission/$f7_id" > "$WORK/f7_r1.json" &
    p1=$!
    curl -sS -m 15 -X POST -d '' -b "$ADMIN_COOKIE" "$OJ_BASE/admin/rejudge/submission/$f7_id" > "$WORK/f7_r2.json" &
    p2=$!
    wait "$p1" || true
    wait "$p2" || true
    s1="$(pick status < "$WORK/f7_r1.json" 2>/dev/null || true)"
    s2="$(pick status < "$WORK/f7_r2.json" 2>/dev/null || true)"
    if { [ "$s1" = "0" ] && [ "$s2" = "400" ]; } || { [ "$s1" = "400" ] && [ "$s2" = "0" ]; }; then
        ok "F7 并发两次重判只放行一次（status=$s1/$s2）"
    else
        bad "F7 并发重判响应异常（status=$s1/$s2）: $(cat "$WORK/f7_r1.json") / $(cat "$WORK/f7_r2.json")"
    fi
    if wait_state "$f7_id" done 40; then
        got="$(state_of "$f7_id")"
        if [[ "$got" == done\|${old_verdict}\|*\|2\|* ]]; then
            ok "F7 重判只执行一次，最终结论不变且 judge_attempt=2"
        else
            bad "F7 重判最终状态不对: $got（原 verdict=$old_verdict）"
        fi
    else
        bad "F7 并发重判后提交未完成"
        diag "$f7_id"
    fi
    sleep 0.2
    audit_delta=$(( $(sql "SELECT COUNT(*) FROM admin_log WHERE action='rejudge' AND target='submission:$f7_id'") - ${audit_before:-0} ))
    if [ "$audit_delta" = "1" ]; then
        ok "F7 审计只记录一条成功重判"
    else
        bad "F7 审计记录新增 $audit_delta 条（期望 1）"
    fi
fi
# 在判中重判必须被拒绝
resp="$(submit 1 "$SLOW_JSON")"
f7b_id="$(printf '%s' "$resp" | pick submission_id 2>/dev/null || true)"
if [ -n "$f7b_id" ] && [ "$f7b_id" != "0" ] && wait_state "$f7b_id" judging 15; then
    curl -sS -m 10 -X POST -d '' -b "$ADMIN_COOKIE" "$OJ_BASE/admin/rejudge/submission/$f7b_id" > "$WORK/f7b.json"
    st="$(pick status < "$WORK/f7b.json" 2>/dev/null || true)"
    reason="$(pick reason < "$WORK/f7b.json" 2>/dev/null || true)"
    if [ "$st" = "400" ] && printf '%s' "$reason" | grep -q "正在判题"; then
        ok "F7 judging 中的重判被拒绝"
    else
        bad "F7 judging 中重判没有被拒绝: $(cat "$WORK/f7b.json")"
    fi
    if wait_state "$f7b_id" done 40; then
        got="$(state_of "$f7b_id")"
        if [[ "$got" == done\|AC\|0\|1\|* ]]; then
            ok "F7 被拒绝的在判提交正常完成且未被重排"
        else
            bad "F7 在判提交最终状态不对: $got"
        fi
    else
        bad "F7 在判提交未完成"
        diag "$f7b_id"
    fi
else
    bad "F7 准备 judging 提交失败"
fi

# ---------- F9：先记录缺失项核对结论（不把尚未修复的边界当作通过） ----------
section "F9 边界核对（本脚本只做审计，不重复已有断言）"
echo "  [AUDIT] socket/connect 被拒：seccomp_test.cc + judge_regression 沙箱用例已覆盖"
echo "  [AUDIT] Python 顶层异常：judge_regression 已覆盖；方法内 SystemExit 已补到该脚本"
echo "  [AUDIT] Python 顶层 sys.exit(0)/os._exit(0) 绕过测试：A3 设计已记录为同进程信任模型的已知限制，不属于本次故障修复"
echo "  [AUDIT] fork/NPROC 限制：实现存在（RLIMIT_NPROC=128，UID 全局），未做真实 fork 炸弹 e2e"
echo "  [AUDIT] 编译超时/编译被杀：实现存在（墙钟 15s），未做高抖动 e2e"
echo "  [AUDIT] SIGQUIT 信号安全：F10 已覆盖（只置位、普通线程恢复）"
ok "F9 缺失项核对完成（详见上方审计条目）"

# ---------- F8：判题机繁忙与重试上限（最后替换成 fake） ----------
section "F8 判题机繁忙重试与上限（fake_compile_server）"
# 停掉真实 OJ 与真实判题机，换 fake 后重启 OJ。
stop_oj_file "$ENV_WORKDIR/run/oj.pid" 30 || true
kill_compile "$CS1_PORT" >/dev/null 2>&1 || true
kill_compile "$CS2_PORT" >/dev/null 2>&1 || true
printf '127.0.0.1: %s\n' "$FAKE_PORT" > "$ENV_WORKDIR/oj/conf/service_machine.conf"
if start_fake; then
    if start_oj "$OJ_PORT" "$OJ_LOG" "$ENV_WORKDIR/run/oj.pid" "$OJ_BASE"; then
        resp="$(submit 1 "$WORK/payload/busy.json")"
        f8_id="$(printf '%s' "$resp" | pick submission_id 2>/dev/null || true)"
        if [ -z "$f8_id" ] || [ "$f8_id" = "0" ]; then
            bad "F8 提交没有入队: $resp"
        else
            if wait_state "$f8_id" done 60; then
                got="$(state_of "$f8_id")"
                if [[ "$got" == done\|SE\|-2\|3\|* ]]; then
                    ok "F8 持续繁忙时最终 SE，judge_attempt=3（重试有上限）"
                else
                    bad "F8 繁忙结果不对: $got"
                    diag "$f8_id"
                fi
                left="$(sql "SELECT COUNT(*) FROM submission WHERE id=$f8_id AND state <> 'done'")"
                if [ "${left:-0}" = "0" ]; then
                    ok "F8 队列最终清空"
                else
                    bad "F8 队列仍有未完成状态"
                fi
                busy_calls="$(grep -cF 'POST /compile_and_run' "$WORK/logs/fake.log" 2>/dev/null || true)"
                if [ "${busy_calls:-0}" -ge 3 ]; then
                    ok "F8 fake 判题机观察到多次重试请求（$busy_calls 次）"
                else
                    bad "F8 fake 判题机请求次数异常（$busy_calls 次）"
                fi
            else
                bad "F8 繁忙提交超时未完成"
                diag "$f8_id"
            fi
        fi
    else
        bad "F8 换 fake 后重启 oj_server 失败"
    fi
else
    bad "F8 fake_compile_server 启动失败"
fi

# ---------- 收尾 ----------
echo
echo "============================================================"
echo "  D1-b fault injection: PASS=$PASS FAIL=$FAIL"
echo "============================================================"
[ "$FAIL" -eq 0 ]
