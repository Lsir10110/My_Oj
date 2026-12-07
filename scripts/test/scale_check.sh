#!/bin/bash
# ============================================================
# N1：判题机横向扩容自检（适配常驻 systemd 多实例）
#
# 覆盖四件事：
#   1. service_machine.conf 里的 N 台判题机都在调度池在线
#   2. N*2 个并发提交全部 AC，且每台机器都被实际使用过（采样 /admin/machines 的 load）
#   3. 停掉最后一台 -> 无需发判题请求，周期探活自动摘除；判题仍成功
#   4. 重启该台 -> 自动恢复回调度池；判题仍成功
#
# 前提：
#   * oj_server 处于同步模式（OJ_ASYNC_JUDGE=0，异步模式是单 worker 逐个认领，测不出分摊）
#   * 以 root 运行（用 systemctl stop/start 控制判题机实例）
#   * conf 里 >= 2 台；admin01 可登录（没有就用 regress01 的密码哈希兜底创建）
#
# 用法：
#   sudo ./scripts/test/scale_check.sh
#   OJ_ADMIN_USER=xxx OJ_ADMIN_PASS=yyy sudo -E ./scripts/test/scale_check.sh
# ============================================================
set -u

cd "$(dirname "$0")/../.." || exit 1

OJ="http://127.0.0.1:8080"
CONF="apps/oj_server/conf/service_machine.conf"
ADMIN_USER="${OJ_ADMIN_USER:-admin01}"
ADMIN_PASS="${OJ_ADMIN_PASS:-Test12345}"
COOKIE="/tmp/oj_scale_cookie.txt"
TMPD="$(mktemp -d /tmp/oj_scale.XXXXXX)"
PASS=0
FAIL=0

ok()  { PASS=$((PASS + 1)); echo "  [PASS] $1"; }
bad() { FAIL=$((FAIL + 1)); echo "  [FAIL] $1"; }
# 数据库连接参数：环境变量 / /etc/my-oj/db.env 优先，默认本机开发库
. "$(cd "$(dirname "$0")" && pwd)/db_env.sh"
sql() { mysql_oj -N -B -e "$1" 2>/dev/null; }

if [ "$(id -u)" -ne 0 ]; then
    echo "  [STOP] 本脚本用 systemctl 停/起判题机实例，需要 root：sudo $0"
    exit 1
fi
if [ ! -f "$CONF" ]; then
    echo "  [STOP] 找不到 $CONF"
    exit 1
fi

# ---------- 解析 conf：地址 / 端口 / systemd 单元 ----------
IPS=(); PORTS=(); ADDRS=()
while IFS= read -r line; do
    line="$(printf '%s' "$line" | tr -d ' \r')"
    [ -z "$line" ] && continue
    case "$line" in \#*) continue ;; esac
    ip="${line%%:*}"
    port="${line##*:}"
    [ -z "$ip" ] || [ -z "$port" ] && continue
    IPS+=("$ip"); PORTS+=("$port"); ADDRS+=("$ip:$port")
done < <(grep -E '^[^#].*:' "$CONF")
N=${#ADDRS[@]}
[ "$N" -ge 2 ] || { echo "  [STOP] conf 里至少要有 2 台判题机，当前 $N 台"; exit 1; }

MAIN_PORT=$(systemctl cat compile_server 2>/dev/null \
    | sed -n 's/.*compile_server\/compile_server[[:space:]]\+\([0-9]\+\).*/\1/p' | head -1)
unit_for_port() {
    if [ "$1" = "$MAIN_PORT" ]; then echo "compile_server"; else echo "compile_server@$1"; fi
}

VICTIM_IDX=$((N - 1))
VICTIM_PORT="${PORTS[$VICTIM_IDX]}"
VICTIM_UNIT="$(unit_for_port "$VICTIM_PORT")"
VICTIM_STOPPED=0

cleanup() {
    stop_victim_if_needed
    rm -rf "$TMPD"
    rm -f "$COOKIE"
}
stop_victim_if_needed() {
    if [ "$VICTIM_STOPPED" = 1 ]; then
        systemctl start "$VICTIM_UNIT" 2>/dev/null || true
        VICTIM_STOPPED=0
    fi
}
trap cleanup EXIT

machines() { curl -s -m 10 -b "$COOKIE" "$OJ/admin/machines"; }
online_count() { machines | python3 -c 'import json,sys;print(sum(1 for m in json.load(sys.stdin) if m.get("online")))' 2>/dev/null; }
# 采样各机器 load，记录历史最大值：字典 key 是 addr
sample_loads() {
    while read -r addr load; do
        prev="${MAXLOAD[$addr]:-0}"
        [ "$load" -gt "$prev" ] && MAXLOAD["$addr"]=$load
    done < <(machines | python3 -c '
import json, sys
for m in json.load(sys.stdin):
    print(m["addr"], int(m.get("load", 0)))
' 2>/dev/null)
}

submit_ab() { # submit_ab <输出文件>
    local out="$1"
    curl -s -m 60 -b "$COOKIE" -X POST -H 'Content-Type: application/json' \
        --data-binary "@$TMPD/ab.json" "$OJ/judge/13" >"$out" 2>/dev/null
    python3 -c 'import json,sys;d=json.load(open(sys.argv[1]));print(d.get("verdict","?"),d.get("status","-"))' "$out" 2>/dev/null
}

wait_online() { # wait_online <期望台数> <最长秒>
    local want="$1" limit="$2" i
    for i in $(seq 1 $((limit * 2))); do
        [ "$(online_count)" = "$want" ] && return 0
        sleep 0.5
    done
    return 1
}

echo "== 0. 前置检查 =="
has_probe=0
for i in "${!ADDRS[@]}"; do
    if [ "$(curl -s -o /dev/null -m 2 -w '%{http_code}' "http://${ADDRS[$i]}/hello")" = "200" ]; then
        has_probe=$((has_probe + 1))
    else
        bad "判题机 ${ADDRS[$i]} 不可达（先启动 ${PORTS[$i]} 实例）"
    fi
done
[ "$has_probe" = "$N" ] && ok "conf 中 $N 台判题机都可达" || { echo "  [STOP] 先让全部判题机就绪"; exit 1; }

curl -s -c "$COOKIE" -X POST "$OJ/login" -H 'Content-Type: application/json' \
     -d "{\"username\":\"$ADMIN_USER\",\"password\":\"$ADMIN_PASS\"}" >/dev/null
if [ "$(machines | head -c 1)" != "[" ]; then
    # 干净库兜底：用 regress01 的密码哈希创建一个可提交的管理员（judge_regression 会先建 regress01）
    sql "INSERT INTO user(username,password_hash,role,status)
         SELECT '$ADMIN_USER',password_hash,1,0 FROM user WHERE username='regress01'
         AND NOT EXISTS(SELECT 1 FROM user WHERE username='$ADMIN_USER');" >/dev/null 2>&1
    sql "UPDATE user SET role=1,status=0 WHERE username='$ADMIN_USER';" >/dev/null 2>&1
    sql "INSERT INTO user_identity(user_id,type,value,verified,is_primary)
         SELECT id,'email','$ADMIN_USER@oj.invalid',1,1 FROM user WHERE username='$ADMIN_USER'
         AND NOT EXISTS(SELECT 1 FROM user_identity WHERE user_id=(SELECT id FROM user WHERE username='$ADMIN_USER') AND type='email');" >/dev/null 2>&1
    curl -s -c "$COOKIE" -X POST "$OJ/login" -H 'Content-Type: application/json' \
         -d "{\"username\":\"$ADMIN_USER\",\"password\":\"$ADMIN_PASS\"}" >/dev/null
fi
[ "$(machines | head -c 1)" = "[" ] && ok "管理员登录成功，能读机器列表" || { bad "管理员登录失败"; exit 1; }

# 同步模式探测：异步模式提交立即返回 PENDING，分摊/负载不可见
printf '%s' '{"code":"#include <iostream>\nint main(){long long a,b;if(!(std::cin>>a>>b))return 0;std::cout<<a+b<<\"\\n\";return 0;}","input":"1 2\n"}' >"$TMPD/ab.json"
r=$(submit_ab "$TMPD/probe.json")
if [ "${r%% *}" = "PENDING" ]; then
    bad "当前 oj_server 是异步模式，分摊与负载只看得到单 worker 行为"
    echo "         请用 OJ_ASYNC_JUDGE=0 启动 oj_server 后重跑"
    exit 1
fi
ok "oj_server 处于同步模式"

n=$(online_count)
[ "$n" = "$N" ] && ok "调度池在线数 = $N（与 conf 一致）" || bad "在线数 = ${n:-?}（期望 $N）"
conf_addrs=$(machines | python3 -c 'import json,sys;print(" ".join(sorted(m["addr"] for m in json.load(sys.stdin) if m.get("online"))))' 2>/dev/null)
want_addrs=$(printf '%s\n' "${ADDRS[@]}" | sort | tr '\n' ' ' | sed 's/ $//')
[ "$conf_addrs" = "$want_addrs" ] && ok "在线机器与 conf 完全一致" || bad "在线机器不一致：got [$conf_addrs] want [$want_addrs]"

echo "== 1. 分摊：$((N * 2)) 个并发提交 =="
declare -A MAXLOAD
for i in $(seq 1 $((N * 2))); do
    submit_ab "$TMPD/s$i.json" >"$TMPD/s$i.out" &
done
# 在任务运行期间持续采样，确认每台机器都真的被使用过
for _ in $(seq 1 60); do
    sample_loads
    sleep 0.05
done
wait
ac=0; other=0
for i in $(seq 1 $((N * 2))); do
    r=$(cat "$TMPD/s$i.out" 2>/dev/null)
    if [ "${r%% *}" = "AC" ]; then
        ac=$((ac + 1))
    else
        other=$((other + 1))
        echo "     第 $i 个并发提交非 AC："
        python3 - "$TMPD/s$i.json" <<'PYEOF' 2>/dev/null || true
import json, sys
d = json.load(open(sys.argv[1]))
keep = ["id", "verdict", "status", "reason", "stdout", "time", "memory"]
print("     " + json.dumps({k: d.get(k) for k in keep if k in d}, ensure_ascii=False))
PYEOF
    fi
done
[ "$ac" = "$((N * 2))" ] && ok "$((N * 2)) 个并发提交全部 AC" || bad "并发提交 AC=$ac/$((N * 2))，其他 $other"
used=0
for i in "${!ADDRS[@]}"; do
    a="${ADDRS[$i]}"
    if [ "${MAXLOAD[$a]:-0}" -ge 1 ]; then used=$((used + 1)); fi
done
[ "$used" = "$N" ] && ok "$N 台机器都被实际分配到任务（load 采样）" \
    || bad "只有 $used/$N 台被使用过（MAXLOAD=${MAXLOAD[*]:-空}）"

echo "== 2. 故障：停掉 $VICTIM_PORT（$VICTIM_UNIT） =="
systemctl stop "$VICTIM_UNIT" 2>/dev/null || { bad "无法停止 $VICTIM_UNIT"; exit 1; }
VICTIM_STOPPED=1
ok "已停止 $VICTIM_UNIT（不发判题请求，等周期探活摘除）"
if wait_online $((N - 1)) 25; then
    ok "最长 25s 内探活把 $VICTIM_PORT 摘除（在线 $((N - 1)) 台）"
else
    bad "25s 内没有摘除死掉的 $VICTIM_PORT（在线 $(online_count) 台）"
fi
ac=0
for i in 1 2 3; do submit_ab "$TMPD/f$i.json" >"$TMPD/f$i.out" & done
wait
for i in 1 2 3; do [ "$(cat "$TMPD/f$i.out")" = "AC 0" ] && ac=$((ac + 1)); done
[ "$ac" = "3" ] && ok "故障期间判题仍成功（3/3 AC）" || bad "故障期间判题 AC=$ac/3"

echo "== 3. 恢复：重启 $VICTIM_UNIT =="
systemctl start "$VICTIM_UNIT" 2>/dev/null || bad "无法启动 $VICTIM_UNIT"
VICTIM_STOPPED=0
if wait_online "$N" 20; then
    ok "20s 内 $VICTIM_PORT 自动回到调度池（在线 $N 台）"
else
    bad "20s 内没有恢复（在线 $(online_count) 台）"
fi
r1=$(submit_ab "$TMPD/r1.json"); r2=$(submit_ab "$TMPD/r2.json")
[ "${r1%% *}" = "AC" ] && [ "${r2%% *}" = "AC" ] && ok "恢复后判题成功（2/2 AC）" \
    || bad "恢复后判题异常：$r1 / $r2"

echo "============================================================"
echo "  PASS=$PASS  FAIL=$FAIL"
[ "$FAIL" -eq 0 ] || exit 1
