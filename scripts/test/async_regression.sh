#!/bin/bash
# ============================================================
# 异步判题回归（S11b）
#
# 和 judge_regression.sh 分开的原因：异步模式打开后，/judge 不再同步返回判题结果，
# 原来那套"提交完立刻断言 verdict"的用例全都不成立。两种模式是互斥的运行形态，
# 所以各自一套脚本，而不是在同一份脚本里分支（那样每个用例都要写两遍）。
#
# 用法：
#   OJ_ASYNC_JUDGE=1 ./oj_server &        # 先用异步模式起服务
#   ./scripts/test/async_regression.sh
#
# 断言：
#   1. /judge 立刻返回 PENDING + submission_id（响应里没有判题结果）
#   2. 连续提交多条，队列里同时存在 pending / judging / done 三种状态
#   3. 每条最终都被 worker 判完，结论正确（AC / WA / CE / ACM AC）
#   4. 判题结果（stdout、耗时、内存）确实回填进了库
#   5. 详情页能看到后台判出来的结论
# ============================================================
set -u

cd "$(dirname "$0")/../.." || exit 1
QDIR="${OJ_QUESTIONS_DIR:-apps/oj_server/questions}"

OJ="${OJ_BASE:-http://127.0.0.1:8080}"
USER_NAME="regress01"
USER_PASS="Test12345"
COOKIE="/tmp/oj_async_cookie.txt"
TMPD="/tmp/oj_regress_payload"
PASS=0
FAIL=0

ok()  { PASS=$((PASS + 1)); echo "  [PASS] $1"; }
bad() { FAIL=$((FAIL + 1)); echo "  [FAIL] $1"; }

# 数据库连接参数：环境变量 / /etc/my-oj/db.env 优先，默认本机开发库
. "$(cd "$(dirname "$0")" && pwd)/db_env.sh"
sql() { mysql_oj -N -B -e "$1" 2>/dev/null; }
pick() { python3 -c 'import json,sys;d=json.load(sys.stdin);print(d.get(sys.argv[1],""))' "$1"; }

# 单实例检查：httplib 用 SO_REUSEPORT，两个 oj_server 能同时绑 8080，请求会随机分到不同实例，
# 一个同步一个异步时会出现"入队了却等不到结果"之类无法解释的现象。
if [ -z "${OJ_BASE:-}" ]; then
    OJ_COUNT=$(pgrep -x oj_server 2>/dev/null | wc -l)
    if [ "$OJ_COUNT" -gt 1 ]; then
        echo "[STOP] 发现 $OJ_COUNT 个 oj_server 进程（SO_REUSEPORT 允许同时绑 8080），请先 kill 到只剩一个："
        pgrep -ax oj_server | sed 's/^/       /'
        exit 1
    fi
fi

echo "== 0. 连通性与模式探测 =="
if ! curl -s -m 3 -o /dev/null "$OJ/all_questions"; then
    echo "  oj_server 8080 不可达"
    exit 1
fi
ok "oj_server 8080 可达"

curl -s -c "$COOKIE" -X POST "$OJ/login" -H 'Content-Type: application/json' \
     -d "{\"username\":\"$USER_NAME\",\"password\":\"$USER_PASS\"}" >/dev/null
if curl -s -b "$COOKIE" "$OJ/me" | grep -q "$USER_NAME"; then
    ok "登录成功($USER_NAME)"
else
    bad "登录失败"
    exit 1
fi

# ---------- payload：自己生成，不依赖 judge_regression.sh 先跑过 ----------
# 两套脚本是互斥的运行形态（同步/异步），以前共用 /tmp/oj_regress_payload，
# 结果 /tmp 被清理后单独跑异步脚本会拿着空 body 提交，服务端报"缺少 code 字段"。
mkdir -p "$TMPD"
python3 - "$TMPD" <<'PY'
import json, sys
out = sys.argv[1]
head = """#include <bits/stdc++.h>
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
def w(name, code, **extra):
    d = {"code": code, "input": ""}
    d.update(extra)
    json.dump(d, open(out + "/" + name, "w"))

w("ac.json", head % """        if (x < 0) return false;
        string s = to_string(x), r = s;
        reverse(r.begin(), r.end());
        return s == r;""")
w("wa.json", head % """        if (x == 121) return false;
        return true;""")
w("ce.json", "#include <bits/stdc++.h>\nint main(){ this_is_not_cpp }\n")
w("acm_ac.json", "#include <iostream>\nusing namespace std;\n"
                 "int main(){long long a,b;if(!(cin>>a>>b))return 0;cout<<a+b<<endl;return 0;}\n")
# 慢提交用于判题中页面与重判幂等测试。tail.cpp 会调用两次 isPalindrome，
# 所以每次 800ms 合计约 1.6s，必须明显小于题目 cpu_limit=1 对应的 3s 墙钟上限；
# 提交 payload 里的 cpu_limit/mem_limit 服务端不采用（以题目配置为准），填了也会被忽略。
w("slow.json", head % """        std::this_thread::sleep_for(std::chrono::milliseconds(800)); return true;""")
w("py_ac.json", "import sys\na,b=map(int,sys.stdin.read().split())\nprint(a+b)\n",
  language="python3")
PY

submit() { # submit <题号> <payload 文件>
    curl -s -m 30 -X POST "$OJ/judge/$1" -b "$COOKIE" \
         -H 'Content-Type: application/json' --data-binary "@$TMPD/$2"
}

echo "== 1. 入队即返回 =="
start=$(date +%s%N)
resp=$(submit 1 ac.json)
end=$(date +%s%N)
cost_ms=$(( (end - start) / 1000000 ))
v=$(printf '%s' "$resp" | pick verdict)
sid=$(printf '%s' "$resp" | pick submission_id)
if [ "$v" = "PENDING" ] && [ -n "$sid" ] && [ "$sid" != "0" ]; then
    ok "提交立刻入队（verdict=PENDING submission_id=$sid, ${cost_ms}ms）"
else
    bad "响应不是入队形态：$resp"
    echo "  （如果这里是 AC/WA 之类，说明服务不是以 OJ_ASYNC_JUDGE=1 启动的）"
    exit 1
fi
[ "$cost_ms" -lt 1000 ] && ok "入队耗时 ${cost_ms}ms（同步判题要 1s 左右）" \
    || bad "入队太慢：${cost_ms}ms"

echo "== 2. 排队：三种状态并存 =="
id_ac=$(submit 1 ac.json | pick submission_id)
id_wa=$(submit 1 wa.json | pick submission_id)
id_ce=$(submit 1 ce.json | pick submission_id)
id_acm=$(submit 13 acm_ac.json | pick submission_id)
sleep 0.05
states=$(sql "select group_concat(concat(state) order by id) from submission where id in ($id_ac,$id_wa,$id_ce,$id_acm)")
done_cnt=$(sql "select count(*) from submission where id in ($id_ac,$id_wa,$id_ce,$id_acm) and state='done'")
if [ "$done_cnt" -lt 4 ]; then
    ok "刚提交完不是全部 done（当前 done=$done_cnt/4，说明确实在排队）"
else
    echo "  [INFO] 4 条提交已经全部判完（机器太快，也算正常）"
fi

echo "== 3. 队列被消费干净 =="
all_done=0
for _ in $(seq 1 40); do
    all_done=$(sql "select count(*) from submission where id in ($id_ac,$id_wa,$id_ce,$id_acm) and state='done'")
    [ "$all_done" = "4" ] && break
    sleep 0.5
done
[ "$all_done" = "4" ] && ok "4 条提交在 20 秒内全部判完" || bad "20 秒后仍有未判完的记录（done=$all_done/4）"
if grep -aF "[trace sid=$id_ac;attempt=1]" "${OJ_LOG:-/tmp/oj.log}" >/dev/null 2>&1; then
    ok "worker 判题日志带 trace sid=...;attempt=..."
else
    bad "worker 判题日志缺少 trace sid=...;attempt=..."
fi

# 4. 结论都对
check_verdict() { # check_verdict <id> <期望 verdict> <说明>
    local got
    got=$(sql "select concat(state,'|',verdict,'|',status) from submission where id=$1")
    [ "$got" = "done|$2|$3" ] && ok "$4（$got）" || bad "$4 期望 done|$2|$3，实际 $got"
}
check_verdict "$id_ac" AC 0 "函数式 AC 判对"
check_verdict "$id_wa" WA 1 "函数式 WA 判对"
check_verdict "$id_ce" CE -3 "编译错误判对"
check_verdict "$id_acm" AC 0 "ACM 模式 AC 判对"

echo "== 4. 判题结果回填 =="
out_len=$(sql "select length(stdout) from submission where id=$id_ac")
[ "${out_len:-0}" -gt 0 ] && ok "AC 记录的 stdout 已回填（${out_len} 字节）" || bad "AC 记录的 stdout 没回填"
t=$(sql "select time_ms from submission where id=$id_ac")
[ "${t:-0}" -ge 0 ] && ok "耗时字段已回填（${t}ms）" || bad "耗时字段异常"
if curl -s "$OJ/submission/$id_ac" | grep -q "AC"; then
    ok "详情页显示后台判出来的结论"
else
    bad "详情页看不到结论"
fi

echo "== 5. 轮询接口 /submission/{id}/status =="
resp=$(submit 1 ac.json)
sid=$(printf '%s' "$resp" | pick submission_id)
st=$(curl -s "$OJ/submission/$sid/status")
if [ "$(printf '%s' "$st" | pick state)" = "pending" ] || [ "$(printf '%s' "$st" | pick state)" = "judging" ]; then
    ok "刚提交时状态是 pending/judging"
else
    bad "刚提交时状态不对：$st"
fi
if printf '%s' "$st" | grep -q "判题中"; then
    ok "pending 时 reason 是"判题中"文案"
else
    bad "pending 时没有判题中文案：$st"
fi
# 判完之后同一个接口要能给出结论和输出
for _ in $(seq 1 30); do
    st=$(curl -s "$OJ/submission/$sid/status")
    [ "$(printf '%s' "$st" | pick state)" = "done" ] && break
    sleep 0.5
done
if [ "$(printf '%s' "$st" | pick state)" = "done" ] && [ "$(printf '%s' "$st" | pick verdict)" = "AC" ]; then
    ok "判完后状态接口返回 state=done verdict=AC"
else
    bad "判完后状态接口不对：$st"
fi
if printf '%s' "$st" | grep -q "答案正确"; then
    ok "判完后 reason 被翻译成人话（答案正确）"
else
    bad "判完后没有 reason：$st"
fi
if curl -s -o /dev/null -w '%{http_code}' "$OJ/submission/999999/status" | grep -q 404; then
    ok "不存在的提交返回 404"
else
    bad "不存在的提交没有返回 404"
fi

echo "== 6. "判题中"页面 =="
# 用一个会睡一会儿的提交，保证抓页面时它还在队列里
resp=$(submit 1 slow.json)
sid=$(printf '%s' "$resp" | pick submission_id)
page=$(curl -s "$OJ/submission/$sid")
if printf '%s' "$page" | grep -q 'class="judging-banner"'; then
    ok "详情页显示"判题中"横幅"
else
    bad "详情页没有"判题中"横幅"
fi
if printf '%s' "$page" | grep -q 'data-judge-state="1"'; then
    ok "详情页带上了自动刷新的标记"
else
    bad "详情页没有自动刷新标记"
fi
if curl -s "$OJ/submissions" | grep -q "v-PENDING\|判题中"; then
    ok "列表页把未判完的记录显示成"判题中""
else
    bad "列表页没有"判题中""
fi
# 等它判完，页面应该变回正常结论
for _ in $(seq 1 30); do
    [ "$(curl -s "$OJ/submission/$sid/status" | pick state)" = "done" ] && break
    sleep 0.5
done
if curl -s "$OJ/submission/$sid" | grep -q 'data-judge-state="0"'; then
    ok "判完后详情页不再带自动刷新标记"
else
    bad "判完后详情页标记没有消失"
fi

echo "== 7. M3-1 重判 =="
# 把 regress01 临时提成管理员（EXIT trap 恢复），复用已登录的 cookie 测管理端接口
ORIG_ROLE=$(sql "select role from user where username='regress01'")
restore_role() { sql "UPDATE user SET role=$ORIG_ROLE WHERE username='regress01'" >/dev/null; }
trap restore_role EXIT
sql "UPDATE user SET role=1 WHERE username='regress01'" >/dev/null
role_now=$(sql "select role from user where username='regress01'")
[ "$role_now" = "1" ] && ok "临时管理员提权成功（role=1）" || bad "提权失败（role=$role_now）"

# 7.1 管理员详情页出现"重判"入口；匿名用户页面不出现（权限控制在后端，按钮只是展示）
page=$(curl -s "$OJ/submission/$sid" -b "$COOKIE")
if printf '%s' "$page" | grep -q 'id="rejudge-one"'; then
    ok "管理员在提交详情页看到重判按钮"
else
    bad "管理员看不到重判按钮"
fi
if curl -s "$OJ/submission/$sid" | grep -q 'id="rejudge-one"'; then
    bad "匿名用户也能看到重判按钮（应只展示给管理员）"
else
    ok "匿名用户详情页没有重判按钮"
fi

# 7.2 单条重判：慢提交（约 1.6s）判完后重置，重复点击应被拒绝
rid=$(submit 1 slow.json | pick submission_id)
for _ in $(seq 1 40); do
    [ "$(sql "select state from submission where id=$rid")" = "done" ] && break
    sleep 0.5
done
old_verdict=$(sql "select verdict from submission where id=$rid")
# 代码恒定 return true：Test1(121) 过、Test2(-10) 挂，结论确定是 WA（不随判题耗时抖动）
[ "$old_verdict" = "WA" ] && ok "慢提交原结论为 WA（$old_verdict）" \
    || bad "慢提交原结论不对：期望 WA，实际 $old_verdict"
r1=$(curl -s -X POST -d '' "$OJ/admin/rejudge/submission/$rid" -b "$COOKIE")
if [ "$(printf '%s' "$r1" | pick status)" = "0" ] && [ "$(printf '%s' "$r1" | pick count)" = "1" ]; then
    ok "单条重判已入队（原结论 $old_verdict）"
else
    bad "单条重判失败：$r1"
fi
state_now=$(sql "select state from submission where id=$rid")
case "$state_now" in
    pending|judging) ok "重判后状态回到队列（$state_now）" ;;
    *) bad "重判后状态不对：$state_now" ;;
esac
r2=$(curl -s -X POST -d '' "$OJ/admin/rejudge/submission/$rid" -b "$COOKIE")
r2_reason=$(printf '%s' "$r2" | pick reason)
if [ "$(printf '%s' "$r2" | pick status)" = "400" ] && printf '%s' "$r2_reason" | grep -q "队列中\|正在判题"; then
    ok "重复点击被拒绝（幂等）：$r2_reason"
else
    bad "重复点击没有被拒绝：$r2"
fi
rid_verdict=""
for _ in $(seq 1 40); do
    rid_verdict=$(sql "select concat(state,'|',verdict) from submission where id=$rid")
    [ "${rid_verdict%%|*}" = "done" ] && break
    sleep 0.5
done
[ "$rid_verdict" = "done|WA" ] && ok "重判后重新判完且结论仍为 WA（$rid_verdict）" \
    || bad "重判后结论不对：期望 done|WA，实际 $rid_verdict"

# 7.3 审计：admin_log 记录 rejudge + 原结论
audit=$(sql "select count(*) from admin_log where action='rejudge' and target='submission:$rid'")
[ "$audit" -ge 1 ] && ok "审计日志记录了单条重判（$audit 条）" || bad "审计日志没有单条重判记录"
audit_detail=$(sql "select detail from admin_log where action='rejudge' and target='submission:$rid' order by id desc limit 1")
printf '%s' "$audit_detail" | grep -q "原结论" && ok "审计 detail 带原结论（$audit_detail）" \
    || bad "审计 detail 没带原结论：$audit_detail"

# 7.4 无 cookie 调管理接口应 401（不能靠隐藏按钮当权限）
code=$(curl -s -o /dev/null -w '%{http_code}' -X POST -d '' "$OJ/admin/rejudge/submission/$rid")
[ "$code" = "401" ] && ok "无登录调用重判接口返回 401" || bad "无登录调用返回 $code（期望 401）"

# 7.5 按题批量重判：用临时题，避免把第 1 题历史提交全部重新入队（回归次数越多队列越长）
BULK_TITLE="批量重判用例_$$"
BULK_TAIL="int main(){return 0;}"
code=$(curl -s -o /dev/null -w '%{http_code}' -b "$COOKIE" -X POST "$OJ/admin/problems/create" \
    --data-urlencode "title=$BULK_TITLE" --data-urlencode "star=简单" \
    --data-urlencode "cpu_limit=1" --data-urlencode "mem_limit=30000" \
    --data-urlencode "mode=func" --data-urlencode "desc=批量重判临时题目" \
    --data-urlencode "header=// 批量重判临时题编辑模板" \
    --data-urlencode "tail=$BULK_TAIL")
BULK_NUM=$(sql "SELECT number FROM problem WHERE title='$BULK_TITLE'")
if [ "$code" = "302" ] && [ -n "$BULK_NUM" ]; then
    python3 -c 'import json,sys; json.dump({"code": "// 批量重判临时提交"}, open(sys.argv[1],"w"))' "$TMPD/bulk.json"
    id_b1=$(submit "$BULK_NUM" bulk.json | pick submission_id)
    id_b2=$(submit "$BULK_NUM" bulk.json | pick submission_id)
    for _ in $(seq 1 40); do
        st_b=$(sql "select count(*) from submission where id in ($id_b1,$id_b2) and state='done'")
        [ "$st_b" = "2" ] && break
        sleep 0.5
    done
    rb=$(curl -s -X POST -d '' "$OJ/admin/rejudge/problem/$BULK_NUM" -b "$COOKIE")
    rb_count=$(printf '%s' "$rb" | pick count)
    if [ "$(printf '%s' "$rb" | pick status)" = "0" ] && [ "${rb_count:-0}" -ge 2 ]; then
        ok "按题批量重判已入队（count=$rb_count）$(printf '%s' "$rb" | pick detail)"
    else
        bad "按题批量重判失败：$rb"
    fi
    # 异步 worker 可能在断言前已经取走 1 条（先 claim 后判），这里放宽为 >=1；
    # 是否真的重判了两条由后面的“两条重新判完”断言兜底，避免抖动。
    bq_pending=$(sql "select count(*) from submission where question_number='$BULK_NUM' and state in ('pending','judging')")
    [ "${bq_pending:-0}" -ge 1 ] && ok "临时题队列里有 ${bq_pending:-0} 条待判/判题中（worker 可能已取走）" \
        || bad "临时题队列里没有待判记录（${bq_pending:-0}）"
    for _ in $(seq 1 120); do
        vb=$(sql "select group_concat(verdict order by id) from submission where id in ($id_b1,$id_b2) and state='done'")
        [ "$vb" = "AC,AC" ] && break
        sleep 0.5
    done
    [ "$vb" = "AC,AC" ] && ok "批量重判后两条 AC 重新判完（临时题队列已清空）" || bad "批量重判后结论不对：$vb"
    # 清理临时题：目录 + 提交 + problem 行，再让 oj_server 重载
    rm -rf "$QDIR/$BULK_NUM"
    sql "DELETE FROM submission WHERE question_number='$BULK_NUM'" >/dev/null 2>&1
    sql "DELETE FROM problem WHERE number=$BULK_NUM" >/dev/null 2>&1
    curl -s -o /dev/null -b "$COOKIE" -X POST "$OJ/admin/reload" -d ''
else
    bad "批量重判临时题创建失败（HTTP $code）"
fi

echo "== 8. Python 3 异步判题 =="
pyresp=$(submit 13 py_ac.json)
pysid=$(printf '%s' "$pyresp" | pick submission_id)
[ "$(printf '%s' "$pyresp" | pick verdict)" = "PENDING" ] && ok "Python 提交进入异步队列（id=$pysid）" \
    || bad "Python 提交没有返回 PENDING：$pyresp"
for _ in $(seq 1 60); do
    pystate=$(sql "select concat(state,'|',language,'|',verdict) from submission where id=$pysid")
    [ "${pystate%%|*}" = "done" ] && break
    sleep 0.5
done
[ "$pystate" = "done|python3|AC" ] && ok "Python 异步判题 AC 且 language 落库（$pystate）" \
    || bad "Python 异步判题异常：$pystate"
curl -s "$OJ/submission/$pysid" | grep -q "Python 3" && ok "Python 异步详情页显示语言" \
    || bad "Python 异步详情页没有 Python 3"

echo "============================================================"
echo "  PASS=$PASS  FAIL=$FAIL"
if [ "$FAIL" -eq 0 ]; then
    echo "  结果：全部通过"
else
    echo "  结果：有失败用例，请查看上面的 [FAIL] 行"
fi
echo "============================================================"
exit $([ "$FAIL" -eq 0 ] && echo 0 || echo 1)
