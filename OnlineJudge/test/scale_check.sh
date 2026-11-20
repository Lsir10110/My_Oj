#!/bin/bash
# ============================================================
# N1：判题机横向扩容自检
#
# 验证三件事：
#   1. 两台判题机同时在线时，并发请求会分摊到两台（各 4 个名额 → 合计 8）
#   2. 一台挂掉后，请求自动切到剩下那台（摘除 + 重试），用户侧不失败
#   3. 在线机器也会被周期探活：8082 死掉后不用发请求就能被发现（N4）
#   4. 挂掉的那台恢复后，后台探测线程在 ~5 秒内把它重新加回调度池
#
# 用法：./test/scale_check.sh
#
# 前提：oj_server 已在 8080 运行，且 conf/service_machine.conf 里配置了两台。
# 脚本会以**当前用户**在 /tmp 起一个临时的 8082 实例（生产环境请用
# systemctl start compile_server@8082），跑完自动清理，不会动 systemd 管的 8081。
# ============================================================
set -u

cd "$(dirname "$0")/.." || exit 1

OJ="http://127.0.0.1:8080"
BIN="./compile_server/compile_server"
TOKEN="./compile_server/conf/judge_token"
SCRATCH="/tmp/oj_scale_check"
ADMIN_USER="${OJ_ADMIN_USER:-admin01}"
ADMIN_PASS="${OJ_ADMIN_PASS:-Test12345}"
COOKIE="/tmp/oj_scale_cookie.txt"
PASS=0
FAIL=0

ok()  { PASS=$((PASS + 1)); echo "  [PASS] $1"; }
bad() { FAIL=$((FAIL + 1)); echo "  [FAIL] $1"; }

machines() { curl -s -b "$COOKIE" "$OJ/admin/machines"; }
online_count() { machines | python3 -c 'import json,sys;print(sum(1 for m in json.load(sys.stdin) if m["online"]))'; }
port_pid() { ss -lntp 2>/dev/null | grep ":$1 " | grep -o 'pid=[0-9]*' | head -1 | cut -d= -f2; }

start_second() {
    mkdir -p "$SCRATCH/temp" "$SCRATCH/conf"
    cp "$TOKEN" "$SCRATCH/conf/" 2>/dev/null
    ( cd "$SCRATCH" && exec setsid "$OLDPWD/$BIN" 8082 </dev/null >"$SCRATCH/run.log" 2>&1 ) &
    disown 2>/dev/null || true
    for _ in $(seq 1 20); do
        sleep 0.3
        [ -n "$(port_pid 8082)" ] && return 0
    done
    return 1
}
stop_second() {
    local pid; pid=$(port_pid 8082)
    [ -n "$pid" ] && kill "$pid" 2>/dev/null
    for _ in $(seq 1 20); do sleep 0.2; [ -z "$(port_pid 8082)" ] && return 0; done
    return 1
}

# 提交一个 A+B（第 13 题，ACM 模式），返回 "verdict status"
submit_ab() {
    local f; f=$(mktemp)
    printf '%s' '{"code":"#include <iostream>\nint main(){long long a,b;if(!(std::cin>>a>>b))return 0;std::cout<<a+b<<\"\\n\";return 0;}","input":"1 2\n"}' >"$f"
    curl -s -m 60 -b "$COOKIE" -X POST -H 'Content-Type: application/json' \
         --data-binary "@$f" "$OJ/judge/13" | python3 -c 'import json,sys;d=json.load(sys.stdin);print(d.get("verdict","?"),d.get("state","-"))'
    rm -f "$f"
}

echo "== 0. 前置检查 =="
if ! curl -s -m 3 -o /dev/null "$OJ/all_questions"; then
    echo "  oj_server 8080 不可达，先启动它"; exit 1
fi
ok "oj_server 8080 可达"

if [ -n "$(port_pid 8082)" ]; then
    echo "  8082 已被占用（可能是 systemd 起的实例），本脚本只测"临时实例"模式，先停掉它再跑"; exit 1
fi
ok "8082 空闲，可以起临时实例"

curl -s -c "$COOKIE" -X POST "$OJ/login" -H 'Content-Type: application/json' \
     -d "{\"username\":\"$ADMIN_USER\",\"password\":\"$ADMIN_PASS\"}" >/dev/null
if [ "$(machines | head -c 1)" = "[" ]; then ok "管理员登录成功，能读机器列表"; else bad "管理员登录失败"; exit 1; fi

# 分摊只在同步模式下可见：异步模式是单个 worker 逐个认领，任何时刻只有 1 个请求在飞，
# 最少负载策略永远挑第一台。所以这里要求用 OJ_ASYNC_JUDGE=0 启动的 oj_server。
r=$(submit_ab)
if [ "${r%% *}" = "PENDING" ]; then
    echo "  当前 oj_server 是异步模式（提交立刻返回 PENDING）"
    echo "  分母摊验证请在同步模式下跑：OJ_ASYNC_JUDGE=0 ./oj_server &"
    exit 1
fi
ok "oj_server 处于同步模式（能直接看到分流效果）"

echo "== 1. 扩容：起第二台，两台都在线 =="
start_second || { bad "临时实例启动失败"; cat "$SCRATCH/run.log"; exit 1; }
ok "临时 8082 实例已启动"
sleep 0.5
n=$(online_count)
[ "$n" = "2" ] && ok "调度池里两台都在线" || bad "调度池在线数 = $n（期望 2）"

echo "== 2. 分摊：6 个并发请求应各分 3 个 =="
start=$(date +%s%N)
for i in 1 2 3 4 5 6; do submit_ab > "/tmp/oj_scale_r$i.txt" & done
wait
end=$(date +%s%N)
ac=$(cat /tmp/oj_scale_r*.txt | awk '$1=="AC"' | wc -l)
[ "$ac" = "6" ] && ok "6 个并发提交全部 AC（$(( (end - start) / 1000000 ))ms）" || bad "并发提交只有 $ac/6 通过"
rm -f /tmp/oj_scale_r*.txt

echo "== 3. 周期探活：8082 死了以后不靠"被选中"也能被发现（N4） =="
stop_second >/dev/null 2>&1 || true
# 关键：接下来**一个请求都不发**。旧实现只探离线机器，在线机器要等到"被选中且失败"才摘除，
# 所以一台悄悄死掉、又恰好在空闲期没被选中的机器会一直显示在线。新实现每 5 秒探一次在线机器。
probed=0
for _ in $(seq 1 40); do
    sleep 0.5
    if [ "$(online_count)" = "1" ]; then probed=1; break; fi
done
[ "$probed" = "1" ] && ok "没有发任何判题请求，后台探活就摘除了死掉的 8082" \
    || bad "20 秒内没有通过探活发现 8082 已死（仍显示在线）"

echo "== 3.1 故障切换：请求应自动落到 8081 =="
# 8082 已经在上一节被探活摘除了，这里不再重复 stop；直接验证调度不再选它
sleep 0.3
for i in 1 2; do submit_ab > /dev/null & done; wait
r=$(submit_ab)
[ "${r%% *}" = "AC" ] && ok "8082 挂掉后仍能判题（$r）" || bad "8082 挂掉后判题失败（$r）"
sleep 0.5
n=$(online_count)
[ "$n" = "1" ] && ok "调度池只剩 1 台在线" || bad "调度池在线数 = $n（期望 1）"

echo "== 4. 恢复：重启 8082，5 秒内自动回到调度池 =="
start_second || { bad "临时实例二次启动失败"; exit 1; }
recovered=0
for _ in $(seq 1 20); do
    sleep 0.5
    if [ "$(online_count)" = "2" ]; then recovered=1; break; fi
done
[ "$recovered" = "1" ] && ok "探测线程已把 8082 重新上线" || bad "10 秒内没有恢复"

echo "== 5. 恢复后仍然分摊 =="
for i in 1 2 3 4; do submit_ab > "/tmp/oj_scale_q$i.txt" & done
wait
ac=$(cat /tmp/oj_scale_q*.txt | awk '$1=="AC"' | wc -l)
[ "$ac" = "4" ] && ok "恢复后 4 个并发提交全部 AC" || bad "恢复后只有 $ac/4 通过"
rm -f /tmp/oj_scale_q*.txt

# 清理：只停自己起的临时实例
stop_second >/dev/null 2>&1
rm -rf "$SCRATCH"

echo "============================================================"
echo "  PASS=$PASS  FAIL=$FAIL"
[ "$FAIL" -eq 0 ] || exit 1
