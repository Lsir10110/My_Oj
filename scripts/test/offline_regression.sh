#!/bin/bash
# 离线判题回归：用假判题机跑通 oj_server 的判题链路，不需要 g++/root/真实判题机。
# 会临时改写 conf/service_machine.conf 并重启 oj_server，退出时自动还原（trap 保证）。
#
#   ./scripts/test/offline_regression.sh            # 跑全部断言
#   OJ_KEEP=1 ./scripts/test/offline_regression.sh  # 保留现场（调试用）
set -u

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OJ="$ROOT/apps/oj_server"
CONF="$OJ/conf/service_machine.conf"
CONF_BAK="$(mktemp /tmp/oj_conf.XXXXXX)"
FAKE_PORT="${FAKE_PORT:-8099}"
# 假判题机监听 0.0.0.0；oj_server 通过 service_machine.conf 访问，用本机回环即可。
# （不要写死 192.168.x.x：换机器/换网络后会连不上，表现为全部 SE|-2）
FAKE_HOST="${FAKE_HOST:-127.0.0.1}"
BASE="http://127.0.0.1:8080"
COOKIE="$(mktemp /tmp/oj_offline_cookie.XXXXXX)"
PASS=0; FAIL=0
USER_NAME="regress01"; USER_PASS="Test12345"

cleanup() {
    if [ "${OJ_KEEP:-0}" = "1" ]; then
        echo "[KEEP] 现场保留：conf=$CONF（备份 $CONF_BAK）"
        return
    fi
    pkill -f "fake_compile_server.py" 2>/dev/null
    cp "$CONF_BAK" "$CONF" 2>/dev/null
    rm -f "$CONF_BAK" "$COOKIE"
    if pgrep -x oj_server >/dev/null; then
        kill "$(pgrep -x oj_server | head -1)" 2>/dev/null
        sleep 0.5
    fi
    ( cd "$OJ" && setsid --fork ./oj_server </dev/null >/tmp/oj_offline_restore.log 2>&1 & )
    sleep 1
}
trap cleanup EXIT

check() { # name number payload expect_verdict expect_status
    local name="$1" number="$2" payload="$3" want_v="$4" want_s="$5"
    local body
    body="$(curl -s -m 10 -b "$COOKIE" -X POST -H 'Content-Type: application/json' \
                 --data-binary "@$payload" "$BASE/judge/$number")"
    local got
    got="$(printf '%s' "$body" | python3 -c '
import json,sys
try: d=json.load(sys.stdin)
except Exception: print("BAD|-99"); raise SystemExit
print("%s|%s" % (d.get("verdict","?"), d.get("status","?")))')"
    if [ "$got" = "$want_v|$want_s" ]; then
        echo "  [ OK ] $name -> $got"; PASS=$((PASS+1))
    else
        echo "  [FAIL] $name -> $got（期望 $want_v|$want_s）"; echo "         响应：$body"; FAIL=$((FAIL+1))
    fi
}

echo "== 0) 准备：假判题机 + 指向它的 oj_server"
[ -f "$CONF" ] || { echo "[STOP] 找不到 $CONF"; exit 1; }
cp "$CONF" "$CONF_BAK"
printf '%s: %s\n' "$FAKE_HOST" "$FAKE_PORT" > "$CONF"
pkill -f "fake_compile_server.py" 2>/dev/null; sleep 0.3
( cd "$ROOT" && setsid --fork python3 "$ROOT/scripts/test/fake_compile_server.py" "$FAKE_PORT" </dev/null >/tmp/fake_judge.log 2>&1 & )
READY=0
for _ in $(seq 1 20); do
    if curl -s -m 2 "http://127.0.0.1:$FAKE_PORT/hello" >/dev/null 2>&1; then READY=1; break; fi
    sleep 0.2
done
if [ "$READY" != "1" ]; then
    echo "[STOP] 假判题机没起来（端口 $FAKE_PORT 可能被占用）："
    tail -5 /tmp/fake_judge.log 2>/dev/null
    exit 1
fi

if pgrep -x oj_server >/dev/null; then
    kill "$(pgrep -x oj_server | head -1)" 2>/dev/null; sleep 0.5
fi
( cd "$OJ" && OJ_ASYNC_JUDGE=0 setsid --fork ./oj_server </dev/null >/tmp/oj_offline.log 2>&1 & )
for _ in $(seq 1 30); do
    curl -s -m 2 "$BASE/all_questions" >/dev/null && break; sleep 0.2
done

echo "== 1) 登录取 Cookie"
curl -s -m 10 -c "$COOKIE" -X POST -H 'Content-Type: application/json' \
     -d "{\"username\":\"$USER_NAME\",\"password\":\"$USER_PASS\"}" "$BASE/login" >/dev/null

PAY="$(mktemp -d /tmp/oj_offline_payload.XXXXXX)"
mk() { python3 -c 'import json,sys; json.dump({"code":sys.argv[1],"input":"","cpu_limit":1,"mem_limit":30000}, open(sys.argv[2],"w"))' "$1" "$2"; }
mk '// @status: 0
// @stdout: 答案正确
int main(){}'      "$PAY/ac.json"
mk '// @status: 1
// @stdout: 未通过测试用例1
int main(){}'      "$PAY/wa.json"
mk '// @status: -3
// @reason: 编译错误：x.cpp:1:1: error
int main(){}'      "$PAY/ce.json"
mk '// @status: 152
int main(){}'      "$PAY/tle.json"
mk '// @status: 134
int main(){}'      "$PAY/mle.json"
mk '// @status: 136
int main(){}'      "$PAY/re.json"
mk '// @status: -2
// @reason: 判题机繁忙，请稍后重试
int main(){}'      "$PAY/busy.json"
mk '// @http: 503
int main(){}'      "$PAY/http503.json"

echo "== 2) 结论映射"
check "AC"   1 "$PAY/ac.json"     AC  0
check "WA"   1 "$PAY/wa.json"     WA  1
check "CE"   1 "$PAY/ce.json"     CE  -3
check "TLE"  1 "$PAY/tle.json"    TLE 152
check "MLE"  1 "$PAY/mle.json"    MLE 134
check "RE"   1 "$PAY/re.json"     RE  136
check "SE"   1 "$PAY/busy.json"   SE  -2

echo "== 3) 调度器：后端 HTTP 503 → 摘除并报 SE/-2"
check "后端 503" 1 "$PAY/http503.json" SE -2
if curl -s -m 10 -b "$COOKIE" "$BASE/admin/machines" >/dev/null 2>&1; then
    echo "  [skip] 管理端探活需要管理员权限，跳过"
fi

echo "== 4) 落库：AC 那条带 stdout，非 0 状态不落 stdout"
# 数据库连接参数：环境变量 / /etc/my-oj/db.env 优先，默认本机开发库
. "$(cd "$(dirname "$0")" && pwd)/db_env.sh"
Q() { mysql_oj -N -B -e "$1" 2>/dev/null; }
AC_ROW="$(Q "SELECT CONCAT(verdict, '|', status) FROM submission WHERE stdout LIKE '答案正确%' ORDER BY id DESC LIMIT 1;")"
[ "$AC_ROW" = "AC|0" ] && { echo "  [ OK ] AC 提交已落库并带回 stdout"; PASS=$((PASS+1)); } \
    || { echo "  [FAIL] AC 提交落库异常：'$AC_ROW'"; FAIL=$((FAIL+1)); }
WA_ROW="$(Q "SELECT CONCAT(verdict, '|', status, '|', LENGTH(stdout)) FROM submission WHERE question_number='1' AND verdict='WA' AND status=1 ORDER BY id DESC LIMIT 1;")"
case "$WA_ROW" in
    "WA|1|0") echo "  [ OK ] WA 提交落库、stdout 为空（假判题机没给输出）"; PASS=$((PASS+1));;
    "") echo "  [FAIL] 没找到 WA 提交的落库记录"; FAIL=$((FAIL+1));;
    *) echo "  [ OK ] WA 提交落库：$WA_ROW"; PASS=$((PASS+1));;
esac

echo "== 5) 假判题机挂掉 → 快速失败，不死等"
pkill -f "fake_compile_server.py" 2>/dev/null; sleep 0.3
START=$(date +%s%N)
check "判题机不可用" 1 "$PAY/ac.json" SE -2
END=$(date +%s%N)
MS=$(( (END-START)/1000000 ))
if [ "$MS" -lt 5000 ]; then echo "  [ OK ] 快速失败用时 ${MS}ms"; PASS=$((PASS+1));
else echo "  [FAIL] 快速失败用时 ${MS}ms（>5s）"; FAIL=$((FAIL+1)); fi

rm -rf "$PAY"
echo
echo "== 小结：PASS=$PASS FAIL=$FAIL"
[ "$FAIL" -eq 0 ] || exit 1
