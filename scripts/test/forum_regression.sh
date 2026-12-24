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
# 用法：./scripts/test/forum_regression.sh
# 前置：oj_server 监听 8080；mysql 可用；库中至少有一个账号（
#       优先用 judge 回归建的 regress01，干净库先跑 judge_regression.sh）
# ============================================================
set -u

cd "$(dirname "$0")/../.." || exit 1

OJ="http://127.0.0.1:8080"
PASS=0
FAIL=0
TAG="__f1test_$$"

ok() { PASS=$((PASS + 1)); echo "  [PASS] $1"; }
bad() { FAIL=$((FAIL + 1)); echo "  [FAIL] $1"; }
# 数据库连接参数：环境变量 / /etc/my-oj/db.env 优先，默认本机开发库
. "$(cd "$(dirname "$0")" && pwd)/db_env.sh"
sql() { mysql_oj -N -B -e "$1" 2>/dev/null; }
get() { curl -s -o /tmp/forum_body.html -w "%{http_code}" "$OJ$1"; }
get_as() { curl -s -b "$1" -o /tmp/forum_as.html -w "%{http_code}" "$OJ$2"; }
post_as() { local jar="$1" path="$2"; shift 2; curl -s -b "$jar" -o /tmp/forum_post_h.html -w "%{http_code}" "$@" "$OJ$path"; }
login() {
    rm -f "$2"
    curl -s -c "$2" -H 'Content-Type: application/json' \
        -d "{\"username\":\"$1\",\"password\":\"Test12345\"}" "$OJ/login" | grep -q '"code":0'
}

cleanup() {
    # 预置帖（标题是断言的一部分、没有 TAG 前缀，用正文标记精确删除）
    sql "DELETE FROM forum_report WHERE (target_type=1 AND target_id IN (SELECT id FROM forum_post WHERE body LIKE '%${FIXTURE_MARK:-__fixture_forum}%')) OR (target_type=2 AND target_id IN (SELECT id FROM forum_reply WHERE post_id IN (SELECT id FROM forum_post WHERE body LIKE '%${FIXTURE_MARK:-__fixture_forum}%')));" >/dev/null 2>&1
    sql "DELETE FROM forum_like WHERE target_type=1 AND target_id IN (SELECT id FROM forum_post WHERE body LIKE '%${FIXTURE_MARK:-__fixture_forum}%');" >/dev/null 2>&1
    sql "DELETE FROM forum_reply WHERE post_id IN (SELECT id FROM forum_post WHERE body LIKE '%${FIXTURE_MARK:-__fixture_forum}%');" >/dev/null 2>&1
    sql "DELETE FROM forum_post WHERE body LIKE '%${FIXTURE_MARK:-__fixture_forum}%';" >/dev/null 2>&1
    sql "DELETE FROM forum_report WHERE reporter_id IN (SELECT id FROM user WHERE username LIKE '${TAG}%');" >/dev/null 2>&1
    sql "DELETE FROM forum_report WHERE (target_type=1 AND target_id IN (SELECT id FROM forum_post WHERE title LIKE '${TAG}%')) OR (target_type=2 AND target_id IN (SELECT id FROM forum_reply WHERE post_id IN (SELECT id FROM forum_post WHERE title LIKE '${TAG}%')));" >/dev/null 2>&1
    sql "DELETE FROM forum_like WHERE user_id IN (SELECT id FROM user WHERE username LIKE '${TAG}%');" >/dev/null 2>&1
    sql "DELETE FROM forum_report WHERE reporter_id IN (SELECT id FROM user WHERE username LIKE '${TAG}%') OR (target_type=1 AND target_id IN (SELECT id FROM forum_post WHERE title LIKE '${TAG}%'));" >/dev/null 2>&1
    sql "DELETE FROM forum_reply WHERE post_id IN (SELECT id FROM forum_post WHERE title LIKE '${TAG}%');" >/dev/null 2>&1
    sql "DELETE FROM forum_post WHERE title LIKE '${TAG}%';" >/dev/null 2>&1
    sql "DELETE FROM user_identity WHERE user_id IN (SELECT id FROM user WHERE username LIKE '${TAG}%');" >/dev/null 2>&1
    sql "DELETE FROM user WHERE username LIKE '${TAG}%';" >/dev/null 2>&1
}
trap cleanup EXIT

# 预置帖需要一个真实存在的作者（作者名会 JOIN 出来，作者被删后帖子会成为孤儿）。
# 优先用 judge 回归创建的 regress01，其次任意管理员、任意用户；干净到连账号都没有时无法造，直接停。
AUTHOR_ID="$(sql "SELECT COALESCE((SELECT id FROM user WHERE username='regress01' LIMIT 1),(SELECT id FROM user WHERE role=1 ORDER BY id LIMIT 1),(SELECT id FROM user ORDER BY id LIMIT 1));")"
if [ -z "$AUTHOR_ID" ]; then
    echo "  [STOP] 需要至少一个账号作为预置帖作者（请先跑 judge_regression.sh 创建 regress01）"
    exit 1
fi
FIXTURE_MARK="__fixture_forum"

# 论坛 F1 回归原本依赖开发库里手工造的数据；这里显式、幂等地补上，
# 保证干净库/重复跑也能稳定通过（只在缺失时插入，不会覆盖已有帖子）。
# 预置帖标题是断言的一部分、不能加 TAG 前缀，因此用正文标记 FIXTURE_MARK 供 cleanup 精确清理。
echo "== 0. 预置数据（幂等） =="
# 详情页锚点 + help 版帖子 + 最热排序（2 回复 1 赞）；固定 id=2 与 /forum/p/2 对齐
sql "INSERT INTO forum_post(id,board_id,question_number,kind,title,body,author_id,status,reply_count,like_count,last_active_time)
     SELECT 2,2,'',0,'数组越界为什么有时不报错','数组越界为什么有时不报错？本地正常但提交 WA，这里是预置正文。${FIXTURE_MARK}',${AUTHOR_ID},0,2,1,NOW()
     WHERE NOT EXISTS (SELECT 1 FROM forum_post WHERE id=2);" >/dev/null
sql "INSERT INTO forum_post(board_id,question_number,kind,title,body,author_id,status,reply_count,like_count,last_active_time)
     SELECT 2,'',0,'数组越界为什么有时不报错','数组越界为什么有时不报错？本地正常但提交 WA，这里是预置正文。${FIXTURE_MARK}',${AUTHOR_ID},0,2,1,NOW()
     WHERE NOT EXISTS (SELECT 1 FROM forum_post WHERE title='数组越界为什么有时不报错' AND board_id=2);" >/dev/null
# 老库/上次跑残留的预置帖可能是旧正文：补齐搜索正文用例需要的 WA 字样并打上标记
sql "UPDATE forum_post SET body='数组越界为什么有时不报错？本地正常但提交 WA，这里是预置正文。${FIXTURE_MARK}'
     WHERE title='数组越界为什么有时不报错' AND body NOT LIKE '%${FIXTURE_MARK}%';" >/dev/null
# 题目 #13 的题解帖锚点（只看题解 / 筛选）
sql "INSERT INTO forum_post(board_id,question_number,kind,title,body,author_id,status,last_active_time)
     SELECT 0,'13',1,'第 13 题的滑动窗口写法','滑动窗口示例题解正文。${FIXTURE_MARK}',${AUTHOR_ID},0,NOW()
     WHERE NOT EXISTS (SELECT 1 FROM forum_post WHERE board_id=0 AND question_number='13' AND kind=1);" >/dev/null
# 闲聊版 1 条底帖：分页用例再动态插入 21 条
sql "INSERT INTO forum_post(board_id,question_number,kind,title,body,author_id,status,last_active_time)
     SELECT 3,'',0,'闲聊预置帖','闲聊占位。${FIXTURE_MARK}',${AUTHOR_ID},0,NOW()
     WHERE NOT EXISTS (SELECT 1 FROM forum_post WHERE board_id=3 AND title='闲聊预置帖');" >/dev/null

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

sol_base=$(sql "SELECT COUNT(*) FROM forum_post WHERE board_id=0 AND question_number='13' AND kind=1 AND status=0;")
all_base=$(sql "SELECT COUNT(*) FROM forum_post WHERE board_id=0 AND question_number='13' AND status=0;")
sql "INSERT INTO forum_post(board_id,question_number,kind,title,body,author_id)
     VALUES(0,'13',0,'${TAG} 讨论帖','这是**讨论**正文',${AUTHOR_ID});" >/dev/null
get "/forum/q/13" >/dev/null
n=$(grep -c 'class="post-row"' /tmp/forum_body.html)
[ "$n" = "$((all_base + 1))" ] && ok "题目 #13 全部主题 = $n" || bad "题目 #13 全部主题 = $n（期望 $((all_base + 1))）"
get "/forum/q/13?kind=solution" >/dev/null
n=$(grep -c 'class="post-row"' /tmp/forum_body.html)
[ "$n" = "$sol_base" ] && ok "只看题解 = $sol_base" || bad "只看题解 = $n（期望 $sol_base）"
grep -q "第 13 题的滑动窗口写法" /tmp/forum_body.html && ok "只看题解保留题解" || bad "只看题解缺少题解"

get "/forum/b/help?sort=hot" >/dev/null
first=$(grep -o 'class="post-title"[^>]*>[^<]*' /tmp/forum_body.html | head -1)
echo "$first" | grep -q "数组越界" && ok "最热排序把 2 回复 1 赞的帖子排第一" || bad "最热排序异常：$first"

echo "== 3. 分页 =="
chat_base=$(sql "SELECT COUNT(*) FROM forum_post WHERE board_id=(SELECT id FROM forum_board WHERE slug='chat') AND status=0;")
values=""
sep=""
for i in $(seq 1 21); do
    values="${values}${sep}(@b,'','${TAG} 分页 ${i}','分页测试正文',${AUTHOR_ID},NOW())"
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
page2=$((chat_base + 21 - 20))
[ "$n" = "$page2" ] && ok "第 2 页 $n 条" || bad "第 2 页 $n 条（期望 $page2）"
get "/forum/b/chat?p=999" >/dev/null
pages=$(( (chat_base + 21 + 19) / 20 ))
grep -q 'class="pg-input"[^>]*value="'"$pages"'"' /tmp/forum_body.html && ok "页码越界夹到最后一页（第 $pages 页）" || bad "页码越界未夹取"
get "/forum/b/chat?p=0" >/dev/null
grep -q 'class="pg-input"[^>]*value="1"' /tmp/forum_body.html && ok "页码 0 夹到第 1 页" || bad "页码 0 未夹取"

echo "== 4. 转义 =="
sql "INSERT INTO forum_post(board_id,question_number,kind,title,body,author_id)
     VALUES(0,'',0,'${TAG} <script>alert(1)</script>','<script>alert(2)</script> **加粗**',${AUTHOR_ID});" >/dev/null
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
grep -Eq 'href="/forum"[^>]*>论坛' /tmp/forum_body.html && ok "题库页有论坛入口" || bad "题库页缺论坛入口"
get "/question/13" >/dev/null
grep -q 'href="/forum/q/13">讨论区' /tmp/forum_body.html && ok "题目页有讨论区入口" || bad "题目页缺讨论区入口"
get "/login.html" >/dev/null
grep -Eq 'href="/forum"[^>]*>.*论坛' /tmp/forum_body.html && ok "登录页有论坛入口" || bad "登录页缺论坛入口"


echo "== 6. F2 写入门槛 =="
# 临时账号：已验证/未验证/无 AC 记录，密码哈希沿用 regress01（Test12345）
sql "INSERT INTO user(username,password_hash,role,status)
     SELECT '${TAG}_ver',password_hash,0,0 FROM user WHERE username='regress01';
     INSERT INTO user(username,password_hash,role,status)
     SELECT '${TAG}_unver',password_hash,0,0 FROM user WHERE username='regress01';
     INSERT INTO user(username,password_hash,role,status)
     SELECT '${TAG}_noac',password_hash,0,0 FROM user WHERE username='regress01';
     INSERT INTO user_identity(user_id,type,value,verified,is_primary)
     SELECT id,'email',CONCAT(username,'@oj.invalid'),1,1 FROM user WHERE username='${TAG}_ver';
     INSERT INTO user_identity(user_id,type,value,verified,is_primary)
     SELECT id,'email',CONCAT(username,'@oj.invalid'),0,1 FROM user WHERE username='${TAG}_unver';
     INSERT INTO user_identity(user_id,type,value,verified,is_primary)
     SELECT id,'email',CONCAT(username,'@oj.invalid'),1,1 FROM user WHERE username='${TAG}_noac';" >/dev/null

login admin01 /tmp/f2_admin.jar && ok "管理员登录成功" || bad "管理员登录失败"
login "${TAG}_ver" /tmp/f2_ver.jar && ok "已验证账号登录成功" || bad "已验证账号登录失败"
login "${TAG}_unver" /tmp/f2_unver.jar && ok "未验证账号登录成功" || bad "未验证账号登录失败"
login "${TAG}_noac" /tmp/f2_noac.jar && ok "无 AC 账号登录成功" || bad "无 AC 账号登录失败"

code=$(curl -s -o /dev/null -w "%{http_code}" "$OJ/forum/new?board=help")
loc=$(curl -s -o /dev/null -D - "$OJ/forum/new?board=help" | grep -i '^Location:' | tr -d '\r')
[ "$code" = "302" ] && echo "$loc" | grep -q 'login.html?next=' && ok "未登录打开发帖页跳登录并带回跳" || bad "未登录发帖页未跳转（$code）"
code=$(curl -s -o /tmp/forum_post_h.html -w "%{http_code}" --data-urlencode "board=help" --data-urlencode "number=" --data-urlencode "kind=0" --data-urlencode "title=x" --data-urlencode "body=y" "$OJ/forum/posts")
[ "$code" = "302" ] && ok "未登录发帖跳登录" || bad "未登录发帖返回 $code"

code=$(get_as /tmp/f2_unver.jar "/forum/new?board=help")
grep -q "请先验证邮箱" /tmp/forum_as.html && [ "$code" = "403" ] && ok "未验证邮箱打开发帖页 = 403" || bad "未验证邮箱发帖页异常（$code）"
code=$(post_as /tmp/f2_unver.jar "/forum/posts" --data-urlencode "board=help" --data-urlencode "number=" --data-urlencode "kind=0" --data-urlencode "title=x" --data-urlencode "body=y")
[ "$code" = "403" ] && ok "未验证邮箱发帖 = 403" || bad "未验证邮箱发帖返回 $code"

code=$(get_as /tmp/f2_noac.jar "/forum/new?board=notice")
[ "$code" = "403" ] && ok "普通用户在公告版发帖页 = 403" || bad "公告版权限返回 $code"
code=$(post_as /tmp/f2_noac.jar "/forum/posts" --data-urlencode "board=notice" --data-urlencode "number=" --data-urlencode "kind=0" --data-urlencode "title=x" --data-urlencode "body=y")
[ "$code" = "403" ] && ok "普通用户在公告版发帖 = 403" || bad "公告版发帖返回 $code"

code=$(post_as /tmp/f2_noac.jar "/forum/posts" --data-urlencode "board=" --data-urlencode "number=13" --data-urlencode "kind=1" --data-urlencode "title=x" --data-urlencode "body=y")
[ "$code" = "403" ] && grep -q "发题解需要先通过这道题" /tmp/forum_post_h.html && ok "无 AC 发题解 = 403" || bad "无 AC 发题解返回 $code"
code=$(get_as /tmp/f2_noac.jar "/forum/p/2/edit")
[ "$code" = "403" ] && ok "编辑别人的主题 = 403" || bad "越权编辑返回 $code"
code=$(get_as /tmp/f2_noac.jar "/forum/p/999999/edit")
[ "$code" = "404" ] && ok "编辑不存在的主题 = 404" || bad "不存在主题编辑返回 $code"

echo "== 7. 发帖 / 编辑 / 删除 =="
code=$(get_as /tmp/f2_ver.jar "/forum/new?board=help")
[ "$code" = "200" ] && grep -q "发布主题" /tmp/forum_as.html && ok "登录后发帖页 = 200" || bad "发帖页异常（$code）"

code=$(post_as /tmp/f2_ver.jar "/forum/posts" --data-urlencode "board=help" --data-urlencode "number=" --data-urlencode "kind=0" \
    --data-urlencode "title=${TAG} F2 测试主题" --data-urlencode "body=正文 **加粗** 与 \`code\`")
loc=$(grep -i '^Location:' /tmp/forum_post_h.html 2>/dev/null)
pid=$(sql "SELECT id FROM forum_post WHERE title='${TAG} F2 测试主题' LIMIT 1;")
if [ "$code" = "302" ] && [ -n "$pid" ]; then
    ok "发帖成功并 302 到详情"
else
    bad "发帖失败（$code, pid=$pid）"
fi
code=$(get_as /tmp/f2_ver.jar "/forum/p/$pid")
grep -q '<strong>加粗</strong>' /tmp/forum_as.html && ok "帖子正文 Markdown 渲染" || bad "帖子正文 Markdown 未渲染"
grep -q 'class="md">{' /tmp/forum_as.html && bad "帖子正文渲染多出一个 { 字符" || ok "帖子正文无多余 {"
grep -q "写回复" /tmp/forum_as.html && ok "作者看到回复框" || bad "作者看不到回复框"
grep -q "/forum/p/$pid/edit" /tmp/forum_as.html && ok "作者看到编辑入口" || bad "作者看不到编辑入口"

code=$(post_as /tmp/f2_ver.jar "/forum/posts" --data-urlencode "board=help" --data-urlencode "number=" --data-urlencode "kind=0" \
    --data-urlencode "title=   " --data-urlencode "body=正文")
[ "$code" = "400" ] && grep -q "标题不能为空" /tmp/forum_post_h.html && ok "空白标题 = 400" || bad "空白标题返回 $code"
code=$(post_as /tmp/f2_ver.jar "/forum/posts" --data-urlencode "board=help" --data-urlencode "number=" --data-urlencode "kind=0" \
    --data-urlencode "title=x" --data-urlencode "body=   ")
[ "$code" = "400" ] && grep -q "正文不能为空" /tmp/forum_post_h.html && ok "空白正文 = 400" || bad "空白正文返回 $code"
long_title=$(python3 - <<'EOF'
print("标" * 121)
EOF
)
code=$(post_as /tmp/f2_ver.jar "/forum/posts" --data-urlencode "board=help" --data-urlencode "number=" --data-urlencode "kind=0" \
    --data-urlencode "title=$long_title" --data-urlencode "body=y")
[ "$code" = "400" ] && grep -q "120" /tmp/forum_post_h.html && ok "超长标题 = 400" || bad "超长标题返回 $code"
long_body=$(python3 - <<'EOF'
print("a" * 20001)
EOF
)
code=$(post_as /tmp/f2_ver.jar "/forum/posts" --data-urlencode "board=help" --data-urlencode "number=" --data-urlencode "kind=0" \
    --data-urlencode "title=x" --data-urlencode "body=$long_body")
[ "$code" = "400" ] && grep -q "20000" /tmp/forum_post_h.html && ok "超长正文 = 400" || bad "超长正文返回 $code"

# 频率：同一账号 60 秒内第二帖
code=$(post_as /tmp/f2_ver.jar "/forum/posts" --data-urlencode "board=help" --data-urlencode "number=" --data-urlencode "kind=0" \
    --data-urlencode "title=${TAG} 第二帖" --data-urlencode "body=y")
[ "$code" = "429" ] && grep -q "发帖太频繁" /tmp/forum_post_h.html && ok "60 秒内连发两帖 = 429" || bad "发帖限流返回 $code"

code=$(get_as /tmp/f2_ver.jar "/forum/p/$pid/edit")
[ "$code" = "200" ] && grep -q "保存修改" /tmp/forum_as.html && ok "编辑页 = 200" || bad "编辑页异常（$code）"
code=$(post_as /tmp/f2_ver.jar "/forum/p/$pid/edit" --data-urlencode "title=${TAG} F2 测试主题（改）" --data-urlencode "body=编辑后的正文")
[ "$code" = "302" ] && ok "编辑保存 = 302" || bad "编辑保存返回 $code"
get_as /tmp/f2_ver.jar "/forum/p/$pid" >/dev/null
grep -q "${TAG} F2 测试主题（改）" /tmp/forum_as.html && ok "详情显示新标题" || bad "详情未更新标题"

code=$(post_as /tmp/f2_ver.jar "/forum/p/$pid/delete" --data-urlencode "confirm=1")
[ "$code" = "302" ] && ok "删除主题 = 302" || bad "删除主题返回 $code"
[ "$(get "/forum/p/$pid")" = "404" ] && ok "删除后游客访问 = 404" || bad "删除后游客仍可访问"
code=$(get_as /tmp/f2_ver.jar "/forum/p/$pid")
[ "$code" = "200" ] && grep -q "已被删除" /tmp/forum_as.html && ok "作者看到已删除提示" || bad "作者看不到已删除提示（$code）"
get "/forum/b/help" >/dev/null
grep -q "${TAG} F2 测试主题" /tmp/forum_body.html && bad "已删除主题仍在列表" || ok "已删除主题不在列表"

echo "== 8. 回复 =="
ver_id=$(sql "SELECT id FROM user WHERE username='${TAG}_ver' LIMIT 1;")
sql "INSERT INTO forum_post(board_id,question_number,kind,title,body,author_id)
     SELECT id,'',0,'${TAG} 回复测试','正文',${ver_id} FROM forum_board WHERE slug='help' LIMIT 1;" >/dev/null
rpid=$(sql "SELECT id FROM forum_post WHERE title='${TAG} 回复测试' LIMIT 1;")
code=$(post_as /tmp/f2_ver.jar "/forum/p/$rpid/replies" --data-urlencode "body=第一条**回复**")
[ "$code" = "302" ] && ok "回复成功 = 302" || bad "回复返回 $code"
get_as /tmp/f2_ver.jar "/forum/p/$rpid" >/dev/null
grep -q '<strong>回复</strong>' /tmp/forum_as.html && ok "回复 Markdown 渲染" || bad "回复未渲染"
grep -q 'reply-body md">{' /tmp/forum_as.html && bad "回复正文渲染多出一个 { 字符" || ok "回复正文无多余 {"
grep -q "写回复" /tmp/forum_as.html && ok "回复后仍显示回复框" || bad "回复后回复框消失"

code=$(post_as /tmp/f2_ver.jar "/forum/p/$rpid/replies" --data-urlencode "body=第二条回复")
[ "$code" = "429" ] && grep -q "回复太频繁" /tmp/forum_post_h.html && ok "20 秒内连发两条回复 = 429" || bad "回复限流返回 $code"
grep -q "第二条回复" /tmp/forum_post_h.html && ok "限流后保留回复草稿" || bad "限流后草稿丢失"
code=$(post_as /tmp/f2_ver.jar "/forum/p/$rpid/replies" --data-urlencode "body=   ")
[ "$code" = "400" ] && ok "空白回复 = 400" || bad "空白回复返回 $code"
long_reply=$(python3 - <<'EOF'
print("b" * 10001)
EOF
)
code=$(post_as /tmp/f2_ver.jar "/forum/p/$rpid/replies" --data-urlencode "body=$long_reply")
[ "$code" = "400" ] && ok "超长回复 = 400" || bad "超长回复返回 $code"

code=$(post_as /tmp/f2_ver.jar "/forum/p/$rpid/delete" --data-urlencode "confirm=1")
id=$(sql "SELECT id FROM forum_post WHERE title='${TAG} 回复测试' LIMIT 1;")
code=$(post_as /tmp/f2_ver.jar "/forum/p/$id/replies" --data-urlencode "body=x")
[ "$code" = "404" ] && ok "已删除主题不能回复 = 404" || bad "已删除主题回复返回 $code"

rid=$(sql "SELECT id FROM forum_reply WHERE post_id=$rpid ORDER BY id LIMIT 1;")
code=$(post_as /tmp/f2_ver.jar "/forum/r/$rid/delete" --data-urlencode "confirm=1")
[ "$code" = "302" ] && ok "删除回复 = 302" || bad "删除回复返回 $code"
code=$(post_as /tmp/f2_ver.jar "/forum/r/$rid/delete" --data-urlencode "confirm=1")
[ "$code" = "302" ] && ok "重复删除回复仍是 302" || bad "重复删除回复返回 $code"
rc=$(sql "SELECT reply_count FROM forum_post WHERE id=$rpid;")
[ "$rc" = "0" ] && ok "重复删除不会把回复数减成负数" || bad "回复数为 $rc"

echo "== 9. 预览 / 管理员 / 封禁 =="
code=$(curl -s -o /tmp/prev.json -w "%{http_code}" -H 'Content-Type: application/json' -d '{"text":"x"}' "$OJ/forum/preview")
[ "$code" = "401" ] && ok "未登录预览 = 401" || bad "未登录预览返回 $code"
code=$(curl -s -b /tmp/f2_ver.jar -o /tmp/prev.json -w "%{http_code}" -H 'Content-Type: application/json' \
    -d '{"text":"**粗体** <script>alert(1)</script> [x](javascript:alert(2))"}' "$OJ/forum/preview")
grep -q '<strong>粗体</strong>' /tmp/prev.json && ! grep -q '<script>alert' /tmp/prev.json && ok "预览 Markdown 且转义 script" || bad "预览渲染异常"
grep -q 'javascript:' /tmp/prev.json && ! grep -q 'href="javascript' /tmp/prev.json && ok "预览拒绝 javascript 链接" || bad "预览的 javascript 链接未处理"

# 管理员编辑他人主题（用 regress01 的临时帖）
sql "INSERT INTO forum_post(board_id,question_number,kind,title,body,author_id)
     SELECT id,'',0,'${TAG} 管理员编辑','正文',(SELECT id FROM user WHERE username='regress01') FROM forum_board WHERE slug='chat' LIMIT 1;" >/dev/null
apid=$(sql "SELECT id FROM forum_post WHERE title='${TAG} 管理员编辑' LIMIT 1;")
code=$(get_as /tmp/f2_admin.jar "/forum/p/$apid/edit")
[ "$code" = "200" ] && ok "管理员可编辑他人主题" || bad "管理员编辑页返回 $code"
code=$(post_as /tmp/f2_admin.jar "/forum/p/$apid/edit" --data-urlencode "title=${TAG} 管理员编辑（改）" --data-urlencode "body=管理员改过")
[ "$code" = "302" ] && ok "管理员保存他人主题 = 302" || bad "管理员保存返回 $code"

# 封禁后旧 Cookie 发帖
bid=$(sql "SELECT id FROM user WHERE username='${TAG}_ver' LIMIT 1;")
code=$(post_as /tmp/f2_admin.jar "/admin/users/$bid/status" --data-urlencode "status=1")
[ "$code" = "302" ] && ok "管理员封禁测试账号" || bad "封禁返回 $code"
code=$(post_as /tmp/f2_ver.jar "/forum/posts" --data-urlencode "board=help" --data-urlencode "number=" --data-urlencode "kind=0" \
    --data-urlencode "title=x" --data-urlencode "body=y")
[ "$code" = "403" ] && grep -q "账号已被封禁" /tmp/forum_post_h.html && ok "封禁用户发帖 = 403" || bad "封禁用户发帖返回 $code"

echo "== 10. F3 点赞 / 采纳 / 我的主题 =="
for u in _a _b _unver _ban; do
    sql "INSERT INTO user(username,password_hash,role,status) SELECT '${TAG}${u}',password_hash,0,0 FROM user WHERE username='regress01';" >/dev/null
done
sql "INSERT INTO user_identity(user_id,type,value,verified,is_primary)
     SELECT id,'email',CONCAT(username,'@oj.invalid'),1,1 FROM user WHERE username IN ('${TAG}_a','${TAG}_b','${TAG}_ban');" >/dev/null
sql "INSERT INTO user_identity(user_id,type,value,verified,is_primary)
     SELECT id,'email',CONCAT(username,'@oj.invalid'),0,1 FROM user WHERE username='${TAG}_unver';" >/dev/null
login "${TAG}_a" /tmp/f3_a.jar && ok "F3 作者登录成功" || bad "F3 作者登录失败"
login "${TAG}_b" /tmp/f3_b.jar && ok "F3 读者登录成功" || bad "F3 读者登录失败"
login "${TAG}_unver" /tmp/f3_unver.jar && ok "F3 未验证账号登录成功" || bad "F3 未验证登录失败"
login "${TAG}_ban" /tmp/f3_ban.jar && ok "F3 封禁账号登录成功" || bad "F3 封禁账号登录失败"
sql "UPDATE user SET status=1 WHERE username='${TAG}_ban';" >/dev/null

code=$(post_as /tmp/f3_a.jar "/forum/posts" --data-urlencode "board=help" --data-urlencode "number=" \
    --data-urlencode "kind=0" --data-urlencode "title=${TAG} F3 采纳测试" --data-urlencode "body=正文")
lpid=$(sql "SELECT id FROM forum_post WHERE title='${TAG} F3 采纳测试' LIMIT 1;")
[ "$code" = "302" ] && [ -n "$lpid" ] && ok "F3 创建讨论帖" || bad "F3 创建讨论帖失败（$code）"
code=$(post_as /tmp/f3_a.jar "/forum/p/$lpid/replies" --data-urlencode "body=作者补充")
rid_a=$(sql "SELECT id FROM forum_reply WHERE post_id=$lpid AND author_id=(SELECT id FROM user WHERE username='${TAG}_a') LIMIT 1;")
code2=$(post_as /tmp/f3_b.jar "/forum/p/$lpid/replies" --data-urlencode "body=读者答案")
rid_b=$(sql "SELECT id FROM forum_reply WHERE post_id=$lpid AND author_id=(SELECT id FROM user WHERE username='${TAG}_b') LIMIT 1;")
[ "$code" = "302" ] && [ "$code2" = "302" ] && ok "F3 两条回复写入" || bad "F3 回复失败（$code/$code2）"

base=$(sql "SELECT like_count FROM forum_post WHERE id=$lpid;")
code=$(post_as /tmp/f3_b.jar "/forum/p/$lpid/like" -d "confirm=1")
now=$(sql "SELECT like_count FROM forum_post WHERE id=$lpid;")
[ "$code" = "200" ] && grep -q '"liked":true' /tmp/forum_post_h.html && [ "$now" = "$((base + 1))" ] && ok "点赞主题计数 +1" || bad "点赞主题异常（$code $now）"
code=$(post_as /tmp/f3_b.jar "/forum/p/$lpid/like" -d "confirm=1")
now=$(sql "SELECT like_count FROM forum_post WHERE id=$lpid;")
[ "$code" = "200" ] && grep -q '"liked":false' /tmp/forum_post_h.html && [ "$now" = "$base" ] && ok "再次点赞取消且计数还原" || bad "取消点赞异常（$code $now）"
code=$(post_as /tmp/f3_a.jar "/forum/p/$lpid/like" -d "confirm=1")
[ "$code" = "200" ] && grep -q '"liked":true' /tmp/forum_post_h.html && ok "允许给自己的主题点赞" || bad "自赞返回 $code"
code=$(post_as /tmp/f3_b.jar "/forum/r/$rid_b/like" -d "confirm=1")
rnow=$(sql "SELECT like_count FROM forum_reply WHERE id=$rid_b;")
[ "$code" = "200" ] && grep -q '"liked":true' /tmp/forum_post_h.html && [ "$rnow" = "1" ] && ok "点赞回复计数 +1" || bad "点赞回复异常（$code $rnow）"
code=$(curl -s -o /tmp/like_anon.json -w "%{http_code}" -d "confirm=1" "$OJ/forum/p/$lpid/like")
[ "$code" = "401" ] && grep -q '"status":-1' /tmp/like_anon.json && ok "未登录点赞 = 401" || bad "未登录点赞返回 $code"
code=$(post_as /tmp/f3_unver.jar "/forum/p/$lpid/like" -d "confirm=1")
[ "$code" = "403" ] && ok "未验证邮箱点赞 = 403" || bad "未验证点赞返回 $code"
code=$(post_as /tmp/f3_ban.jar "/forum/p/$lpid/like" -d "confirm=1")
[ "$code" = "403" ] && ok "封禁账号点赞 = 403" || bad "封禁点赞返回 $code"
code=$(post_as /tmp/f3_b.jar "/forum/p/999999/like" -d "confirm=1")
[ "$code" = "404" ] && ok "点赞不存在的主题 = 404" || bad "不存在主题点赞返回 $code"

code=$(post_as /tmp/f3_b.jar "/forum/p/$lpid/accept" --data-urlencode "reply_id=$rid_b")
[ "$code" = "403" ] && ok "非楼主采纳 = 403" || bad "非楼主采纳返回 $code"
code=$(post_as /tmp/f3_a.jar "/forum/p/$lpid/accept" --data-urlencode "reply_id=$rid_b")
acc=$(sql "SELECT accepted_reply_id FROM forum_post WHERE id=$lpid;")
[ "$code" = "302" ] && [ "$acc" = "$rid_b" ] && ok "楼主采纳回复 = 302" || bad "采纳失败（$code acc=$acc）"
code=$(get_as /tmp/f3_a.jar "/forum/p/$lpid")
grep -q "已采纳" /tmp/forum_as.html && grep -q "改为采纳" /tmp/forum_as.html && ok "详情显示已采纳并可改选" || bad "采纳状态未渲染（$code）"
code=$(post_as /tmp/f3_a.jar "/forum/p/$lpid/accept" --data-urlencode "reply_id=$rid_a")
acc=$(sql "SELECT accepted_reply_id FROM forum_post WHERE id=$lpid;")
[ "$code" = "302" ] && [ "$acc" = "$rid_a" ] && ok "可改选另一条回复" || bad "改选失败（$code acc=$acc）"
code=$(post_as /tmp/f3_a.jar "/forum/p/$lpid/accept" --data-urlencode "reply_id=999999")
[ "$code" = "400" ] && ok "采纳不存在的回复 = 400" || bad "不存在回复返回 $code"

sql "INSERT INTO forum_post(board_id,question_number,kind,title,body,author_id)
     SELECT id,'',0,'${TAG} F3 另一帖','正文',(SELECT id FROM user WHERE username='${TAG}_a') FROM forum_board WHERE slug='chat' LIMIT 1;" >/dev/null
opid=$(sql "SELECT id FROM forum_post WHERE title='${TAG} F3 另一帖' LIMIT 1;")
code=$(post_as /tmp/f3_a.jar "/forum/p/$opid/accept" --data-urlencode "reply_id=$rid_b")
[ "$code" = "400" ] && ok "采纳不属于本主题的回复 = 400" || bad "跨帖采纳返回 $code"
sql "INSERT INTO forum_post(board_id,question_number,kind,title,body,author_id)
     SELECT 0,'13',1,'${TAG} F3 题解帖','正文',(SELECT id FROM user WHERE username='${TAG}_a');" >/dev/null
spid=$(sql "SELECT id FROM forum_post WHERE title='${TAG} F3 题解帖' LIMIT 1;")
sql "INSERT INTO forum_reply(post_id,author_id,body) SELECT $spid,id,'题解回复' FROM user WHERE username='${TAG}_b';" >/dev/null
srid=$(sql "SELECT id FROM forum_reply WHERE post_id=$spid LIMIT 1;")
code=$(post_as /tmp/f3_a.jar "/forum/p/$spid/accept" --data-urlencode "reply_id=$srid")
[ "$code" = "400" ] && ok "题解帖不能采纳 = 400" || bad "题解帖采纳返回 $code"

sql "INSERT INTO forum_post(board_id,question_number,kind,title,body,author_id,status)
     SELECT id,'',0,'${TAG} F3 隐藏帖','正文',(SELECT id FROM user WHERE username='${TAG}_a'),1 FROM forum_board WHERE slug='chat' LIMIT 1;" >/dev/null
hpid=$(sql "SELECT id FROM forum_post WHERE title='${TAG} F3 隐藏帖' LIMIT 1;")
code=$(post_as /tmp/f3_b.jar "/forum/p/$hpid/like" -d "confirm=1")
[ "$code" = "404" ] && ok "不能给已隐藏主题点赞 = 404" || bad "隐藏主题点赞返回 $code"

code=$(get_as /tmp/f3_a.jar "/forum/mine?tab=posts")
grep -q "${TAG} F3 采纳测试" /tmp/forum_as.html && ok "我的主题列出自己发的帖" || bad "我的主题未列出发帖（$code）"
code=$(get_as /tmp/f3_a.jar "/forum/mine?tab=replies")
grep -q "作者补充" /tmp/forum_as.html && ok "我的回复列出自己的回复" || bad "我的回复未列出（$code）"
code=$(get_as /tmp/f3_b.jar "/forum/mine?tab=posts")
grep -q "${TAG} F3 采纳测试" /tmp/forum_as.html && bad "别人的主题出现在我的列表" || ok "我的列表不混入他人主题"
code=$(curl -s -o /dev/null -w "%{http_code}" "$OJ/forum/mine?tab=posts")
[ "$code" = "302" ] && ok "未登录访问我的主题跳登录" || bad "未登录我的主题返回 $code"


echo "== 11. F4 搜索 / 举报 / 管理端 =="

# --- 搜索 ---
# 用 fixture 的完整标题搜索，避免真实论坛内容命中通用的“数组”关键词。
search_q=$(python3 -c 'import urllib.parse; print(urllib.parse.quote("数组越界为什么有时不报错"))')
code=$(get "/forum/search?q=$search_q")
[ "$code" = "200" ] && ok "搜索中文关键词 = 200" || bad "搜索返回 $code"
grep -q "数组越界为什么有时不报错" /tmp/forum_body.html && ok "搜索命中标题" || bad "搜索没有命中标题"
grep -q "共 1 个主题" /tmp/forum_body.html && ok "搜索结果显示总数" || bad "搜索结果总数不对"
code=$(get "/forum/search?q=WA")
grep -q "数组越界" /tmp/forum_body.html && ok "搜索覆盖正文" || bad "搜索没有覆盖正文"
code=$(get "/forum/search?q=%25")
[ "$code" = "200" ] && grep -q "没有找到相关主题" /tmp/forum_body.html && ok "LIKE 通配符按字面处理" || bad "LIKE 通配符未被转义"
code=$(get "/forum/search?q=")
[ "$code" = "200" ] && grep -q "输入关键词开始搜索" /tmp/forum_body.html && ok "空关键词显示提示" || bad "空关键词页面异常"
longq=$(python3 -c "print('a'*120)")
code=$(get "/forum/search?q=$longq")
[ "$code" = "400" ] && ok "超长关键词 = 400" || bad "超长关键词返回 $code"
code=$(get "/forum/search?q=%3Cscript%3Ealert(1)%3C/script%3E")
[ "$code" = "200" ] && ! grep -q "<script>alert(1)</script>" /tmp/forum_body.html && ok "搜索回显转义" || bad "搜索回显未转义"

# --- 举报准备 ---
for u in f4a f4b f4un f4ban; do
    sql "INSERT INTO user(username,password_hash,role,status)
         SELECT '${TAG}_$u', password_hash, 0, 0 FROM user WHERE username='regress01' LIMIT 1;" >/dev/null
done
sql "INSERT INTO user_identity(user_id,type,value,verified,is_primary)
     SELECT id,'email',CONCAT(username,'@oj.invalid'),1,1 FROM user WHERE username IN
     ('${TAG}_f4a','${TAG}_f4b','${TAG}_f4ban');" >/dev/null
sql "INSERT INTO user_identity(user_id,type,value,verified,is_primary)
     SELECT id,'email',CONCAT(username,'@oj.invalid'),0,1 FROM user WHERE username='${TAG}_f4un';" >/dev/null
login "${TAG}_f4a" /tmp/f4_a.jar && ok "F4 作者登录成功" || bad "F4 作者登录失败"
login "${TAG}_f4b" /tmp/f4_b.jar && ok "F4 举报人登录成功" || bad "F4 举报人登录失败"
login "${TAG}_f4un" /tmp/f4_un.jar && ok "F4 未验证账号登录成功" || bad "F4 未验证账号登录失败"
login "${TAG}_f4ban" /tmp/f4_ban.jar && ok "F4 封禁账号登录成功" || bad "F4 封禁账号登录失败"
sql "UPDATE user SET status=1 WHERE username='${TAG}_f4ban';" >/dev/null

code=$(post_as /tmp/f4_a.jar "/forum/posts" --data-urlencode "board=help" --data-urlencode "number="     --data-urlencode "kind=0" --data-urlencode "title=${TAG} 举报测试帖" --data-urlencode "body=用于测试举报的内容")
f4pid=$(sql "SELECT id FROM forum_post WHERE title='${TAG} 举报测试帖' LIMIT 1;")
[ "$code" = "302" ] && [ -n "$f4pid" ] && ok "F4 创建测试主题" || bad "F4 创建测试主题失败"

code=$(post_as /tmp/f4_b.jar "/forum/p/$f4pid/report" --data-urlencode "reason=与版块主题无关")
[ "$code" = "302" ] && ok "举报主题 = 302" || bad "举报主题返回 $code"
get "/forum/p/$f4pid?reported=1" >/dev/null
grep -q "举报已提交" /tmp/forum_body.html && ok "举报成功提示可见" || bad "举报成功提示缺失"
n=$(sql "SELECT COUNT(*) FROM forum_report WHERE target_type=1 AND target_id=$f4pid;")
[ "$n" = "1" ] && ok "举报写入数据库" || bad "举报未写入数据库（$n）"

code=$(post_as /tmp/f4_b.jar "/forum/p/$f4pid/report" --data-urlencode "reason=再举报一次")
[ "$code" = "409" ] && grep -q "已经举报过这条内容" /tmp/forum_post_h.html && ok "重复举报 = 409" || bad "重复举报返回 $code"
code=$(post_as /tmp/f4_a.jar "/forum/p/$f4pid/report" --data-urlencode "reason=举报自己")
[ "$code" = "400" ] && grep -q "不能举报自己的内容" /tmp/forum_post_h.html && ok "举报自己 = 400" || bad "举报自己返回 $code"
code=$(post_as /tmp/f4_b.jar "/forum/p/$f4pid/report" --data-urlencode "reason=")
[ "$code" = "400" ] && ok "空举报理由 = 400" || bad "空举报理由返回 $code"
longr=$(python3 -c "print('长'*90)")
code=$(post_as /tmp/f4_b.jar "/forum/p/$f4pid/report" --data-urlencode "reason=$longr")
[ "$code" = "400" ] && ok "超长举报理由 = 400" || bad "超长举报理由返回 $code"
code=$(post_as /tmp/f4_un.jar "/forum/p/$f4pid/report" --data-urlencode "reason=x")
[ "$code" = "403" ] && ok "未验证邮箱举报 = 403" || bad "未验证举报返回 $code"
code=$(post_as /tmp/f4_ban.jar "/forum/p/$f4pid/report" --data-urlencode "reason=x")
[ "$code" = "403" ] && ok "封禁账号举报 = 403" || bad "封禁举报返回 $code"
code=$(curl -s -o /dev/null -w "%{http_code}" -X POST -d "reason=x" "$OJ/forum/p/$f4pid/report")
[ "$code" = "302" ] && ok "未登录举报跳登录" || bad "未登录举报返回 $code"
code=$(post_as /tmp/f4_b.jar "/forum/p/999999/report" --data-urlencode "reason=x")
[ "$code" = "404" ] && ok "举报不存在的主题 = 404" || bad "举报不存在主题返回 $code"

code=$(post_as /tmp/f4_a.jar "/forum/p/$f4pid/replies" --data-urlencode "body=${TAG} 回复内容")
f4rid=$(sql "SELECT id FROM forum_reply WHERE post_id=$f4pid LIMIT 1;")
[ "$code" = "302" ] && [ -n "$f4rid" ] && ok "F4 创建回复" || bad "F4 创建回复失败"
code=$(post_as /tmp/f4_b.jar "/forum/r/$f4rid/report" --data-urlencode "reason=回复不当")
[ "$code" = "302" ] && ok "举报回复 = 302" || bad "举报回复返回 $code"
n=$(sql "SELECT COUNT(*) FROM forum_report WHERE target_type=2 AND target_id=$f4rid;")
[ "$n" = "1" ] && ok "回复举报写入数据库" || bad "回复举报未写入数据库"
sql "UPDATE forum_post SET status=1 WHERE id=$f4pid;" >/dev/null
code=$(post_as /tmp/f4_b.jar "/forum/p/$f4pid/report" --data-urlencode "reason=x")
[ "$code" = "404" ] && ok "隐藏主题不能举报 = 404" || bad "隐藏主题举报返回 $code"
sql "UPDATE forum_post SET status=0 WHERE id=$f4pid;" >/dev/null

# --- 管理端 ---
login admin01 /tmp/f4_admin.jar && ok "F4 管理员登录成功" || bad "F4 管理员登录失败"
code=$(get "/admin/forum")
[ "$code" = "401" ] && ok "未登录管理端 = 401" || bad "未登录管理端返回 $code"
code=$(get_as /tmp/f4_b.jar "/admin/forum")
[ "$code" = "403" ] && ok "普通用户访问管理端 = 403" || bad "普通用户管理端返回 $code"
code=$(get_as /tmp/f4_admin.jar "/admin/forum")
[ "$code" = "200" ] && grep -q "${TAG} 举报测试帖" /tmp/forum_as.html && ok "管理员可见主题列表" || bad "管理端主题列表异常"
code=$(get_as /tmp/f4_admin.jar "/admin/forum/reports")
[ "$code" = "200" ] && grep -q "与版块主题无关" /tmp/forum_as.html && ok "举报队列显示举报" || bad "举报队列异常"

code=$(post_as /tmp/f4_b.jar "/admin/forum/p/$f4pid/hide" -d "confirm=1")
[ "$code" = "403" ] && ok "普通用户不能隐藏主题" || bad "普通用户隐藏返回 $code"
code=$(post_as /tmp/f4_admin.jar "/admin/forum/p/$f4pid/hide" -d "confirm=1")
[ "$code" = "302" ] && ok "管理员隐藏主题 = 302" || bad "隐藏主题返回 $code"
[ "$(get "/forum/p/$f4pid")" = "404" ] && ok "隐藏后游客 404" || bad "隐藏后游客未 404"
get_as /tmp/f4_admin.jar "/admin/forum?status=1" >/dev/null
grep -q "已隐藏" /tmp/forum_as.html && ok "管理端按状态筛选到已隐藏" || bad "管理端隐藏筛选异常"
code=$(post_as /tmp/f4_admin.jar "/admin/forum/p/$f4pid/restore" -d "confirm=1")
[ "$code" = "302" ] && [ "$(get "/forum/p/$f4pid")" = "200" ] && ok "恢复主题后游客可见" || bad "恢复主题失败"

code=$(post_as /tmp/f4_admin.jar "/admin/forum/p/$f4pid/pin" -d "confirm=1")
n=$(sql "SELECT is_pinned FROM forum_post WHERE id=$f4pid;")
[ "$code" = "302" ] && [ "$n" = "1" ] && ok "置顶生效" || bad "置顶失败（pinned=$n）"
post_as /tmp/f4_admin.jar "/admin/forum/p/$f4pid/unpin" -d "confirm=1" >/dev/null
n=$(sql "SELECT is_pinned FROM forum_post WHERE id=$f4pid;")
[ "$n" = "0" ] && ok "取消置顶生效" || bad "取消置顶失败"
code=$(post_as /tmp/f4_admin.jar "/admin/forum/p/$f4pid/feature" -d "confirm=1")
n=$(sql "SELECT is_featured FROM forum_post WHERE id=$f4pid;")
[ "$code" = "302" ] && [ "$n" = "1" ] && ok "设为精华生效" || bad "精华失败"
post_as /tmp/f4_admin.jar "/admin/forum/p/$f4pid/unfeature" -d "confirm=1" >/dev/null
n=$(sql "SELECT is_featured FROM forum_post WHERE id=$f4pid;")
[ "$n" = "0" ] && ok "取消精华生效" || bad "取消精华失败"

before=$(sql "SELECT reply_count FROM forum_post WHERE id=$f4pid;")
code=$(post_as /tmp/f4_admin.jar "/admin/forum/r/$f4rid/hide" -d "confirm=1")
after=$(sql "SELECT reply_count FROM forum_post WHERE id=$f4pid;")
[ "$code" = "302" ] && [ "$after" = "$((before - 1))" ] && ok "隐藏回复并递减计数" || bad "隐藏回复计数异常（$before→$after）"
post_as /tmp/f4_admin.jar "/admin/forum/r/$f4rid/restore" -d "confirm=1" >/dev/null
after=$(sql "SELECT reply_count FROM forum_post WHERE id=$f4pid;")
[ "$after" = "$before" ] && ok "恢复回复并还原计数" || bad "恢复回复计数异常（$after）"

f4report=$(sql "SELECT id FROM forum_report WHERE target_type=1 AND target_id=$f4pid AND status=0 LIMIT 1;")
code=$(post_as /tmp/f4_admin.jar "/admin/forum/reports/$f4report/resolve" --data-urlencode "note=已核实")
st=$(sql "SELECT status FROM forum_report WHERE id=$f4report;")
[ "$code" = "302" ] && [ "$st" = "1" ] && ok "处理举报 = 302 且状态为已处理" || bad "处理举报失败（$st）"
audit=$(sql "SELECT COUNT(*) FROM admin_log WHERE action='forum_report_resolve' AND target='report:$f4report';")
[ "$audit" = "1" ] && ok "处理举报写入审计" || bad "处理举报审计缺失"
f4report2=$(sql "SELECT id FROM forum_report WHERE target_type=2 AND target_id=$f4rid AND status=0 LIMIT 1;")
code=$(post_as /tmp/f4_admin.jar "/admin/forum/reports/$f4report2/dismiss" -d "confirm=1")
st=$(sql "SELECT status FROM forum_report WHERE id=$f4report2;")
[ "$code" = "302" ] && [ "$st" = "2" ] && ok "驳回举报 = 302 且状态为已驳回" || bad "驳回举报失败（$st）"
audit=$(sql "SELECT COUNT(*) FROM admin_log WHERE action='forum_post_hide' AND target='post:$f4pid';")
[ "$audit" = "1" ] && ok "隐藏主题写入审计" || bad "隐藏主题审计缺失"
get_as /tmp/f4_admin.jar "/admin/logs" >/dev/null
grep -q "forum_post_hide" /tmp/forum_as.html && ok "日志动作筛选包含论坛动作" || bad "日志动作筛选缺论坛动作"

echo
echo "== 小结：PASS=$PASS FAIL=$FAIL =="
[ "$FAIL" -eq 0 ] || exit 1
