#!/bin/bash
# ============================================================
# 管理端回归脚本（P1：鉴权地基）
#
# 覆盖点：
#   1. 身份矩阵：未登录 / 普通用户 / 管理员 × 管理路由（401 / 403 / 200）
#   2. 公开路由不受影响：/question/1 匿名可看；POST /judge/1 匿名仍 401
#   3. 角色现查库：把管理员降权后，**同一个 token** 立刻 403（不用等过期、不用重启）
#   4. 页面内容：管理员页/无权限页/未登录页各自的文案
#   5. /me 返回真实 role（导航栏靠它决定要不要显示"管理"入口）
#   6. 题目管理列表 + 一致性自检（P3）：13 行、ACM 用例数、孤儿目录能被发现
#   7. 新增题目（P4）：语法检查拦错误代码、成功创建后能判 AC、清理后恢复原状
#   8. 运行指标（N4）：页面/JSON 结构、台数与 conf 一致、匿名 401 / 普通 403
#
# 用法：
#   ./scripts/test/admin_regression.sh
#
# 前置：oj_server 监听 8080；本机 mysql 可用（脚本要改测试账号的 role）
# 说明：脚本会创建 admin01 测试账号并把它设为管理员；退出时若中途失败也会把 role 恢复成 1
# ============================================================
set -u

cd "$(dirname "$0")/../.." || exit 1

OJ="${OJ_BASE:-http://127.0.0.1:8080}"
# 题库和邮件配置：test_env 会指向临时副本，避免测试写仓库；默认仍是仓库内路径。
QDIR="${OJ_QUESTIONS_DIR:-apps/oj_server/questions}"
MAIL_CONF="${OJ_MAIL_CONF:-apps/oj_server/conf/mail.conf}"
ADMIN_NAME="admin01"
ADMIN_PASS="Test12345"
NORMAL_NAME="regress01"
NORMAL_PASS="Test12345"
ADMIN_COOKIE="/tmp/oj_admin_cookie.txt"
NORMAL_COOKIE="/tmp/oj_admin_normal_cookie.txt"
PASS=0
FAIL=0

ok() { PASS=$((PASS + 1)); echo "  [PASS] $1"; }
bad() { FAIL=$((FAIL + 1)); echo "  [FAIL] $1"; }

# 直接查库/改库：角色是管理端的权限来源，HTTP 层看不到
# 数据库连接参数：环境变量 / /etc/my-oj/db.env 优先，默认本机开发库
. "$(cd "$(dirname "$0")" && pwd)/db_env.sh"
sql() { mysql_oj -N -B -e "$1" 2>/dev/null; }

# 判一次并拿到最终 verdict：同步实例直接返回结果，异步实例（PENDING）轮询 DB
judge_verdict_json() {
    local num="$1" payload="$2" resp sid v
    resp=$(curl -s -m 10 -b "$NORMAL_COOKIE" -X POST "$OJ/judge/$num" \
        -H 'Content-Type: application/json' --data @"$payload")
    sid=$(printf '%s' "$resp" | python3 -c 'import json,sys; print(json.load(sys.stdin).get("submission_id",""))' 2>/dev/null)
    v=$(printf '%s' "$resp" | python3 -c 'import json,sys; print(json.load(sys.stdin).get("verdict",""))' 2>/dev/null)
    if [ -z "$v" ] || [ "$v" = "PENDING" ]; then
        for _ in $(seq 1 20); do
            sleep 0.5
            v=$(sql "SELECT verdict FROM submission WHERE id='$sid'")
            [ -n "$v" ] && [ "$v" != "PENDING" ] && break
        done
    fi
    printf '%s\n' "$v"
}

# 无论脚本怎么退出，都别把测试账号留在"普通用户"状态（否则下次跑要先手工改库）
cleanup() {
    sql "UPDATE user SET role=1, status=0 WHERE username='$ADMIN_NAME';" >/dev/null 2>&1
    sql "UPDATE user SET role=0, status=0 WHERE username='$NORMAL_NAME';" >/dev/null 2>&1
    rmdir "$QDIR/999" 2>/dev/null
    # P4 测试题：无论成功失败都要清掉，否则会污染题库
    for n in $(sql "SELECT number FROM problem WHERE title LIKE '【回归】%' OR title LIKE '坏题目%'"); do
        rm -rf "$QDIR/$n"
        sql "DELETE FROM problem WHERE number=$n" >/dev/null 2>&1
        sql "DELETE FROM submission WHERE question_number='$n'" >/dev/null 2>&1
    done
    # 缓存里可能还挂着已删掉的题，重新加载一次
    [ -f "$ADMIN_COOKIE" ] && curl -s -o /dev/null -b "$ADMIN_COOKIE" -X POST "$OJ/admin/reload" -d ''
}
trap cleanup EXIT

# code <cookie文件或空> <方法> <路径>
code() {
    local cookie="$1" method="$2" path="$3"
    local args=(-s -o /dev/null -w '%{http_code}' -m 10 -X "$method" "$OJ$path")
    [ -n "$cookie" ] && args+=(-b "$cookie")
    [ "$method" = "POST" ] && args+=(-H 'Content-Type: application/json')
    [ "$method" = "POST" ] && args+=(-d '{"code":"int main(){return 0;}"}')
    curl "${args[@]}"
}

echo "== 0. 前置检查 =="
if [ "$(code '' GET /all_questions)" != "200" ]; then
    echo "  [FAIL] oj_server($OJ) 未响应，请先启动：cd oj_server && ./oj_server"
    exit 1
fi
ok "oj_server 8080 可达"

# 注册需要邮箱验证码：先发码，再从 log 后端日志里取（accounts 已存在时发码会 1006，忽略即可）
reg_code() {
    curl -s -m 8 -o /dev/null -X POST "$OJ/register/send-code" -H 'Content-Type: application/json' \
        -d "{\"email\":\"$1\"}"
    local i c
    for i in $(seq 1 10); do
        c=$(grep -a "to=$1" "${OJ_LOG:-/tmp/oj.log}" | tail -1 | sed -n 's/.*验证码是：\([0-9]\{6\}\).*/\1/p')
        [ -n "$c" ] && { echo "$c"; return; }
        sleep 0.2
    done
}

echo "== 1. 准备账号 =="
for pair in "$ADMIN_NAME:$ADMIN_PASS" "$NORMAL_NAME:$NORMAL_PASS"; do
    u=${pair%%:*}; p=${pair##*:}
    rc=$(reg_code "$u@example.com")
    curl -s -m 5 -o /dev/null -X POST "$OJ/register" -H 'Content-Type: application/json' \
         -d "{\"username\":\"$u\",\"password\":\"$p\",\"email\":\"$u@example.com\",\"code\":\"$rc\"}"   # 已存在返回 1002/1006，忽略
done
sql "UPDATE user SET role=1, status=0 WHERE username='$ADMIN_NAME';" >/dev/null
sql "UPDATE user SET role=0, status=0 WHERE username='$NORMAL_NAME';" >/dev/null

admin_role=$(sql "select role from user where username='$ADMIN_NAME'")
if [ "$admin_role" = "1" ]; then ok "测试管理员 $ADMIN_NAME role=1"; else
    bad "设置管理员失败（role=$admin_role），检查 mysql 连接与 l_oj 库"; exit 1
fi

c1=$(curl -s -m 5 -o /dev/null -w '%{http_code}' -X POST "$OJ/login" -H 'Content-Type: application/json' \
        -d "{\"username\":\"$ADMIN_NAME\",\"password\":\"$ADMIN_PASS\"}" -c "$ADMIN_COOKIE")
c2=$(curl -s -m 5 -o /dev/null -w '%{http_code}' -X POST "$OJ/login" -H 'Content-Type: application/json' \
        -d "{\"username\":\"$NORMAL_NAME\",\"password\":\"$NORMAL_PASS\"}" -c "$NORMAL_COOKIE")
[ "$c1" = "200" ] && ok "管理员登录成功" || bad "管理员登录失败 HTTP $c1"
[ "$c2" = "200" ] && ok "普通用户登录成功" || bad "普通用户登录失败 HTTP $c2"

# 导航栏首屏渲染：登录成功时服务端下发提示 Cookie，nav-arena.js 用它同步画"管理"入口，
# 避免导航栏先没有"管理"、等 /me 回来再插入导致闪跳。提示 Cookie 不承载权限（/admin/* 仍现查库）。
hdr_admin=/tmp/oj_admin_login_hdr.txt
hdr_normal=/tmp/oj_normal_login_hdr.txt
curl -s -m 5 -D "$hdr_admin" -o /dev/null -X POST "$OJ/login" -H 'Content-Type: application/json' \
     -d "{\"username\":\"$ADMIN_NAME\",\"password\":\"$ADMIN_PASS\"}" -c "$ADMIN_COOKIE"
curl -s -m 5 -D "$hdr_normal" -o /dev/null -X POST "$OJ/login" -H 'Content-Type: application/json' \
     -d "{\"username\":\"$NORMAL_NAME\",\"password\":\"$NORMAL_PASS\"}" -c "$NORMAL_COOKIE"
grep -qi '^Set-Cookie: oj_nav_user=' "$hdr_admin" && ok "管理员登录下发导航提示 Cookie（用户名）" \
    || bad "管理员登录缺少 oj_nav_user 提示 Cookie"
grep -qi '^Set-Cookie: oj_nav_admin=1' "$hdr_admin" && ok "管理员登录下发 oj_nav_admin=1" \
    || bad "管理员登录未下发 oj_nav_admin=1"
grep -qi '^Set-Cookie: oj_nav_user=regress01' "$hdr_normal" && grep -qi '^Set-Cookie: oj_nav_admin=;' "$hdr_normal" \
    && ok "普通用户提示 Cookie 正确（有用户名、管理位为空）" \
    || bad "普通用户提示 Cookie 不正确（应 oj_nav_user=regress01 且 oj_nav_admin= 空）"
# P0–P4 起全部页面换新壳，登录态统一由 nav-arena.js 首屏同步渲染。
for page in "/" "/all_questions"; do
    body=$(curl -s -m 5 "$OJ$page")
    case "$body" in
        *nav-arena.js*) ok "页面 $page 引入首屏导航脚本" ;;
        *) bad "页面 $page 未引入首屏导航脚本（nav-arena.js）" ;;
    esac
done

echo "== 2. 身份矩阵（未登录 / 普通 / 管理员）=="
# expect <用例> <方法> <路径> <cookie> <期望状态码>
expect() {
    local name="$1" method="$2" path="$3" cookie="$4" want="$5"
    local got
    got=$(code "$cookie" "$method" "$path")
    [ "$got" = "$want" ] && ok "$name -> $got" || bad "$name -> $got（期望 $want）"
}
expect "匿名访问 /admin"            GET /admin            ""            401
expect "普通用户访问 /admin"        GET /admin            "$NORMAL_COOKIE" 403
expect "管理员访问 /admin"          GET /admin            "$ADMIN_COOKIE"  200
expect "匿名访问 /admin/problems"   GET /admin/problems   ""            401
expect "普通用户 /admin/problems"   GET /admin/problems   "$NORMAL_COOKIE" 403
expect "管理员 /admin/problems"     GET /admin/problems   "$ADMIN_COOKIE"  200
# 公开路由不能被误伤
expect "匿名看题目页"               GET /question/1       ""            200
expect "匿名提交代码"               POST /judge/1         ""            401
expect "普通用户提交代码"           POST /judge/1         "$NORMAL_COOKIE" 200
# M3-1：重判接口权限矩阵（POST 的管理端接口必须 401/403；参数校验在权限之后）
expect "未登录重判单条提交"         POST /admin/rejudge/submission/1 ""               401
expect "普通用户重判单条提交"       POST /admin/rejudge/submission/1 "$NORMAL_COOKIE" 403
expect "未登录批量重判"             POST /admin/rejudge/problem/1    ""               401
expect "普通用户批量重判"           POST /admin/rejudge/problem/1    "$NORMAL_COOKIE" 403

echo "== 3. 角色现查库（降权即时生效）=="
sql "UPDATE user SET role=0 WHERE username='$ADMIN_NAME';" >/dev/null
got=$(code "$ADMIN_COOKIE" GET /admin)
[ "$got" = "403" ] && ok "降权后同一个 token 立刻 403" || bad "降权后仍是 $got（期望 403：说明在信 JWT 里的旧角色）"
sql "UPDATE user SET role=1 WHERE username='$ADMIN_NAME';" >/dev/null
got=$(code "$ADMIN_COOKIE" GET /admin)
[ "$got" = "200" ] && ok "恢复权限后立刻 200" || bad "恢复后是 $got（期望 200）"

echo "== 4. 页面内容与 /me =="
body=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin")
case "$body" in *"管理后台"*) ok "管理员页渲染出标题";; *) bad "管理员页缺少标题";; esac
body=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/problems")
case "$body" in *"题目管理"*) ok "题目管理页可渲染";; *) bad "题目管理页异常";; esac
body=$(curl -s -m 10 -b "$NORMAL_COOKIE" "$OJ/admin")
case "$body" in *"无权访问"*) ok "403 页文案正确";; *) bad "403 页文案异常";; esac
body=$(curl -s -m 10 "$OJ/admin")
case "$body" in *"请先登录"*) ok "401 页文案正确";; *) bad "401 页文案异常";; esac

role_admin=$(curl -s -m 5 -b "$ADMIN_COOKIE" "$OJ/me" | python3 -c 'import json,sys;print(json.load(sys.stdin).get("data",{}).get("role"))' 2>/dev/null)
role_normal=$(curl -s -m 5 -b "$NORMAL_COOKIE" "$OJ/me" | python3 -c 'import json,sys;print(json.load(sys.stdin).get("data",{}).get("role"))' 2>/dev/null)
[ "$role_admin" = "1" ] && ok "/me 对管理员返回 role=1" || bad "/me 管理员 role=$role_admin（期望 1）"
[ "$role_normal" = "0" ] && ok "/me 对普通用户返回 role=0" || bad "/me 普通用户 role=$role_normal（期望 0）"

echo "== 5. 题目元数据入库（P2）=="
db_count=$(sql "select count(*) from problem where status=0")
[ "$db_count" -ge 13 ] && ok "problem 表在线题目 $db_count 条" || bad "problem 表只有 $db_count 条（至少应有 13）"

page=$(curl -s -m 10 "$OJ/all_questions")
links=$(printf '%s' "$page" | grep -o '/question/[0-9]\+' | sort -u | wc -l | tr -d ' ')
EXPECT_LINKS=$(( db_count < 20 ? db_count : 20 ))
[ "$links" = "$EXPECT_LINKS" ] && ok "题库页渲染出 $links 道题（每页 20，元数据来自库）" || bad "题库页渲染出 $links 道题（期望 $EXPECT_LINKS）"

acm_mode=$(sql "select mode from problem where number=13")
[ "$acm_mode" = "acm" ] && ok "第 13 题 mode=acm 已入库" || bad "第 13 题 mode=$acm_mode（期望 acm）"

body=$(curl -s -m 10 "$OJ/question/1")
case "$body" in *"判断回文数"*) ok "题目详情页仍能读到题目与题面";; *) bad "题目详情页异常（正文可能没读到）";; esac

echo "== 6. 题目管理列表 + 一致性自检（P3）=="
page=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/problems")
case "$page" in *"共 $db_count 道"*) ok "列表页统计到 $db_count 道题";; *) bad "列表页统计异常（期望 共 $db_count 道）";; esac

rows=$(printf '%s' "$page" | grep -o '/question/[0-9]\+' | sort -u | wc -l | tr -d ' ')
[ "$rows" = "$db_count" ] && ok "$rows 行都能链回题目页" || bad "列表只渲染了 $rows 行（期望 $db_count）"

case "$page" in *"一致性检查通过"*) ok "磁盘与数据库一致（无缺文件）";; *) bad "一致性自检报了问题";; esac
case "$page" in *"3 组"*) ok "ACM 题显示用例组数";; *) bad "ACM 题用例列异常";; esac
case "$page" in *"迁移漏题"*) bad "旧清单里有题没进 problem 表";; *) ok "无迁移漏题";; esac

# 造一个孤儿目录：questions/999 有目录但库里没有这道题 → 自检必须报出来
mkdir -p "$QDIR/999"
page=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/problems")
case "$page" in *"孤儿目录"*) ok "孤儿目录被自检发现";; *) bad "孤儿目录没被发现";; esac
rmdir "$QDIR/999" 2>/dev/null

echo "== 7. 新增题目（P4）=="
NEW_TITLE="【回归】A+B $(date +%s)"
NEW_HDR='#include <iostream>
using namespace std;

class Solution {
public:
    int add(int a, int b) { return a + b; }
};
'
NEW_TAIL='#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

static int __oj_failed = 0;

void Test1() {
    if (Solution().add(1, 2) == 3) std::cout << "通过测试用例1..." << std::endl;
    else { ++__oj_failed; std::cout << "未通过测试用例1..." << std::endl; }
}

int main() {
    Test1();
    return __oj_failed == 0 ? 0 : 1;
}
'

# 7.1 语法检查：模板与测试代码拼起来编译不过 → 400，且不能留下目录/记录
code=$(curl -s -o /tmp/oj_admin_bad.html -w '%{http_code}' -b "$ADMIN_COOKIE" \
    -X POST "$OJ/admin/problems/create" \
    --data-urlencode "title=坏题目不该落库" \
    --data-urlencode "star=简单" --data-urlencode "cpu_limit=1" --data-urlencode "mem_limit=30000" \
    --data-urlencode "mode=func" --data-urlencode "desc=测试语法检查" \
    --data-urlencode "header=#include <iostream>
int main(){ return 0; }
" --data-urlencode 'tail=int main( {')
[ "$code" = "400" ] && ok "编译不过的题目被 400 拦下" || bad "非法题目返回 $code（期望 400）"
case "$(cat /tmp/oj_admin_bad.html)" in *"代码检查失败"*) ok "错误页带编译失败原因";; *) bad "错误页没有编译失败提示";; esac
[ -z "$(sql "SELECT number FROM problem WHERE title='坏题目不该落库'")" ] && ok "非法题目没有写进数据库" || bad "非法题目竟然入库了"

# 7.1b Python 模板必须成对：只填 header_py 不填 tail_py -> 400
code=$(curl -s -o /tmp/oj_admin_bad_py.html -w '%{http_code}' -b "$ADMIN_COOKIE" \
    -X POST "$OJ/admin/problems/create" \
    --data-urlencode "title=坏题目缺 Python 模板" \
    --data-urlencode "star=简单" --data-urlencode "cpu_limit=1" --data-urlencode "mem_limit=30000" \
    --data-urlencode "mode=func" --data-urlencode "desc=测试 Python 模板成对校验" \
    --data-urlencode "header=#include <iostream>
int main(){ return 0; }
" --data-urlencode "tail=int main( {" \
    --data-urlencode 'header_py=class Solution: pass')
[ "$code" = "400" ] && ok "只填 header.py 的题目被 400 拦下" || bad "Python 模板不成对返回 $code（期望 400）"
case "$(cat /tmp/oj_admin_bad_py.html)" in *"必须同时填写"*) ok "错误页提示 Python 模板必须成对";; *) bad "错误页没有提示 Python 模板必须成对";; esac

# 7.2 正常创建
code=$(curl -s -o /tmp/oj_admin_new.html -w '%{http_code}' -b "$ADMIN_COOKIE" \
    -X POST "$OJ/admin/problems/create" \
    --data-urlencode "title=$NEW_TITLE" \
    --data-urlencode "star=简单" --data-urlencode "cpu_limit=1" --data-urlencode "mem_limit=30000" \
    --data-urlencode "mode=func" \
    --data-urlencode "desc=输入两个整数，输出它们的和。" \
    --data-urlencode "header=$NEW_HDR" \
    --data-urlencode "tail=$NEW_TAIL")
NEW_NUM=$(sql "SELECT number FROM problem WHERE title='$NEW_TITLE'")
if [ "$code" = "302" ] && [ -n "$NEW_NUM" ]; then
    ok "新题创建成功（#${NEW_NUM}）"
else
    bad "新题创建失败（HTTP $code）"; sed -n '1,5p' /tmp/oj_admin_new.html
fi

if [ -n "$NEW_NUM" ]; then
    [ -f "$QDIR/$NEW_NUM/desc.txt" ] && [ -f "$QDIR/$NEW_NUM/tail.cpp" ] \
        && ok "题目文件已落盘（questions/${NEW_NUM}/）" || bad "题目文件缺失"
    case "$(curl -s -m 10 -G --data-urlencode "q=$NEW_TITLE" "$OJ/all_questions")" in
        *"$NEW_TITLE"*) ok "题库页立刻能搜到新题（无需重启）";;
        *) bad "题库页搜不到新题（缓存没刷新？）";;
    esac

    # 7.3 新题能正常判题（AC）
    python3 -c "import json,sys; json.dump({'code': sys.argv[1]}, open('/tmp/oj_admin_sub.json','w'))" "$NEW_HDR"
    verdict=$(judge_verdict_json "$NEW_NUM" /tmp/oj_admin_sub.json)
    [ "$verdict" = "AC" ] && ok "新题判题链路正常（AC）" || bad "新题判题结果 verdict=$verdict（期望 AC）"

    # 7.3b 这道临时题没有 header.py/tail.py：Python 提交必须在调度层明确 CE(-4)
    pyresp=$(curl -s -m 20 -b "$NORMAL_COOKIE" -X POST "$OJ/judge/$NEW_NUM" \
        -H 'Content-Type: application/json' --data '{"language":"python3","code":"print(1)"}')
    pygot=$(printf '%s' "$pyresp" | python3 -c 'import json,sys;d=json.load(sys.stdin);print("%s|%s" % (d.get("verdict"),d.get("status")))')
    if [ "$pygot" = "CE|-4" ] && printf '%s' "$pyresp" | grep -q "本题暂不支持 Python 提交"; then
        ok "无 Python 模板的函数题提交返回明确 CE(-4)"
    else
        bad "无 Python 模板的函数题 Python 提交异常：$pyresp"
    fi
fi

# 7.4 清理：删掉测试题后 /admin/reload 让它立刻消失
if [ -n "$NEW_NUM" ]; then
    rm -rf "$QDIR/$NEW_NUM"
    sql "DELETE FROM problem WHERE number=$NEW_NUM" >/dev/null 2>&1
    sql "DELETE FROM submission WHERE question_number='$NEW_NUM'" >/dev/null 2>&1
    curl -s -o /dev/null -b "$ADMIN_COOKIE" -X POST "$OJ/admin/reload" -d ''
    # 注意：搜索框会回显关键字，所以不能拿标题判断；看的是"没有找到匹配的题目"这个空态
    case "$(curl -s -m 10 -G --data-urlencode "q=$NEW_TITLE" "$OJ/all_questions")" in
        *"没有找到匹配的题目"*) ok "删除后重新加载，题库页不再出现";;
        *) bad "删掉的题还能搜到";;
    esac
fi

echo "== 8. 编辑题目（P5）=="
ORIG_TITLE=$(sql "SELECT title FROM problem WHERE number=1")
ORIG_STAR=$(sql "SELECT star FROM problem WHERE number=1")
ORIG_CPU=$(sql "SELECT cpu_limit FROM problem WHERE number=1")
ORIG_MEM=$(sql "SELECT mem_limit FROM problem WHERE number=1")

# 8.1 打开编辑表单：标题、题号、已填内容都要在
code=$(curl -s -o /tmp/oj_edit_form.html -w '%{http_code}' -b "$ADMIN_COOKIE" "$OJ/admin/problems/1/edit")
[ "$code" = "200" ] && ok "编辑表单可以打开" || bad "编辑表单返回 $code（期望 200）"
case "$(cat /tmp/oj_edit_form.html)" in *"编辑题目 #1"*) ok "表单标题带题号";; *) bad "表单标题没有题号";; esac
case "$(cat /tmp/oj_edit_form.html)" in *"value=\"$ORIG_TITLE\""*) ok "表单回填了当前标题";; *) bad "表单没有回填原标题";; esac
case "$(cat /tmp/oj_edit_form.html)" in *'name="header_py"'*) ok "编辑表单带 Python 模板字段";; *) bad "编辑表单缺少 Python 模板字段";; esac

# 8.2 改标题（其余字段用磁盘上的原样内容）
code=$(curl -s -o /dev/null -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/1/update" \
    --data-urlencode "title=【回归】临时改过的标题" --data-urlencode "star=$ORIG_STAR" \
    --data-urlencode "cpu_limit=$ORIG_CPU" --data-urlencode "mem_limit=$ORIG_MEM" \
    --data-urlencode "mode=func" \
    --data-urlencode "desc@$QDIR/1/desc.txt" \
    --data-urlencode "header@$QDIR/1/header.cpp" \
    --data-urlencode "tail@$QDIR/1/tail.cpp")
[ "$code" = "302" ] && ok "保存编辑返回 302" || bad "保存编辑返回 $code（期望 302）"
[ "$(sql "SELECT title FROM problem WHERE number=1")" = "【回归】临时改过的标题" ] \
    && ok "数据库里的标题已更新" || bad "数据库里的标题没变"
case "$(curl -s -m 10 "$OJ/all_questions")" in
    *"【回归】临时改过的标题"*) ok "题库页立刻生效（不用重启）";;
    *) bad "题库页还是旧标题（缓存没刷新？）";;
esac
[ -f "$QDIR/1/header.py" ] && [ -f "$QDIR/1/tail.py" ] \
    && ok "旧调用方不带 Python 字段编辑时保留原 Python 模板" \
    || bad "旧调用方编辑后 Python 模板丢失"

# 8.3 语法错误的测试代码必须被拦下，且**不能**覆盖掉原来的文件
BEFORE_MD5=$(md5sum "$QDIR/1/tail.cpp" | awk '{print $1}')
code=$(curl -s -o /tmp/oj_edit_bad.html -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/1/update" \
    --data-urlencode "title=【回归】不该被写进去" --data-urlencode "star=$ORIG_STAR" \
    --data-urlencode "cpu_limit=$ORIG_CPU" --data-urlencode "mem_limit=$ORIG_MEM" \
    --data-urlencode "mode=func" \
    --data-urlencode "desc@$QDIR/1/desc.txt" \
    --data-urlencode "header@$QDIR/1/header.cpp" \
    --data-urlencode "tail=void Test1(){ 这不是 C++ }")
[ "$code" = "400" ] && ok "编译不过的修改被 400 拦下" || bad "非法修改返回 $code（期望 400）"
case "$(cat /tmp/oj_edit_bad.html)" in *"代码检查失败"*) ok "错误页带编译失败原因";; *) bad "错误页没有编译失败提示";; esac
[ "$(md5sum "$QDIR/1/tail.cpp" | awk '{print $1}')" = "$BEFORE_MD5" ] \
    && ok "失败时没有覆盖磁盘上的原文件" || bad "失败时把原文件写坏了"

# 8.3b Python 模板语法错误必须被拦下，且不能覆盖原有 Python 文件
BEFORE_PY_HDR=$(md5sum "$QDIR/1/header.py" | awk '{print $1}')
BEFORE_PY_TAIL=$(md5sum "$QDIR/1/tail.py" | awk '{print $1}')
code=$(curl -s -o /tmp/oj_edit_bad_py.html -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/1/update" \
    --data-urlencode "title=【回归】不该被写进去" --data-urlencode "star=$ORIG_STAR" \
    --data-urlencode "cpu_limit=$ORIG_CPU" --data-urlencode "mem_limit=$ORIG_MEM" \
    --data-urlencode "mode=func" \
    --data-urlencode "desc@$QDIR/1/desc.txt" \
    --data-urlencode "header@$QDIR/1/header.cpp" \
    --data-urlencode "tail@$QDIR/1/tail.cpp" \
    --data-urlencode $'header_py=class Solution:\n    def isPalindrome(self, x: int) -> bool:\n        return (\n' \
    --data-urlencode "tail_py=print(1)")
[ "$code" = "400" ] && ok "Python 模板语法错误被 400 拦下" || bad "非法 Python 模板返回 $code（期望 400）"
case "$(cat /tmp/oj_edit_bad_py.html)" in *"Python 模板语法错误"*) ok "错误页提示 Python 语法错误";; *) bad "错误页没有 Python 语法错误提示";; esac
[ "$(md5sum "$QDIR/1/header.py" | awk '{print $1}')" = "$BEFORE_PY_HDR" ] \
    && [ "$(md5sum "$QDIR/1/tail.py" | awk '{print $1}')" = "$BEFORE_PY_TAIL" ] \
    && ok "Python 模板失败时没有覆盖磁盘原文件" || bad "Python 模板失败时把原文件写坏了"

# 8.4 改回原标题
curl -s -o /dev/null -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/1/update" \
    --data-urlencode "title=$ORIG_TITLE" --data-urlencode "star=$ORIG_STAR" \
    --data-urlencode "cpu_limit=$ORIG_CPU" --data-urlencode "mem_limit=$ORIG_MEM" \
    --data-urlencode "mode=func" \
    --data-urlencode "desc@$QDIR/1/desc.txt" \
    --data-urlencode "header@$QDIR/1/header.cpp" \
    --data-urlencode "tail@$QDIR/1/tail.cpp" >/dev/null
[ "$(sql "SELECT title FROM problem WHERE number=1")" = "$ORIG_TITLE" ] \
    && ok "原标题已恢复" || bad "原标题没有恢复（测试改坏了一道真题！）"

# 8.5 模式切换：func -> acm（tail 会被删、cases 会落盘）-> func
ED_TITLE="【回归】模式切换 $(date +%s)"
EH='#include <iostream>
using namespace std;

class Solution {
public:
    int add(int a, int b) { return a + b; }
};
'
ET='#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif
int main() { cout << Solution().add(1, 2) << endl; return 0; }
'
curl -s -o /dev/null -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/create" \
    --data-urlencode "title=$ED_TITLE" --data-urlencode "star=简单" --data-urlencode "cpu_limit=1" \
    --data-urlencode "mem_limit=30000" --data-urlencode "mode=func" \
    --data-urlencode "desc=模式切换测试" --data-urlencode "header=$EH" --data-urlencode "tail=$ET" \
    --data-urlencode $'header_py=class Solution:\n    def add(self, a, b):\n        return a + b' \
    --data-urlencode "tail_py=print(Solution().add(1, 2))" >/dev/null
ED_NUM=$(sql "SELECT number FROM problem WHERE title='$ED_TITLE'")

if [ -n "$ED_NUM" ]; then
    [ -f "$QDIR/$ED_NUM/header.py" ] && [ -f "$QDIR/$ED_NUM/tail.py" ] \
        && ok "创建函数题时 Python 模板落盘" || bad "创建函数题后 Python 模板缺失"
    code=$(curl -s -o /dev/null -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/$ED_NUM/update" \
        --data-urlencode "title=$ED_TITLE" --data-urlencode "star=简单" --data-urlencode "cpu_limit=1" \
        --data-urlencode "mem_limit=30000" --data-urlencode "mode=acm" \
        --data-urlencode "desc=模式切换测试" --data-urlencode "header=#include <iostream>
using namespace std;
int main(){ long long a,b; cin>>a>>b; cout<<a+b<<endl; return 0; }
" --data-urlencode $'cases=3 4\n---\n7\n===\n-1 1\n---\n0')
    [ "$code" = "302" ] && ok "func -> acm 保存成功" || bad "切换到 acm 返回 $code"
    [ "$(sql "SELECT mode FROM problem WHERE number=$ED_NUM")" = "acm" ] && ok "库里模式已变为 acm" || bad "库里模式没变"
    [ -f "$QDIR/$ED_NUM/cases/1.in" ] && ok "ACM 用例已落盘" || bad "没生成 cases/1.in"
    [ ! -f "$QDIR/$ED_NUM/tail.cpp" ] && ok "ACM 模式下删掉了 tail.cpp" || bad "tail.cpp 还在"
    [ ! -f "$QDIR/$ED_NUM/header.py" ] && [ ! -f "$QDIR/$ED_NUM/tail.py" ] \
        && ok "ACM 模式下删掉了 Python 模板" || bad "ACM 模式下 Python 模板还在"

    # 切到 acm 之后判题链路仍然通
    python3 -c "import json,sys; json.dump({'code': sys.argv[1]}, open('/tmp/oj_admin_sub2.json','w'))" \
        '#include <iostream>
using namespace std;
int main(){ long long a,b; cin>>a>>b; cout<<a+b<<endl; return 0; }
'
    verdict=$(judge_verdict_json "$ED_NUM" /tmp/oj_admin_sub2.json)
    [ "$verdict" = "AC" ] && ok "编辑后的 ACM 题判题正常（AC）" || bad "编辑后的 ACM 题 verdict=$verdict（期望 AC）"

    rm -rf "$QDIR/$ED_NUM"
    sql "DELETE FROM problem WHERE number=$ED_NUM" >/dev/null 2>&1
    sql "DELETE FROM submission WHERE question_number='$ED_NUM'" >/dev/null 2>&1
    curl -s -o /dev/null -b "$ADMIN_COOKIE" -X POST "$OJ/admin/reload" -d ''
else
    bad "临时题创建失败，跳过模式切换用例"
fi

echo "== 9. 下线与归档（P6）=="
OFF_TITLE="【回归】下线测试 $(date +%s)"
OH='#include <iostream>
using namespace std;

class Solution {
public:
    int add(int a, int b) { return a + b; }
};
'
OT='#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif
int main() { cout << Solution().add(1, 2) << endl; return 0; }
'
curl -s -o /dev/null -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/create" \
    --data-urlencode "title=$OFF_TITLE" --data-urlencode "star=简单" --data-urlencode "cpu_limit=1" \
    --data-urlencode "mem_limit=30000" --data-urlencode "mode=func" \
    --data-urlencode "desc=下线测试" --data-urlencode "header=$OH" --data-urlencode "tail=$OT" >/dev/null
OFF_NUM=$(sql "SELECT number FROM problem WHERE title='$OFF_TITLE'")

if [ -n "$OFF_NUM" ]; then
    # 9.1 下线
    code=$(curl -s -o /tmp/oj_offline.txt -w '%{http_code}' -b "$ADMIN_COOKIE" \
        -X POST "$OJ/admin/problems/$OFF_NUM/offline" -d '')
    [ "$code" = "302" ] && ok "下线返回 302" || bad "下线返回 $code（期望 302）：$(cat /tmp/oj_offline.txt)"
    [ "$(sql "SELECT status FROM problem WHERE number=$OFF_NUM")" = "1" ] && ok "数据库状态置为已下线" || bad "数据库状态没变"
    [ ! -d "$QDIR/$OFF_NUM" ] && ok "题库目录已移走" || bad "题库目录还在"
    ls -d "$QDIR/_deleted/$OFF_NUM"-* >/dev/null 2>&1 \
        && ok "归档目录已生成" || bad "没找到 questions/_deleted/${OFF_NUM}-* 归档目录"
    case "$(curl -s -m 10 "$OJ/all_questions")" in
        *"$OFF_TITLE"*) bad "下线后题库页还能看到";;
        *) ok "题库页不再展示（缓存已刷新）";;
    esac
    [ "$(curl -s -o /dev/null -w '%{http_code}' "$OJ/question/$OFF_NUM")" = "404" ] \
        && ok "题目详情页 404" || bad "题目详情页没有 404"
    jv=$(curl -s -m 10 -b "$NORMAL_COOKIE" -X POST "$OJ/judge/$OFF_NUM" \
        -H 'Content-Type: application/json' -d '{"code":"int main(){return 0;}"}' \
        | python3 -c 'import json,sys; print(json.load(sys.stdin).get("verdict",""))' 2>/dev/null)
    [ "$jv" = "SE" ] && ok "下线题提交被判 SE（题目不存在）" || bad "下线题提交 verdict=$jv"
    case "$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/problems")" in
        *"已下线"*) ok "管理端出现「已下线」区块";;
        *) bad "管理端没有已下线区块";;
    esac

    # 9.2 恢复
    code=$(curl -s -o /tmp/oj_restore.txt -w '%{http_code}' -b "$ADMIN_COOKIE" \
        -X POST "$OJ/admin/problems/$OFF_NUM/restore" -d '')
    [ "$code" = "302" ] && ok "恢复返回 302" || bad "恢复返回 $code：$(cat /tmp/oj_restore.txt)"
    [ "$(sql "SELECT status FROM problem WHERE number=$OFF_NUM")" = "0" ] && ok "数据库状态恢复为在线" || bad "数据库状态没恢复"
    [ -f "$QDIR/$OFF_NUM/tail.cpp" ] && ok "题库目录已搬回" || bad "题库目录没搬回来"
    [ -z "$(ls -d "$QDIR/_deleted/$OFF_NUM"-* 2>/dev/null)" ] \
        && ok "归档目录已清空" || bad "归档目录还留着"
    case "$(curl -s -m 10 -G --data-urlencode "q=$OFF_TITLE" "$OJ/all_questions")" in
        *"$OFF_TITLE"*) ok "恢复后题库页重新出现";;
        *) bad "恢复后题库页还是看不到";;
    esac

    # 恢复后判题链路仍然正常
    python3 -c "import json,sys; json.dump({'code': sys.argv[1]}, open('/tmp/oj_admin_sub3.json','w'))" "$OH"
    verdict=$(judge_verdict_json "$OFF_NUM" /tmp/oj_admin_sub3.json)
    [ "$verdict" = "AC" ] && ok "恢复后判题正常（AC）" || bad "恢复后 verdict=$verdict"

    rm -rf "$QDIR/$OFF_NUM"
    sql "DELETE FROM problem WHERE number=$OFF_NUM" >/dev/null 2>&1
    sql "DELETE FROM submission WHERE question_number='$OFF_NUM'" >/dev/null 2>&1
    curl -s -o /dev/null -b "$ADMIN_COOKIE" -X POST "$OJ/admin/reload" -d ''
else
    bad "下线测试题创建失败，跳过 P6 用例"
fi

echo "== 10. ACM 用例管理（P7）=="
ACM_NUM=$(sql "SELECT number FROM problem WHERE mode='acm' AND status=0 ORDER BY number LIMIT 1")
CASE_SUB='/tmp/oj_admin_acm.json'
python3 - "$CASE_SUB" <<'PYJSON'
import json, sys
code = '#include <iostream>\nint main(){long long a,b;std::cin>>a>>b;std::cout<<a+b<<std::endl;}\n'
json.dump({"code": code}, open(sys.argv[1], "w"))
PYJSON

# 判一次并等结果——把 submission_id 换成最终 verdict
judge_verdict() {
    judge_verdict_json "$1" "$CASE_SUB"
}

if [ -n "$ACM_NUM" ]; then
    base="$QDIR/$ACM_NUM/cases"
    before=$(ls "$base"/*.in 2>/dev/null | wc -l)

    page=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/problems/$ACM_NUM/cases")
    case "$page" in
        *"第 1 组"*) ok "ACM 用例页正常渲染";;
        *) bad "ACM 用例页没有渲染出用例";;
    esac
    case "$page" in
        *"action=\"/admin/problems/$ACM_NUM/cases/add\""*) ok "用例页有新增表单";;
        *) bad "用例页没有新增表单";;
    esac

    code=$(curl -s -o /tmp/oj_cases_func.txt -w '%{http_code}' -b "$ADMIN_COOKIE" "$OJ/admin/problems/1/cases")
    [ "$code" = "200" ] && grep -q "只有 ACM 模式的题目才有用例文件" /tmp/oj_cases_func.txt \
        && ok "函数式题目访问用例页给友好提示" || bad "函数式题目用例页提示不对（code=$code）"

    code=$(curl -s -o /dev/null -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/$ACM_NUM/cases/add" \
        --data-urlencode 'input=1 2' --data-urlencode 'output=3')
    [ "$code" = "302" ] && [ -f "$base/$((before + 1)).in" ] && ok "新增用例落盘" || bad "新增用例失败（code=$code）"
    [ "$(judge_verdict "$ACM_NUM")" = "AC" ] && ok "新增用例后判题 AC（用例被真正执行）" || bad "新增用例后判题不是 AC"

    code=$(curl -s -o /dev/null -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/$ACM_NUM/cases/$((before + 1))/update" \
        --data-urlencode 'input=1 2' --data-urlencode 'output=999')
    [ "$code" = "302" ] && ok "修改用例返回 302" || bad "修改用例返回 $code"
    [ "$(judge_verdict "$ACM_NUM")" = "WA" ] && ok "改错期望输出后判题 WA" || bad "改错期望输出后判题不是 WA"

    code=$(curl -s -o /dev/null -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/$ACM_NUM/cases/$((before + 1))/delete" -d '')
    [ "$code" = "302" ] && [ ! -f "$base/$((before + 1)).in" ] && ok "删除用例后文件消失" || bad "删除用例失败（code=$code）"
    [ "$(ls "$base"/*.in 2>/dev/null | wc -l)" = "$before" ] && ok "用例数回到 $before 组" || bad "用例数没有回到 $before"
    [ "$(judge_verdict "$ACM_NUM")" = "AC" ] && ok "删回原用例后判题恢复 AC" || bad "删回原用例后判题不是 AC"

    logs=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/logs")
    case "$logs" in *"case_add"*) ok "审计页记录 case_add";; *) bad "审计页没有 case_add";; esac
    case "$logs" in *"case_update"*) ok "审计页记录 case_update";; *) bad "审计页没有 case_update";; esac
    case "$logs" in *"case_delete"*) ok "审计页记录 case_delete";; *) bad "审计页没有 case_delete";; esac
else
    bad "库里没有 ACM 题目，跳过用例管理用例"
fi

echo "== 11. 判题机状态与自动恢复（P8）=="
[ "$(code "" GET /admin/machines)" = "401" ] && ok "匿名看判题机状态被拒（401）" || bad "匿名看判题机状态没有 401"
[ "$(code "$NORMAL_COOKIE" GET /admin/machines)" = "403" ] && ok "普通用户看判题机状态被拒（403）" || bad "普通用户看判题机状态没有 403"

machines=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/machines")
[ "$(printf '%s' "$machines" | python3 -c 'import json,sys; d=json.load(sys.stdin); print("ok" if isinstance(d,list) and d else "empty")' 2>/dev/null)" = "ok" ] \
    && ok "管理员能拿到判题机列表" || bad "判题机列表格式不对：$machines"
[ "$(printf '%s' "$machines" | python3 -c 'import json,sys; print(sum(1 for m in json.load(sys.stdin) if m.get("online")))' 2>/dev/null)" -ge 1 ] \
    && ok "至少一台判题机在线" || bad "没有在线判题机（判题会全部失败）"

[ "$(code "" POST /admin/recovery)" = "401" ] && ok "匿名手动恢复被拒（401）" || bad "匿名手动恢复没有 401"
[ "$(code "$NORMAL_COOKIE" POST /admin/recovery)" = "403" ] && ok "普通用户手动恢复被拒（403）" || bad "普通用户手动恢复没有 403"

recovery=$(curl -s -m 10 -b "$ADMIN_COOKIE" -X POST "$OJ/admin/recovery" -d '')
[ "$(printf '%s' "$recovery" | python3 -c 'import json,sys; print(json.load(sys.stdin).get("ok"))' 2>/dev/null)" = "True" ] \
    && ok "手动恢复返回 ok" || bad "手动恢复返回不对：$recovery"
[ "$(printf '%s' "$recovery" | python3 -c 'import json,sys; d=json.load(sys.stdin); print(sum(1 for m in d.get("machines",[]) if m.get("online")))' 2>/dev/null)" -ge 1 ] \
    && ok "恢复后仍有在线判题机" || bad "恢复后没有在线判题机"

# 判题链路必须没被恢复逻辑弄坏：交一题第 13 题应当 AC
if [ -n "$ACM_NUM" ]; then
    [ "$(judge_verdict "$ACM_NUM")" = "AC" ] && ok "恢复逻辑接入后判题仍 AC" || bad "恢复逻辑接入后判题不是 AC"
fi
logs=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/logs")
case "$logs" in *"recovery"*) ok "审计页记录了手动恢复";; *) bad "审计页没有 recovery 记录";; esac

echo "== 12. 用户管理（P9）=="
NORMAL_ID=$(sql "SELECT id FROM user WHERE username='$NORMAL_NAME'")
ADMIN_ID=$(sql "SELECT id FROM user WHERE username='$ADMIN_NAME'")

[ "$(code "" GET /admin/users)" = "401" ] && ok "匿名看用户列表被拒（401）" || bad "匿名看用户列表没有 401"
[ "$(code "$NORMAL_COOKIE" GET /admin/users)" = "403" ] && ok "普通用户看用户列表被拒（403）" || bad "普通用户看用户列表没有 403"

users_page=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/users")
case "$users_page" in *"$NORMAL_NAME"*) ok "管理员能看到用户列表";; *) bad "用户列表里没有测试账号";; esac
case "$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/users?q=$ADMIN_NAME")" in
    *"$NORMAL_NAME"*) bad "按用户名搜索没生效（结果里混进了别人）";;
    *) ok "按用户名搜索生效";;
esac

# 提权 -> 降权
code=$(curl -s -o /dev/null -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/users/$NORMAL_ID/role" -d 'role=1')
[ "$code" = "302" ] && [ "$(sql "SELECT role FROM user WHERE id=$NORMAL_ID")" = "1" ] \
    && ok "可以把普通用户提为管理员" || bad "提权失败（code=$code）"
code=$(curl -s -o /dev/null -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/users/$NORMAL_ID/role" -d 'role=0')
[ "$code" = "302" ] && [ "$(sql "SELECT role FROM user WHERE id=$NORMAL_ID")" = "0" ] \
    && ok "可以把管理员降回普通用户" || bad "降权失败（code=$code）"

# 不能改自己
code=$(curl -s -o /tmp/oj_user_self.txt -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/users/$ADMIN_ID/role" -d 'role=0')
[ "$code" = "400" ] && grep -q "不能修改自己的角色" /tmp/oj_user_self.txt \
    && [ "$(sql "SELECT role FROM user WHERE id=$ADMIN_ID")" = "1" ] \
    && ok "不能修改自己的角色（400 且角色不变）" || bad "改自己没有被拦住（code=$code）"

# 封禁 -> 立即生效 -> 解封
code=$(curl -s -o /dev/null -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/users/$NORMAL_ID/status" -d 'status=1')
[ "$code" = "302" ] && [ "$(sql "SELECT status FROM user WHERE id=$NORMAL_ID")" = "1" ] \
    && ok "可以封禁用户" || bad "封禁失败（code=$code）"

lg=$(curl -s -m 10 -o /tmp/oj_user_login.txt -w '%{http_code}' -X POST "$OJ/login" \
    -H 'Content-Type: application/json' -d "{\"username\":\"$NORMAL_NAME\",\"password\":\"$NORMAL_PASS\"}")
[ "$lg" = "403" ] && grep -q "已被封禁" /tmp/oj_user_login.txt \
    && ok "封禁后登录被拒（403）" || bad "封禁后登录没有被拒（code=$lg）"

[ "$(code "$NORMAL_COOKIE" POST "/judge/1")" = "403" ] \
    && ok "封禁后已登录的 Cookie 立即失效（判题 403）" || bad "封禁后旧 Cookie 仍能判题"

code=$(curl -s -o /dev/null -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/users/$NORMAL_ID/status" -d 'status=0')
[ "$code" = "302" ] && [ "$(sql "SELECT status FROM user WHERE id=$NORMAL_ID")" = "0" ] \
    && ok "可以解封用户" || bad "解封失败（code=$code）"
lg=$(curl -s -m 10 -o /dev/null -w '%{http_code}' -X POST "$OJ/login" \
    -H 'Content-Type: application/json' -d "{\"username\":\"$NORMAL_NAME\",\"password\":\"$NORMAL_PASS\"}")
[ "$lg" = "200" ] && ok "解封后可以正常登录" || bad "解封后登录失败（code=$lg）"

# 强制下线（token_version）：被踢的会话立即 401、账号仍可重新登录、审计留痕
curl -s -m 10 -c /tmp/oj_kick_cookie.txt -o /dev/null -X POST "$OJ/login" \
    -H 'Content-Type: application/json' -d "{\"username\":\"$NORMAL_NAME\",\"password\":\"$NORMAL_PASS\"}"
[ "$(code /tmp/oj_kick_cookie.txt GET /me)" = "200" ] && ok "被踢前会话可用（/me 200）" || bad "被踢前 /me 不是 200"
TV0=$(sql "SELECT token_version FROM user WHERE id=$NORMAL_ID")
code=$(curl -s -o /dev/null -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/users/$NORMAL_ID/kick" -d '')
[ "$code" = "302" ] && [ "$(sql "SELECT token_version FROM user WHERE id=$NORMAL_ID")" = "$((TV0 + 1))" ] \
    && ok "强制下线成功（token_version +1）" || bad "强制下线失败（code=$code）"
[ "$(code /tmp/oj_kick_cookie.txt GET /me)" = "401" ] \
    && ok "被踢后旧 Cookie 立即失效（/me 401）" || bad "被踢后旧 Cookie 仍然可用"
[ "$(sql "SELECT status FROM user WHERE id=$NORMAL_ID")" = "0" ] \
    && ok "强制下线不改变账号状态" || bad "强制下线把账号状态改了"
lg=$(curl -s -m 10 -c "$NORMAL_COOKIE" -o /dev/null -w '%{http_code}' -X POST "$OJ/login" \
    -H 'Content-Type: application/json' -d "{\"username\":\"$NORMAL_NAME\",\"password\":\"$NORMAL_PASS\"}")
[ "$lg" = "200" ] && [ "$(code "$NORMAL_COOKIE" GET /me)" = "200" ] \
    && ok "被踢后可以重新登录（新 Cookie 已接续给后续用例）" || bad "被踢后无法登录（code=$lg）"

code=$(curl -s -o /tmp/oj_kick_self.txt -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/users/$ADMIN_ID/kick" -d '')
[ "$code" = "400" ] && grep -q "不能强制自己下线" /tmp/oj_kick_self.txt \
    && [ "$(code "$ADMIN_COOKIE" GET /admin/users)" = "200" ] \
    && ok "不能强制自己下线（400，管理员会话不受影响）" || bad "踢自己被放行或误伤管理员会话（code=$code）"
code=$(curl -s -o /tmp/oj_kick_404.txt -w '%{http_code}' -b "$ADMIN_COOKIE" -X POST "$OJ/admin/users/999999/kick" -d '')
[ "$code" = "400" ] && grep -q "用户不存在" /tmp/oj_kick_404.txt \
    && ok "踢不存在的用户返回 400" || bad "踢不存在用户没被拦住（code=$code）"

logs=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/logs")
case "$logs" in *"user_role"*) ok "审计记录 user_role";; *) bad "审计没有 user_role";; esac
case "$logs" in *"user_status"*) ok "审计记录 user_status";; *) bad "审计没有 user_status";; esac
case "$logs" in *"user_kick"*) ok "审计记录 user_kick";; *) bad "审计没有 user_kick";; esac

echo "== 13. 审计日志筛选/分页（P10）=="
logf=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/logs?action=user_status")
cnt=$(echo "$logf" | sed -n 's/.*共 \([0-9]\+\) 条.*/\1/p' | head -1)
if [ -n "$cnt" ] && [ "$cnt" -gt 0 ] 2>/dev/null; then
    ok "按动作筛选返回命中结果（$cnt 条）"
else
    bad "按动作筛选结果异常（cnt=${cnt:-空}）"
fi
tbody=$(printf '%s' "$logf" | sed -n '/<tbody>/,/<\/tbody>/p')
case "$tbody" in *"user_role"*) bad "按动作筛选没生效（日志里混进了别的动作）";; *) ok "按动作筛选没混入其他动作";; esac

logf=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/logs?from=2099-01-01")
case "$logf" in *"共 0 条"*) ok "起始日期过滤生效（未来日期 = 0 条）";; *) bad "日期过滤没有生效";; esac
case "$logf" in *"没有符合条件的记录"*) ok "空结果显示空态提示";; *) bad "空结果没有空态提示";; esac

logf=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/logs?admin=nobody_here")
case "$logf" in *"共 0 条"*) ok "按管理员过滤生效";; *) bad "按管理员过滤没有生效";; esac

logf=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/logs?p=999")
pg=$(echo "$logf" | sed -n 's/.*第 \([0-9]\+\) \/ \([0-9]\+\) 页.*/\1 \2/p' | head -1)
if [ -n "$pg" ] && [ "${pg% *}" = "${pg#* }" ]; then
    ok "页码越界被夹回最后一页（$pg）"
else
    bad "页码越界没有被夹住（${pg:-空}）"
fi

echo "== 14. 用户列表筛选/分页（P11）=="
up=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/users")
case "$up" in *"个用户 · 第 1 / "*) ok "用户列表显示总数与页码";; *) bad "用户列表缺少分页信息";; esac
up=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/users?status=1")
case "$up" in *"共 0 个用户"*) ok "按状态筛选生效（无封禁账号时为 0）";; *) bad "按状态筛选没有生效";; esac
up=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/users?p=999")
case "$up" in *"第 1 / "*" 页"*) ok "用户页码越界被夹回";; *) bad "用户页码越界没有被夹住";; esac

echo "== 15. 题目一致性事务化（N2）=="
# 造一个孤儿目录：磁盘上有、problem 表里没有
mkdir -p "$QDIR/998" && echo "1 1" > "$QDIR/998/1.in"
pf=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/problems")
case "$pf" in *"清理孤儿目录"*) ok "有孤儿目录时出现「清理孤儿目录」按钮";; *) bad "有孤儿目录却没有清理按钮";; esac
case "$pf" in *"questions/998/"*) ok "孤儿目录在页面上被点名";; *) bad "页面没有点名孤儿目录";; esac
case "$pf" in *"questions/999/"*) bad "已归档的 999 不该再出现在提示里";; *) ok "已归档的旧孤儿不再提示";; esac

code=$(curl -s -m 10 -o /dev/null -w "%{http_code}" -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/clean-orphans" -d '')
[ "$code" = "302" ] && ok "清理孤儿目录返回 302" || bad "清理孤儿目录返回 $code"
[ -d "$QDIR/998" ] && bad "孤儿目录仍在 questions/ 下" || ok "孤儿目录已从 questions/ 移走"
arch=$(ls -d "$QDIR/_deleted/"orphan-*/998 2>/dev/null | tail -1)
[ -n "$arch" ] && ok "孤儿目录已归档（$arch）" || bad "没有在 _deleted/orphan-* 下找到归档"

pf=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/problems")
case "$pf" in *"questions/998/"*) bad "清理后页面仍在提示孤儿目录";; *) ok "清理后页面不再提示孤儿目录";; esac

# 暂存区不能留垃圾
if [ -d "$QDIR/.staging" ] && [ -n "$(ls -A "$QDIR/.staging" 2>/dev/null)" ]; then
    bad "暂存区残留：$(ls -A "$QDIR/.staging" 2>/dev/null | head -3 | tr '\n' ' ')"
else
    ok "暂存区没有残留"
fi

# 编辑失败必须不落盘：拿一道临时题，把 header.cpp 换成一个同名目录，让第二个文件替换必然失败，
# 再看第一个文件（desc.txt）有没有被回滚。
# （以前这里直接拿 #13 做实验 —— 一旦 chmod 没生效，回归脚本就会把真题目改脏，已改成临时题）
TMP_TITLE="N2回归临时题_$$"
curl -s -m 10 -o /dev/null -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/create" \
    --data-urlencode "title=$TMP_TITLE" --data-urlencode 'star=简单' \
    --data-urlencode 'cpu_limit=1' --data-urlencode 'mem_limit=30000' \
    --data-urlencode 'mode=acm' --data-urlencode 'desc=临时题，用于验证写失败回滚' \
    --data-urlencode 'header=int main(){return 0;}' \
    --data-urlencode 'cases=1 2
---
3'
TMP_NUM=$(sql "SELECT number FROM problem WHERE title='$TMP_TITLE'")
if [ -z "$TMP_NUM" ]; then
    bad "临时题没创建成功，跳过写失败回滚用例"
    TARGET="$QDIR/$TMP_NUM"
else
    ok "临时题创建成功（#${TMP_NUM}）"
fi
TARGET="$QDIR/$TMP_NUM"
sum_before=$(md5sum "$TARGET/desc.txt" 2>/dev/null | md5sum)
# 用一个同名目录占住 header.cpp 的位置：rename/复制过去都会失败（EISDIR/ENOTDIR），
# 这样 apply 的第二步必失败，正好验证"已经替换的 desc.txt 会被清单回滚"。
[ -n "$TMP_NUM" ] && mv "$TARGET/header.cpp" "$TARGET/header.cpp.orig" && mkdir "$TARGET/header.cpp"
[ -n "$TMP_NUM" ] && curl -s -m 20 -o /dev/null -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/$TMP_NUM/update" \
    --data-urlencode 'title=A+B问题' --data-urlencode 'star=简单' \
    --data-urlencode 'cpu_limit=1' --data-urlencode 'mem_limit=30000' \
    --data-urlencode 'mode=acm' --data-urlencode 'desc=回归脚本不该写进去的题面' \
    --data-urlencode "header@$TARGET/header.cpp.orig" \
    --data-urlencode 'cases=1 2
---
3'
sum_after=$(md5sum "$TARGET/desc.txt" 2>/dev/null | md5sum)
[ "$sum_before" = "$sum_after" ] && ok "中途失败后 desc.txt 被回滚，文件保持原样" || bad "编辑失败却改动了文件"
rm -rf "$QDIR/.staging"/* 2>/dev/null
if [ -n "$TMP_NUM" ]; then
    rmdir "$TARGET/header.cpp" 2>/dev/null
    rm -rf "$TARGET"
    sql "DELETE FROM problem WHERE number=$TMP_NUM" >/dev/null 2>&1
    sql "DELETE FROM submission WHERE question_number='$TMP_NUM'" >/dev/null 2>&1
    ok "临时题已清理（#${TMP_NUM}）"
fi

# ---------- 16. 运行指标（N4） ----------
echo "== 16. 运行指标（N4）=="
mp=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/metrics")
case "$mp" in
    *"运行指标"*) ok "指标页渲染成功";;
    *) bad "指标页没有渲染出内容";;
esac
case "$mp" in
    *"判题机"*"待判题"*) ok "指标页包含队列与判题机两块";;
    *) bad "指标页缺少队列/判题机区块";;
esac
case "$mp" in
    *"采集时间"*"连续探活失败"*) ok "指标页带采集时间与探活说明";;
    *) bad "指标页缺少采集时间/探活说明";;
esac
case "$mp" in
    *"采样趋势"*"告警记录"*) ok "指标页包含趋势与告警区（M2-1）";;
    *) bad "指标页缺少趋势/告警区";;
esac
case "$mp" in
    *"近 1 小时判题失败"*"SE / 已判完"*) ok "指标页包含 SE 失败率说明";;
    *) bad "指标页缺少 SE 失败率说明";;
esac
case "$mp" in
    *"活动告警"*"平均等待"*"平均编译"*"最近后端失败"*) ok "指标页包含 D3-b 活动告警/耗时/失败区块";;
    *) bad "指标页缺少 D3-b 新区块";;
esac
case "$mp" in
    *"语言分布"*"终止原因 Top 8"*"磁盘空闲"*) ok "指标页包含分布与判题机资源列";;
    *) bad "指标页缺少分布或判题机资源列";;
esac

mj=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/metrics.json")
if printf '%s' "$mj" | python3 -c '
import json, sys
d = json.load(sys.stdin)
assert isinstance(d["queue"]["pending"], int)
assert isinstance(d["queue"]["judging"], int)
assert d["recent"]["window_sec"] == 3600
assert isinstance(d["recent"]["failed"], int)
assert isinstance(d["recent"]["fail_pct"], int)
assert isinstance(d["machines_online"], int)
assert isinstance(d["machines_total"], int) and d["machines_total"] >= 1
assert d["machines_online"] <= d["machines_total"]
assert isinstance(d["machines"], list) and len(d["machines"]) >= 1
for m in d["machines"]:
    assert isinstance(m["online"], bool) and ":" in m["addr"]
    assert isinstance(m["fail_streak"], int)
    assert isinstance(m["has_stats"], bool)
    assert isinstance(m["disk_free_mb"], int) and isinstance(m["temp_bytes"], int)
    assert isinstance(m["running"], int) and isinstance(m["max_concurrent"], int)
for k in ("avg_wait_ms", "max_wait_ms", "avg_compile_ms", "max_compile_ms",
          "avg_run_wall_ms", "max_run_wall_ms", "requeues", "backend_failures"):
    assert isinstance(d["recent"][k], int)
assert isinstance(d["distributions"], dict)
for k in ("language", "mode", "verdict", "termination"):
    assert isinstance(d["distributions"][k], list)
    for it in d["distributions"][k]:
        assert isinstance(it["key"], str) and isinstance(it["count"], int)
assert isinstance(d["failures"]["total"], int)
assert isinstance(d["failures"]["events"], list)
assert isinstance(d["alerts"], dict)
assert isinstance(d["alerts"]["active"], list)
for k in ("pending_threshold", "offline_threshold", "fail_rate_pct", "fail_min_done", "remind_sec"):
    assert isinstance(d["alerts"]["config"][k], int)
' 2>/dev/null; then
    ok "metrics.json 结构正确（队列/统计/失败率/判题机/D3-b 字段齐全）"
else
    bad "metrics.json 结构不对：$(printf '%s' "$mj" | head -c 120)"
fi

conf_n=$(grep -c ':' "${OJ_SERVICE_CONF:-apps/oj_server/conf/service_machine.conf}")
mach_n=$(printf '%s' "$mj" | python3 -c 'import json,sys;print(len(json.load(sys.stdin)["machines"]))' 2>/dev/null)
[ "$conf_n" = "$mach_n" ] && ok "判题机台数与 conf 一致（$mach_n 台）" || bad "判题机台数不一致：conf=$conf_n json=${mach_n:-?}"

sample_count=$(sql "SELECT COUNT(*) FROM metric_sample")
case "$sample_count" in
    ''|*[!0-9]*) bad "metric_sample 表不可用（返回：${sample_count:-空}）";;
    *) [ "$sample_count" -ge 1 ] && ok "metric_sample 已有采样（$sample_count 条）" \
           || bad "metric_sample 还没有采样，后台采样线程可能没启动";;
esac

code=$(curl -s -m 10 -o /dev/null -w "%{http_code}" "$OJ/admin/metrics")
[ "$code" = "401" ] && ok "匿名访问指标页 401" || bad "匿名访问指标页返回 $code"
code=$(curl -s -m 10 -o /dev/null -w "%{http_code}" -b "$NORMAL_COOKIE" "$OJ/admin/metrics")
[ "$code" = "403" ] && ok "普通用户访问指标页 403" || bad "普通用户访问指标页返回 $code"
code=$(curl -s -m 10 -o /dev/null -w "%{http_code}" -b "$NORMAL_COOKIE" "$OJ/admin/metrics.json")
[ "$code" = "403" ] && ok "普通用户访问 metrics.json 403" || bad "普通用户访问 metrics.json 返回 $code"

# ---------- 17. 题目标签（N5） ----------
echo "== 17. 题目标签（N5）=="
tags_before=$(sql "select IFNULL(tags,'') from problem where number=12")
ef=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/problems/12/edit")
case "$ef" in
    *'name="tags"'*"$tags_before"*) ok "编辑页回填了当前标签（$tags_before）";;
    *) bad "编辑页没有回填标签";;
esac

# 提交带空格、空项、重复的标签：服务端要归一化成"逗号分隔、无空格、去重"
code=$(curl -s -m 20 -o /dev/null -w "%{http_code}" -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/12/update" \
    --data-urlencode 'title=LRU缓存' --data-urlencode 'star=困难' \
    --data-urlencode 'cpu_limit=1' --data-urlencode 'mem_limit=30000' --data-urlencode 'mode=func' \
    --data-urlencode 'tags= 哈希表 , 链表 ,, 设计 ,哈希表 ' \
    --data-urlencode "desc@$QDIR/12/desc.txt" \
    --data-urlencode "header@$QDIR/12/header.cpp" \
    --data-urlencode "tail@$QDIR/12/tail.cpp")
[ "$code" = "302" ] && ok "带空格/重复的标签能保存（302）" || bad "保存标签返回 $code"
now=$(sql "select IFNULL(tags,'') from problem where number=12")
[ "$now" = "哈希表,链表,设计" ] && ok "标签已归一化（space/重复都清掉）" || bad "标签归一化结果不对：$now"
case "$(curl -s -m 10 "$OJ/all_questions?tag=%E9%93%BE%E8%A1%A8")" in
    *"LRU缓存"*) ok "归一化后能被题库按标签筛到";;
    *) bad "归一化后题库筛不到该标签";;
esac

# 单个标签超过 16 字节要拒绝，并且不能把库里的旧值冲掉
code=$(curl -s -m 20 -o /tmp/oj_tag_err.html -w "%{http_code}" -b "$ADMIN_COOKIE" -X POST "$OJ/admin/problems/12/update" \
    --data-urlencode 'title=LRU缓存' --data-urlencode 'star=困难' \
    --data-urlencode 'cpu_limit=1' --data-urlencode 'mem_limit=30000' --data-urlencode 'mode=func' \
    --data-urlencode 'tags=这个标签明显超过十六个字节了' \
    --data-urlencode "desc@$QDIR/12/desc.txt" \
    --data-urlencode "header@$QDIR/12/header.cpp" \
    --data-urlencode "tail@$QDIR/12/tail.cpp")
[ "$code" = "400" ] && ok "超长标签被拒绝（400）" || bad "超长标签没有被拒绝，返回 $code"
if grep -q "过长" /tmp/oj_tag_err.html; then ok "超长标签给出了明确提示"; else bad "超长标签没有提示原因"; fi
[ "$(sql "select IFNULL(tags,'') from problem where number=12")" = "哈希表,链表,设计" ] \
    && ok "校验失败不会改动已有标签" || bad "校验失败却改了库里的标签"

# 复原（这个用例本身改过库）
sql "UPDATE problem SET tags='$tags_before' WHERE number=12" >/dev/null
rm -f /tmp/oj_tag_err.html

# ---------- 13. 题面 Markdown 预览（K4） ----------
echo "== 13. 题面 Markdown 预览 =="
code=$(curl -s -m 10 -o /dev/null -w "%{http_code}" -X POST "$OJ/admin/markdown-preview" \
    -H 'Content-Type: application/json' -d '{"text":"# x"}')
[ "$code" = "401" ] && ok "未登录不能调用预览接口（401）" || bad "预览接口未鉴权，返回 $code"

resp=$(curl -s -m 10 -b "$ADMIN_COOKIE" -X POST "$OJ/admin/markdown-preview" \
    -H 'Content-Type: application/json' \
    -d '{"text":"## 输入格式\n\n一行两个整数\n\n## 示例\n\n```input\n3 4\n```\n\n```output\n7\n```\n\n<script>alert(1)</script>"}')
preview=$(printf '%s' "$resp" | python3 -c '
import json,sys
try:
    d=json.load(sys.stdin)
except Exception:
    print("PARSE_ERROR"); sys.exit()
html=d.get("html","")
print("%s|%s|%s|%s" % (d.get("status"), "<h2>输入格式</h2>" in html,
      "md-sample-input" in html, ("&lt;script>" in html and "<script>" not in html)))
')
[ "$preview" = "0|True|True|True" ] && ok "预览返回渲染后的 HTML，脚本被转义" \
    || bad "预览结果不对：$preview"

code=$(curl -s -m 10 -o /dev/null -w "%{http_code}" -b "$ADMIN_COOKIE" -X POST "$OJ/admin/markdown-preview" \
    -H 'Content-Type: application/json' -d '{"x":1}')
[ "$code" = "400" ] && ok "预览接口拒绝非法请求体（400）" || bad "非法请求体返回 $code"

# ---------- 14. 邮件自检（第 58 轮 C-1） ----------
echo "== 14. 邮件自检 =="
code=$(curl -s -m 10 -o /dev/null -w "%{http_code}" -b "$NORMAL_COOKIE" "$OJ/admin/mail")
[ "$code" = "403" ] && ok "普通用户不能看邮件自检页（403）" || bad "邮件自检页鉴权异常，返回 $code"

code=$(curl -s -m 10 -o /tmp/oj_admin_mail.html -w "%{http_code}" -b "$ADMIN_COOKIE" "$OJ/admin/mail")
[ "$code" = "200" ] && ok "管理员可以打开邮件自检页" || bad "邮件自检页返回 $code"
if grep -q "后台重试队列" /tmp/oj_admin_mail.html && grep -q "当前配置" /tmp/oj_admin_mail.html; then
    ok "页面展示发信配置与重试队列"
else
    bad "页面缺少配置或队列信息"
fi

# 授权码不能出现在页面里：从 mail.conf 取 pass，断言 HTML 不包含
mail_pass=$(sed -n 's/^pass *= *//p' "$MAIL_CONF" | head -1)
if [ -n "$mail_pass" ] && grep -qF "$mail_pass" /tmp/oj_admin_mail.html; then
    bad "邮件自检页泄漏了 SMTP 授权码"
else
    ok "邮件自检页不回显授权码"
fi

code=$(curl -s -m 10 -o /tmp/oj_admin_mail_err.html -w "%{http_code}" -b "$ADMIN_COOKIE" \
    -X POST "$OJ/admin/mail/test" -d 'to=not-an-email')
[ "$code" = "502" ] && ok "非法收件人被拒绝（502）" || bad "非法收件人返回 $code"
if grep -q "收件人邮箱格式不正确" /tmp/oj_admin_mail_err.html; then
    ok "非法收件人给出了可读错误"
else
    bad "非法收件人没有错误提示"
fi

code=$(curl -s -m 10 -o /dev/null -w "%{http_code}" -X POST "$OJ/admin/mail/test" -d 'to=admin01@oj.invalid')
[ "$code" = "401" ] && ok "未登录不能调用测试发信（401）" || bad "测试发信未鉴权，返回 $code"
rm -f /tmp/oj_admin_mail.html /tmp/oj_admin_mail_err.html

echo "============================================================"
echo "  PASS=$PASS  FAIL=$FAIL"
echo "============================================================"
[ "$FAIL" -eq 0 ] || exit 1
