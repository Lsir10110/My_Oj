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
#
# 用法：
#   ./test/admin_regression.sh
#
# 前置：oj_server 监听 8080；本机 mysql 可用（脚本要改测试账号的 role）
# 说明：脚本会创建 admin01 测试账号并把它设为管理员；退出时若中途失败也会把 role 恢复成 1
# ============================================================
set -u

cd "$(dirname "$0")/.." || exit 1

OJ="http://127.0.0.1:8080"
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
sql() { mysql -uoj -poj123456 -D l_oj -N -B -e "$1" 2>/dev/null; }

# 无论脚本怎么退出，都别把测试账号留在"普通用户"状态（否则下次跑要先手工改库）
cleanup() {
    sql "UPDATE user SET role=1 WHERE username='$ADMIN_NAME';" >/dev/null 2>&1
    rmdir oj_server/questions/999 2>/dev/null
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
    echo "  [FAIL] oj_server(8080) 未响应，请先启动：cd oj_server && ./oj_server"
    exit 1
fi
ok "oj_server 8080 可达"

echo "== 1. 准备账号 =="
for pair in "$ADMIN_NAME:$ADMIN_PASS" "$NORMAL_NAME:$NORMAL_PASS"; do
    u=${pair%%:*}; p=${pair##*:}
    curl -s -m 5 -o /dev/null -X POST "$OJ/register" -H 'Content-Type: application/json' \
         -d "{\"username\":\"$u\",\"password\":\"$p\"}"   # 已存在返回 1002，忽略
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
[ "$db_count" = "13" ] && ok "problem 表在线题目 13 条" || bad "problem 表在线题目 $db_count 条（期望 13）"

page=$(curl -s -m 10 "$OJ/all_questions")
links=$(printf '%s' "$page" | grep -o '/question/[0-9]\+' | sort -u | wc -l | tr -d ' ')
[ "$links" = "13" ] && ok "题库页渲染出 13 道题（元数据来自库、正文来自文件）" || bad "题库页只有 $links 道题"

acm_mode=$(sql "select mode from problem where number=13")
[ "$acm_mode" = "acm" ] && ok "第 13 题 mode=acm 已入库" || bad "第 13 题 mode=$acm_mode（期望 acm）"

body=$(curl -s -m 10 "$OJ/question/1")
case "$body" in *"判断回文数"*) ok "题目详情页仍能读到题目与题面";; *) bad "题目详情页异常（正文可能没读到）";; esac

echo "== 6. 题目管理列表 + 一致性自检（P3）=="
page=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/problems")
case "$page" in *"共 13 道题"*) ok "列表页统计到 13 道题";; *) bad "列表页统计异常";; esac

rows=$(printf '%s' "$page" | grep -o '/question/[0-9]\+' | sort -u | wc -l | tr -d ' ')
[ "$rows" = "13" ] && ok "13 行都能链回题目页" || bad "列表只渲染了 $rows 行"

case "$page" in *"一致性检查通过"*) ok "磁盘与数据库一致（无缺文件）";; *) bad "一致性自检报了问题";; esac
case "$page" in *"3 组"*) ok "ACM 题显示用例组数";; *) bad "ACM 题用例列异常";; esac
case "$page" in *"迁移漏题"*) bad "旧清单里有题没进 problem 表";; *) ok "无迁移漏题";; esac

# 造一个孤儿目录：questions/999 有目录但库里没有这道题 → 自检必须报出来
mkdir -p oj_server/questions/999
page=$(curl -s -m 10 -b "$ADMIN_COOKIE" "$OJ/admin/problems")
case "$page" in *"孤儿目录"*) ok "孤儿目录被自检发现";; *) bad "孤儿目录没被发现";; esac
rmdir oj_server/questions/999 2>/dev/null

echo "============================================================"
echo "  PASS=$PASS  FAIL=$FAIL"
echo "============================================================"
[ "$FAIL" -eq 0 ] || exit 1
