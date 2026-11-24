#!/bin/bash
# ============================================================
# 论坛回归（F1 只读）
#
# 覆盖点：
#   1. 首页 / 版块 / 题目讨论 / 帖子详情 200，404 边界
#   2. 空状态（无帖子的题目）、筛选（只看题解）、排序（最热）
#   3. 分页：造 21 条临时主题，页码越界夹到最后一页
#   4. 转义：标题与正文里的 <script> 必须变成实体
#   5. 导航：公开页面都有"论坛"入口，题目页有"讨论区"
#
# 用法：./test/forum_regression.sh
# 前置：oj_server 监听 8080；mysql 可用（脚本用 SQL 造/清测试帖子）
# ============================================================
set -u

cd "$(dirname "$0")/.." || exit 1

OJ="http://127.0.0.1:8080"
PASS=0
FAIL=0
TAG="__f1test_$$"

ok() { PASS=$((PASS + 1)); echo "  [PASS] $1"; }
bad() { FAIL=$((FAIL + 1)); echo "  [FAIL] $1"; }
sql() { mysql -uoj -poj123456 -D l_oj -N -B -e "$1" 2>/dev/null; }
get() { curl -s -o /tmp/forum_body.html -w "%{http_code}" "$OJ$1"; }

cleanup() {
    sql "DELETE FROM forum_reply WHERE post_id IN (SELECT id FROM forum_post WHERE title LIKE '${TAG}%');" >/dev/null 2>&1
    sql "DELETE FROM forum_post WHERE title LIKE '${TAG}%';" >/dev/null 2>&1
}
trap cleanup EXIT

echo "== 1. 页面与 404 =="
code=$(get "/forum")
[ "$code" = "200" ] && ok "GET /forum = 200" || bad "GET /forum = $code"
for name in 站务公告 提问求助 闲聊灌水; do
    grep -q "$name" /tmp/forum_body.html && ok "首页含版块「$name」" || bad "首页缺版块「$name」"
done

[ "$(get "/forum/b/help")" = "200" ] && ok "版块 help = 200" || bad "版块 help 状态码错误"
grep -q "数组越界为什么有时不报错" /tmp/forum_body.html && ok "版块列表显示帖子标题" || bad "版块列表缺帖子"

[ "$(get "/forum/b/no-such-board")" = "404" ] && ok "未知版块 = 404" || bad "未知版块未返回 404"
[ "$(get "/forum/b/HELP")" = "404" ] && ok "非法 slug（大写）= 404" || bad "非法 slug 未返回 404"
[ "$(get "/forum/q/13")" = "200" ] && ok "题目讨论 #13 = 200" || bad "题目讨论 #13 状态码错误"
grep -q "/question/13" /tmp/forum_body.html && ok "题目讨论页有「查看题目」链接" || bad "题目讨论页缺题目链接"
[ "$(get "/forum/q/9999")" = "404" ] && ok "不存在的题号 = 404" || bad "不存在的题号未返回 404"
[ "$(get "/forum/p/2")" = "200" ] && ok "帖子详情 = 200" || bad "帖子详情状态码错误"
[ "$(get "/forum/p/999999")" = "404" ] && ok "不存在的帖子 = 404" || bad "不存在的帖子未返回 404"

echo "== 2. 空状态与筛选 =="
[ "$(get "/forum/q/14")" = "200" ] && ok "无帖子的题目 = 200" || bad "无帖子的题目状态码错误"
grep -q "这道题还没有讨论" /tmp/forum_body.html && ok "无帖子题目显示空状态" || bad "无帖子题目缺空状态"

sql "INSERT INTO forum_post(board_id,question_number,kind,title,body,author_id)
     VALUES(0,'13',0,'${TAG} 讨论帖','这是**讨论**正文',1);" >/dev/null
get "/forum/q/13" >/dev/null
n=$(grep -c 'class="post-row"' /tmp/forum_body.html)
[ "$n" = "2" ] && ok "题目 #13 全部主题 = 2" || bad "题目 #13 全部主题 = $n（期望 2）"
get "/forum/q/13?kind=solution" >/dev/null
n=$(grep -c 'class="post-row"' /tmp/forum_body.html)
[ "$n" = "1" ] && ok "只看题解 = 1" || bad "只看题解 = $n（期望 1）"
grep -q "第 13 题的滑动窗口写法" /tmp/forum_body.html && ok "只看题解保留题解" || bad "只看题解缺少题解"

get "/forum/b/help?sort=hot" >/dev/null
first=$(grep -o 'class="post-title"[^>]*>[^<]*' /tmp/forum_body.html | head -1)
echo "$first" | grep -q "数组越界" && ok "最热排序把 2 回复 1 赞的帖子排第一" || bad "最热排序异常：$first"

echo "== 3. 分页 =="
values=""
sep=""
for i in $(seq 1 21); do
    values="${values}${sep}(@b,'','${TAG} 分页 ${i}','分页测试正文',1,NOW())"
    sep=","
done
sql "SET @b=(SELECT id FROM forum_board WHERE slug='chat');
     INSERT INTO forum_post(board_id,question_number,title,body,author_id,last_active_time) VALUES ${values};" >/dev/null
get "/forum/b/chat" >/dev/null
grep -q 'class="pager"' /tmp/forum_body.html && ok "版块分页出现翻页控件" || bad "版块分页缺翻页控件"
n=$(grep -c 'class="post-row"' /tmp/forum_body.html)
[ "$n" = "20" ] && ok "第 1 页 20 条" || bad "第 1 页 $n 条（期望 20）"
[ "$(get "/forum/b/chat?p=2")" = "200" ] && ok "第 2 页 = 200" || bad "第 2 页状态码错误"
n=$(grep -c 'class="post-row"' /tmp/forum_body.html)
[ "$n" = "2" ] && ok "第 2 页 2 条" || bad "第 2 页 $n 条（期望 2）"
get "/forum/b/chat?p=999" >/dev/null
grep -q 'class="pg-input"[^>]*value="2"' /tmp/forum_body.html && ok "页码越界夹到最后一页" || bad "页码越界未夹取"
get "/forum/b/chat?p=0" >/dev/null
grep -q 'class="pg-input"[^>]*value="1"' /tmp/forum_body.html && ok "页码 0 夹到第 1 页" || bad "页码 0 未夹取"

echo "== 4. 转义 =="
sql "INSERT INTO forum_post(board_id,question_number,kind,title,body,author_id)
     VALUES(0,'',0,'${TAG} <script>alert(1)</script>','<script>alert(2)</script> **加粗**',1);" >/dev/null
pid=$(sql "SELECT id FROM forum_post WHERE title LIKE '${TAG}%' AND title LIKE '%script%' LIMIT 1;")
get "/forum/p/$pid" >/dev/null
if grep -q '<script>alert' /tmp/forum_body.html; then
    bad "标题/正文出现未转义的 <script>"
else
    ok "标题/正文未出现未转义 <script>"
fi
grep -q '&lt;script>alert(2)' /tmp/forum_body.html && ok "正文 script 已转义" || bad "正文 script 未转义"
grep -q '<strong>加粗</strong>' /tmp/forum_body.html && ok "Markdown 加粗正常渲染" || bad "Markdown 加粗未渲染"

echo "== 5. 导航 =="
get "/all_questions" >/dev/null
grep -q 'href="/forum">论坛' /tmp/forum_body.html && ok "题库页有论坛入口" || bad "题库页缺论坛入口"
get "/question/13" >/dev/null
grep -q 'href="/forum/q/13">讨论区' /tmp/forum_body.html && ok "题目页有讨论区入口" || bad "题目页缺讨论区入口"
get "/login.html" >/dev/null
grep -q 'href="/forum">论坛' /tmp/forum_body.html && ok "登录页有论坛入口" || bad "登录页缺论坛入口"

echo
echo "== 小结：PASS=$PASS FAIL=$FAIL =="
[ "$FAIL" -eq 0 ] || exit 1
