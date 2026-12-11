#!/usr/bin/env bash
# 第 0 批安全回归：长输入、请求体上限、题库分页脚本。
# 只读探测，不修改数据库；需要 oj_server 已在 8080 运行。
set -u

BASE="${OJ_BASE:-http://127.0.0.1:8080}"
COOKIE="$(mktemp /tmp/oj_sec_cookie.XXXXXX)"
BODY="$(mktemp /tmp/oj_sec_body.XXXXXX)"
trap 'rm -f "$COOKIE" "$BODY"' EXIT

pass=0
fail=0
ok() { echo "PASS $1"; pass=$((pass + 1)); }
bad() { echo "FAIL $1"; fail=$((fail + 1)); }

code() {
    curl -s -o /dev/null -w '%{http_code}' "$@"
}

# 1. 超长账号在入口被拒绝，不进入 SQL/哈希
long_account="$(printf 'a%.0s' $(seq 1 300))"
got="$(code -X POST "$BASE/login" -H 'Content-Type: application/json' \
    --data "{\"username\":\"$long_account\",\"password\":\"Test12345\"}")"
[ "$got" = "400" ] && ok "300 字节账号登录返回 400" || bad "300 字节账号登录返回 $got"

# 2. 超长管理端搜索词不崩溃（截断后正常渲染；500 视为失败）
got="$(curl -s -o /dev/null -w '%{http_code}' -c "$COOKIE" -X POST "$BASE/login" \
    -H 'Content-Type: application/json' --data '{"username":"admin01","password":"Test12345"}')"
if [ "$got" = "200" ]; then
    long_q="$(printf 'b%.0s' $(seq 1 300))"
    got="$(curl -s -o /dev/null -w '%{http_code}' -b "$COOKIE" \
        --get --data-urlencode "q=$long_q" "$BASE/admin/users")"
    [ "$got" = "200" ] && ok "300 字节管理搜索返回 200" || bad "300 字节管理搜索返回 $got"
else
    bad "admin01 登录失败（$got），跳过管理搜索用例"
fi

# 3. 超过 1MB 的请求体由 httplib 返回 413
head -c 2000000 /dev/zero | tr '\0' 'a' >"$BODY"
got="$(code -X POST "$BASE/forum/post" \
    -H 'Content-Type: application/x-www-form-urlencoded' --data-binary "@$BODY")"
[ "$got" = "413" ] && ok "2MB 请求体返回 413" || bad "2MB 请求体返回 $got"

# 4. all_questions 引用了 pager.js
if curl -s "$BASE/all_questions" | grep -q 'src="/pager.js"'; then
    ok "all_questions 已引入 pager.js"
else
    bad "all_questions 未引入 pager.js"
fi

echo "----"
echo "PASS=$pass FAIL=$fail"
[ "$fail" -eq 0 ]
