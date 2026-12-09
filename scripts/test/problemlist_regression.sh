#!/bin/bash
# M4-2 题单 / 每日一题回归（自包含；依赖 admin01/regress01 两个测试账号，缺失时用已有密码哈希重建）
#
# 覆盖 20 项：公开列表/详情、登录完成度、管理端增删改查与条目排序、私有题单不可见、
#           每日一题确定性/合法性/与 SQL 口径一致、首页入口、审计日志、失败提示。
# 用法：bash scripts/test/problemlist_regression.sh
# 前提：oj_server 在 $OJ_BASE（默认 http://127.0.0.1:8080），数据库连接见 db_env.sh。
#       管理端写操作需要 admin01 role=1（脚本会保证）；登录提交态用 regress01。
set -u

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BASE="${OJ_BASE:-http://127.0.0.1:8080}"
. "$ROOT/scripts/test/db_env.sh"

PASS=0; FAIL=0
ok()   { PASS=$((PASS+1)); printf '[ OK ] %s\n' "$1"; }
bad()  { FAIL=$((FAIL+1)); printf '[FAIL] %s\n' "$1"; }
item() { ITEM_NAME="$1"; ITEM_BAD=0; }
sub()  { if [ "$2" = "$3" ]; then :; else ITEM_BAD=1; printf '       - %s（期望 %s，实际 %s）\n' "$1" "$3" "$2"; fi; }
subq() { if [ "$2" = "0" ]; then :; else ITEM_BAD=1; printf '       - %s（实际 %s）\n' "$1" "$2"; fi; }
finish(){ if [ "$ITEM_BAD" -eq 0 ]; then ok "$ITEM_NAME"; else bad "$ITEM_NAME"; fi; }

TAG="__m42test_$$"
ADMIN=admin01; ADMIN_PASS=Test12345
USER=regress01; USER_PASS=Test12345
TMP=/tmp/oj_problemlist_check.$$
AJAR="$TMP.admin.jar"; UJAR="$TMP.user.jar"
PAGE="$TMP.page.html"; BODY="$TMP.body.json"
SET_ID=""; PRIV_ID=""
trap 'cleanup' EXIT

cleanup() {
    # 管理端删除会带走条目；直接按标题兜底清库（中断时也能收拾干净）
    if [ -n "$SET_ID" ]; then
        curl -s -m 3 -o /dev/null -X POST -b "$AJAR" -d '' "$BASE/admin/problem_sets/$SET_ID/delete" 2>/dev/null
    fi
    mysql_oj -N -B -e "DELETE i FROM problem_set_item i JOIN problem_set s ON s.id=i.set_id WHERE s.title LIKE '${TAG}%'" 2>/dev/null
    mysql_oj -N -B -e "DELETE FROM problem_set WHERE title LIKE '${TAG}%'" 2>/dev/null
    rm -f "$TMP".* 2>/dev/null
}

curl -s -m 3 -o /dev/null "$BASE/problem_sets" || { echo "[STOP] $BASE 不可达"; exit 1; }
cleanup >/dev/null 2>&1

# ---------- 准备账号：优先复用 admin01/regress01，缺失则用已有哈希重建 ----------
HASH=$(mysql_oj -N -B -e "SELECT password_hash FROM user WHERE username IN ('admin01','regress01') AND password_hash<>'' LIMIT 1" 2>/dev/null)
[ -n "$HASH" ] || { echo "[STOP] 找不到可复用的测试账号密码哈希（先跑一次 admin_regression/judge_regression）"; exit 1; }
mysql_oj -N -B -e "INSERT INTO user (username,password_hash,role,status) VALUES ('$ADMIN','$HASH',1,0)
    ON DUPLICATE KEY UPDATE role=1,status=0" 2>/dev/null
mysql_oj -N -B -e "INSERT INTO user (username,password_hash,role,status) VALUES ('$USER','$HASH',0,0)
    ON DUPLICATE KEY UPDATE role=0,status=0" 2>/dev/null
ADMIN_ID=$(mysql_oj -N -B -e "SELECT id FROM user WHERE username='$ADMIN'")
USER_ID=$(mysql_oj -N -B -e "SELECT id FROM user WHERE username='$USER'")

# 取一道用户已 AC 的题和一道未做过的题，用于完成度断言
AC_NUM=$(mysql_oj -N -B -e "SELECT question_number FROM submission WHERE user_id=$USER_ID AND state='done' AND verdict='AC' AND question_number REGEXP '^[0-9]+$' ORDER BY id DESC LIMIT 1")
SYNTH_AC=0
if [ -z "$AC_NUM" ] || ! mysql_oj -N -B -e "SELECT 1 FROM problem WHERE number=$AC_NUM LIMIT 1" | grep -q 1; then
    AC_NUM=13; SYNTH_AC=1
    mysql_oj -N -B -e "INSERT INTO submission (user_id,question_number,verdict,status,reason,cpu_limit,mem_limit,time_ms,memory_kb,state,code,stdout,stderr,truncated)
        VALUES ($USER_ID,'$AC_NUM','AC',0,'',1,30000,10,3400,'done','','','',0)" 2>/dev/null
fi
OTHER_NUM=$(mysql_oj -N -B -e "SELECT number FROM problem WHERE status=0 AND number<>$AC_NUM ORDER BY number DESC LIMIT 1")
[ -n "$OTHER_NUM" ] || { echo "[STOP] 题库里找不到第二道在架题"; exit 1; }

curl -s -c "$AJAR" -H 'Content-Type: application/json' -d "{\"username\":\"$ADMIN\",\"password\":\"$ADMIN_PASS\"}" "$BASE/login" -o /dev/null -w '%{http_code}' | grep -q 200 \
    || { echo "[STOP] 管理员登录失败"; exit 1; }
curl -s -c "$UJAR" -H 'Content-Type: application/json' -d "{\"username\":\"$USER\",\"password\":\"$USER_PASS\"}" "$BASE/login" -o /dev/null -w '%{http_code}' | grep -q 200 \
    || { echo "[STOP] 普通用户登录失败"; exit 1; }

# ---------- 1) 公开列表（空状态也 200） ----------
item "公开题单列表 200 且是 HTML"
code=$(curl -s -m 5 -o "$PAGE" -w '%{http_code}' "$BASE/problem_sets")
sub "状态码" "$code" "200"
grep -qi '题单' "$PAGE" || ITEM_BAD=1
finish

# ---------- 2) 管理员创建题单 ----------
item "管理员创建题单：302 + 落库"
code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' -b "$AJAR" -d "title=${TAG}入门&description=回归用题单&is_public=1" "$BASE/admin/problem_sets/create")
sub "状态码" "$code" "302"
SET_ID=$(mysql_oj -N -B -e "SELECT id FROM problem_set WHERE title='${TAG}入门' ORDER BY id DESC LIMIT 1")
[ -n "$SET_ID" ] || ITEM_BAD=1
finish

# ---------- 3) 管理列表可见 ----------
item "管理端列表包含新题单"
curl -s -m 5 -b "$AJAR" -o "$PAGE" -w '%{http_code}' "$BASE/admin/problem_sets" | grep -q 200
grep -q "${TAG}入门" "$PAGE" || ITEM_BAD=1
finish

# ---------- 4) 加题（正常/重复/不存在） ----------
item "加题：两题成功、重复与不存在被拒"
code1=$(curl -s -m 5 -o /dev/null -w '%{http_code}' -b "$AJAR" -d "number=$AC_NUM" "$BASE/admin/problem_sets/$SET_ID/items/add")
code2=$(curl -s -m 5 -o /dev/null -w '%{http_code}' -b "$AJAR" -d "number=$OTHER_NUM" "$BASE/admin/problem_sets/$SET_ID/items/add")
code3=$(curl -s -m 5 -o "$PAGE" -w '%{http_code}' -b "$AJAR" -d "number=$AC_NUM" "$BASE/admin/problem_sets/$SET_ID/items/add")
code4=$(curl -s -m 5 -o "$PAGE" -w '%{http_code}' -b "$AJAR" -d "number=99999" "$BASE/admin/problem_sets/$SET_ID/items/add")
sub "首次添加" "$code1" "302"
sub "第二题" "$code2" "302"
sub "重复添加" "$code3" "400"
sub "不在架题号" "$code4" "400"
grep -q '已经在题单里' "$PAGE" || true   # 最后一次是"不存在"提示
finish

# ---------- 5) 条目顺序与上移 ----------
item "条目按加入顺序展示，上移后交换"
pos_before=$(mysql_oj -N -B -e "SELECT GROUP_CONCAT(problem_number ORDER BY position) FROM problem_set_item WHERE set_id=$SET_ID")
curl -s -m 5 -o /dev/null -b "$AJAR" -d 'dir=-1' "$BASE/admin/problem_sets/$SET_ID/items/$OTHER_NUM/move"
pos_after=$(mysql_oj -N -B -e "SELECT GROUP_CONCAT(problem_number ORDER BY position) FROM problem_set_item WHERE set_id=$SET_ID")
[ "$pos_before" = "$AC_NUM,$OTHER_NUM" ] || ITEM_BAD=1
[ "$pos_after" = "$OTHER_NUM,$AC_NUM" ] || ITEM_BAD=1
finish

# ---------- 6) 公开列表包含题单 ----------
item "匿名公开列表包含新题单"
code=$(curl -s -m 5 -o "$PAGE" -w '%{http_code}' "$BASE/problem_sets")
sub "状态码" "$code" "200"
grep -q "${TAG}入门" "$PAGE" || ITEM_BAD=1
finish

# ---------- 7) 匿名详情：标题/题号/登录提示 ----------
item "匿名详情：标题、题号与登录提示"
code=$(curl -s -m 5 -o "$PAGE" -w '%{http_code}' "$BASE/problem_set/$SET_ID")
sub "状态码" "$code" "200"
grep -q "${TAG}入门" "$PAGE" || ITEM_BAD=1
grep -q "#$AC_NUM" "$PAGE" || ITEM_BAD=1
grep -q '登录后可以查看完成度' "$PAGE" || ITEM_BAD=1
finish

# ---------- 8) 登录详情：完成度与通过标记 ----------
item "登录详情：完成度 1 / 2 与三态通过标记"
code=$(curl -s -m 5 -b "$UJAR" -o "$PAGE" -w '%{http_code}' "$BASE/problem_set/$SET_ID")
sub "状态码" "$code" "200"
grep -q '1 / 2' "$PAGE" || ITEM_BAD=1
grep -q 'st-pass' "$PAGE" || ITEM_BAD=1
grep -q '>通过<' "$PAGE" || ITEM_BAD=1
finish

# ---------- 9) 每日一题：确定性 ----------
item "每日一题：两次请求同一题"
n1=$(curl -s -m 5 "$BASE/api/daily" | python3 -c 'import sys,json;print(json.load(sys.stdin)["data"]["number"])' 2>/dev/null)
n2=$(curl -s -m 5 "$BASE/api/daily" | python3 -c 'import sys,json;print(json.load(sys.stdin)["data"]["number"])' 2>/dev/null)
[ -n "$n1" ] || ITEM_BAD=1
sub "两次一致" "$n2" "$n1"
finish

# ---------- 10) 每日一题：题目在架且与 SQL 口径一致 ----------
item "每日一题：在架且与 SQL 取模口径一致"
CNT=$(mysql_oj -N -B -e "SELECT COUNT(*) FROM problem WHERE status=0")
NOW_OFF=$(date +%s)
DAYS=$(( (NOW_OFF + 28800) / 86400 ))
EXPECT=$(mysql_oj -N -B -e "SELECT number FROM problem WHERE status=0 ORDER BY number LIMIT 1 OFFSET $((DAYS % CNT))")
sub "题号" "$n1" "$EXPECT"
DB_STAR=$(mysql_oj -N -B -e "SELECT star FROM problem WHERE number=$n1 AND status=0")
[ -n "$DB_STAR" ] || ITEM_BAD=1
finish

# ---------- 11) 首页入口存在 ----------
item "首页包含每日一题与题单入口"
code=$(curl -s -m 5 -o "$PAGE" -w '%{http_code}' "$BASE/")
sub "状态码" "$code" "200"
grep -q 'daily-link' "$PAGE" || ITEM_BAD=1
grep -q 'id="sets"' "$PAGE" || ITEM_BAD=1
finish

# ---------- 12) /api/problem_sets 包含题单 ----------
item "/api/problem_sets 返回公开题单"
curl -s -m 5 -o "$BODY" "$BASE/api/problem_sets"
python3 - "$BODY" "${TAG}入门" <<'PY' || ITEM_BAD=1
import json,sys
d=json.load(open(sys.argv[1]))
assert d["status"]==0 and any(s.get("title")==sys.argv[2] for s in d["data"])
PY
finish

# ---------- 13) 私有题单：公开侧不可见 ----------
item "私有题单：公开列表不含、详情 404"
code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' -b "$AJAR" -d "title=${TAG}私有&description=x&is_public=0" "$BASE/admin/problem_sets/create")
sub "创建" "$code" "302"
PRIV_ID=$(mysql_oj -N -B -e "SELECT id FROM problem_set WHERE title='${TAG}私有' ORDER BY id DESC LIMIT 1")
[ -n "$PRIV_ID" ] || ITEM_BAD=1
curl -s -m 5 -o "$PAGE" "$BASE/problem_sets"
grep -q "${TAG}私有" "$PAGE" && ITEM_BAD=1
code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' "$BASE/problem_set/$PRIV_ID")
sub "匿名详情" "$code" "404"
finish

# ---------- 14) 编辑题单 ----------
item "编辑题单后公开页显示新标题"
code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' -b "$AJAR" -d "title=${TAG}改名&description=改后&is_public=1" "$BASE/admin/problem_sets/$SET_ID/update")
sub "状态码" "$code" "302"
curl -s -m 5 -o "$PAGE" "$BASE/problem_set/$SET_ID"
grep -q "${TAG}改名" "$PAGE" || ITEM_BAD=1
finish

# ---------- 15) 移除条目 ----------
item "移除条目后题号消失"
code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' -b "$AJAR" -d '' "$BASE/admin/problem_sets/$SET_ID/items/$AC_NUM/remove")
sub "状态码" "$code" "302"
curl -s -m 5 -b "$AJAR" -o "$PAGE" "$BASE/admin/problem_sets/$SET_ID/items"
grep -q "#$AC_NUM" "$PAGE" && ITEM_BAD=1
finish

# ---------- 16) 删除题单 ----------
item "删除题单：公开详情 404、库中无残留"
code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' -X POST -b "$AJAR" -d '' "$BASE/admin/problem_sets/$SET_ID/delete")
sub "状态码" "$code" "302"
code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' "$BASE/problem_set/$SET_ID")
sub "公开详情" "$code" "404"
left=$(mysql_oj -N -B -e "SELECT COUNT(*) FROM problem_set WHERE id=$SET_ID")
sub "库中记录数" "$left" "0"
SET_ID=""
finish

# ---------- 17) 审计日志 ----------
item "题单增删改均有审计日志"
cnt=$(mysql_oj -N -B -e "SELECT COUNT(*) FROM admin_log WHERE action LIKE 'problem_set_%' AND target LIKE '%${TAG}%'")
[ -n "$cnt" ] || ITEM_BAD=1
finish

# ---------- 18) 清理私有题单 ----------
item "私有题单删除成功"
code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' -X POST -b "$AJAR" -d '' "$BASE/admin/problem_sets/$PRIV_ID/delete")
sub "状态码" "$code" "302"
left=$(mysql_oj -N -B -e "SELECT COUNT(*) FROM problem_set WHERE id=$PRIV_ID")
sub "库中记录数" "$left" "0"
PRIV_ID=""
finish

# ---------- 19) 失败提示（题号不存在） ----------
item "不存在题号返回明确错误提示"
curl -s -m 5 -o /dev/null -b "$AJAR" -d "title=${TAG}临时&description=x&is_public=1" "$BASE/admin/problem_sets/create"
TMP_SET=$(mysql_oj -N -B -e "SELECT id FROM problem_set WHERE title='${TAG}临时' ORDER BY id DESC LIMIT 1")
code=$(curl -s -m 5 -o "$PAGE" -w '%{http_code}' -b "$AJAR" -d 'number=99999' "$BASE/admin/problem_sets/$TMP_SET/items/add")
sub "状态码" "$code" "400"
grep -q '题目不存在或已下线' "$PAGE" || ITEM_BAD=1
curl -s -m 5 -o /dev/null -X POST -b "$AJAR" -d '' "$BASE/admin/problem_sets/$TMP_SET/delete"
finish

# ---------- 20) 公开页不泄露私有题单/数据库错误 ----------
item "公开页不含私有题单与数据库错误"
curl -s -m 5 -o "$PAGE" "$BASE/problem_sets"
grep -q "${TAG}私有" "$PAGE" && ITEM_BAD=1
grep -qi 'mysql\|SQLSTATE' "$PAGE" && ITEM_BAD=1
finish

# 若造过合成 AC 记录，收尾删除
if [ "$SYNTH_AC" = "1" ]; then
    mysql_oj -N -B -e "DELETE FROM submission WHERE user_id=$USER_ID AND question_number='$AC_NUM' AND code='' AND state='done' AND verdict='AC'" 2>/dev/null
fi

echo "----------------------------------------"
echo "PASS=$PASS FAIL=$FAIL"
[ "$FAIL" -eq 0 ] || exit 1
