#!/bin/bash
# M4-1 用户主页回归（自包含，不依赖邮件/验证码/登录态）
#
# 覆盖 14 项：主页 200/类型、标题、四个统计口径、最近提交与 pending 展示、
#           窗口外提交仍在最近列表、热力图结构与分级、空用户、404、
#           隐私不泄露、题目标题 XSS 转义。
# 用法：bash scripts/test/profile_regression.sh
# 前提：oj_server 在 $OJ_BASE（默认 http://127.0.0.1:8080），数据库连接见 db_env.sh。
set -u

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BASE="${OJ_BASE:-http://127.0.0.1:8080}"
. "$ROOT/scripts/test/db_env.sh"

PASS=0; FAIL=0
ok()   { PASS=$((PASS+1)); printf '[ OK ] %s\n' "$1"; }
bad()  { FAIL=$((FAIL+1)); printf '[FAIL] %s\n' "$1"; }
item() { ITEM_NAME="$1"; ITEM_BAD=0; }
sub()  { if [ "$2" = "$3" ]; then :; else ITEM_BAD=1; printf '       - %s（期望 %s，实际 %s）\n' "$1" "$3" "$2"; fi; }
subq() { if [ "$2" = "0" ]; then :; else ITEM_BAD=1; printf '       - %s\n' "$1"; fi; }
finish(){ if [ "$ITEM_BAD" -eq 0 ]; then ok "$ITEM_NAME"; else bad "$ITEM_NAME"; fi; }

U1=profiletest; U2=profileempty; U3=profilebanned
TODAY=$(date +%F)
YESTERDAY=$(date -d 'yesterday' +%F)
D3=$(date -d '3 days ago' +%F)
D10=$(date -d '10 days ago' +%F)
D400=$(date -d '400 days ago' +%F)
TMP=/tmp/oj_profile_check.$$
PAGE="$TMP.html"

cleanup() {
    local ids
    ids=$(mysql_oj -N -B -e "SELECT id FROM user WHERE username IN ('$U1','$U2','$U3')" 2>/dev/null | tr '\n' ',' | sed 's/,$//')
    if [ -n "$ids" ]; then
        mysql_oj -N -B -e "DELETE FROM submission WHERE user_id IN ($ids)" 2>/dev/null
        mysql_oj -N -B -e "DELETE FROM user_identity WHERE user_id IN ($ids)" 2>/dev/null
        mysql_oj -N -B -e "DELETE FROM email_token WHERE user_id IN ($ids)" 2>/dev/null
        mysql_oj -N -B -e "DELETE FROM revoked_token WHERE user_id IN ($ids)" 2>/dev/null
        mysql_oj -N -B -e "DELETE FROM user WHERE id IN ($ids)" 2>/dev/null
    fi
    mysql_oj -N -B -e "DELETE FROM submission WHERE question_number='9901'" 2>/dev/null
    mysql_oj -N -B -e "DELETE FROM problem WHERE number=9901" 2>/dev/null
    rm -f "$PAGE"
}
trap cleanup EXIT

curl -s -m 3 -o /dev/null "$BASE/all_questions" || { echo "[STOP] $BASE 不可达"; exit 1; }
cleanup >/dev/null 2>&1   # 幂等：清掉上次中断可能留下的同名用户/临时题

mysql_oj -N -B -e "INSERT INTO user (username,password_hash,role,status) VALUES
    ('$U1','-',0,0),
    ('$U2','-',0,0),
    ('$U3','-',0,1)" 2>/dev/null || { echo "[STOP] 造用户失败"; exit 1; }
UID1=$(mysql_oj -N -B -e "SELECT id FROM user WHERE username='$U1'")
# 邮箱只落 user_identity，用来验证主页不会把它渲染出来
mysql_oj -N -B -e "INSERT INTO user_identity (user_id,type,value,verified,is_primary) VALUES
    ($UID1,'email','$U1@example.com',1,1)" 2>/dev/null

# 固定造数：口径见 docs/M4-1-user-home-design.md §11.1
mysql_oj -N -B <<SQL 2>/dev/null || { echo "[STOP] 造提交失败"; exit 1; }
INSERT INTO submission (user_id,question_number,verdict,status,reason,cpu_limit,mem_limit,time_ms,memory_kb,state,code,stdout,stderr,truncated,create_time) VALUES
  ($UID1,'13','AC',0,'',1,30000,12,3400,'done','','','',0,'$TODAY 09:00:00'),
  ($UID1,'13','WA',0,'',1,30000, 8,3400,'done','','','',0,'$YESTERDAY 10:00:00'),
  ($UID1,'14','AC',0,'',1,30000,10,3400,'done','','','',0,'$D3 11:00:00'),
  ($UID1,'15','CE',0,'',1,30000, 0,   0,'done','','','',0,'$D10 12:00:00'),
  ($UID1,'17','AC',0,'',1,30000, 9,3400,'done','','','',0,'$D400 09:00:00'),
  ($UID1,'16','',0,'',1,30000, 0,   0,'pending','','','',0,'$TODAY 10:00:00'),
  ($UID1,'TESTQ','AC',0,'',1,30000, 1, 100,'done','','','',0,'$TODAY 11:00:00');
SQL
PENDING_ID=$(mysql_oj -N -B -e "SELECT id FROM submission WHERE user_id=$UID1 AND question_number='16' ORDER BY id DESC LIMIT 1")

echo "== 1) 主页 200 + Content-Type"
item "主页 200 且 Content-Type 为 text/html"
code=$(curl -s -m 5 -o "$PAGE" -w '%{http_code}' "$BASE/user/$U1")
ct=$(curl -s -m 5 -o /dev/null -w '%{content_type}' "$BASE/user/$U1")
sub "状态码" "$code" "200"
case "$ct" in text/html*) : ;; *) ITEM_BAD=1; printf '       - Content-Type（实际 %s）\n' "$ct" ;; esac
finish

echo "== 2) 标题与用户名"
item "页面标题为“profiletest 的主页”"
grep -q "<title>$U1 的主页 · OnlineJudge</title>" "$PAGE"
subq "缺少预期 <title>" "$?"
grep -q 'class="role-badge">普通用户' "$PAGE"
subq "缺少普通用户徽章" "$?"
finish

echo "== 3) 已解决 = 3"
item "已解决统计 = 3"
NUMS=$(grep -o '<p class="num">[^<]*</p>' "$PAGE" | sed 's/<[^>]*>//g')
sub "已解决" "$(printf '%s\n' "$NUMS" | sed -n '1p')" "3"
finish

echo "== 4) 通过率 = 75%"
item "通过率 = 75%"
sub "通过率" "$(printf '%s\n' "$NUMS" | sed -n '2p')" "75%"
finish

echo "== 5) 提交次数 = 6（窗口外 400 天前仍计入）"
item "提交次数 = 6"
sub "提交次数" "$(printf '%s\n' "$NUMS" | sed -n '3p')" "6"
finish

echo "== 6) 尝试题数 = 4"
item "尝试题数 = 4"
grep -q '尝试过 4 道题' "$PAGE"
subq "缺少“尝试过 4 道题”" "$?"
finish

echo "== 7) 最近提交 6 条，首条 pending 显示“判题中”"
item "最近提交 6 条且首条为 pending"
ROWS=$(grep -c 'class="idlink"' "$PAGE")
FIRST=$(grep -o '/submission/[0-9]*' "$PAGE" | head -1 | grep -o '[0-9]*')
sub "条数" "$ROWS" "6"
sub "首条提交号" "$FIRST" "$PENDING_ID"
grep -q '判题中' "$PAGE"
subq "pending 未显示“判题中”" "$?"
finish

echo "== 8) 窗口外（400 天前）提交仍在最近列表"
item "最近提交含 400 天前的 q17"
grep -q 'href="/question/17"' "$PAGE"
subq "未找到 q17 链接" "$?"
finish

echo "== 9) 热力图结构：365 有效日 + 6 补位 + 365 tooltip"
item "热力图结构正确"
CELLS=$(grep -o 'data-date="' "$PAGE" | wc -l | tr -d ' ')
PADS=$(grep -o 'data-pad="1"' "$PAGE" | wc -l | tr -d ' ')
TITLES=$(grep -o '<title>[0-9]\{4\}-' "$PAGE" | wc -l | tr -d ' ')
sub "有效日格子" "$CELLS" "365"
sub "补位格" "$PADS" "6"
sub "tooltip" "$TITLES" "365"
finish

echo "== 10) 热力图分级：今日 2 次→l1；无 l4"
item "热力图分级符合口径"
grep -q "data-date=\"$TODAY\" data-count=\"2\"" "$PAGE"
subq "今日计数不是 2" "$?"
TODAY_L1=$(grep -o "class=\"h-l1\"[^>]*data-date=\"$TODAY\"" "$PAGE" | wc -l | tr -d ' ')
L4=$(grep -o 'class="h-l4" x=' "$PAGE" | wc -l | tr -d ' ')
sub "今日 l1 格数" "$TODAY_L1" "1"
sub "l4 格数" "$L4" "0"
finish

echo "== 11) 空用户：200 + 空态 + 通过率 —"
item "空用户页面正确"
code=$(curl -s -m 5 -o "$PAGE" -w '%{http_code}' "$BASE/user/$U2")
sub "状态码" "$code" "200"
grep -q '还没有提交过' "$PAGE"
subq "缺少空态文案" "$?"
grep -q 'class="num">—' "$PAGE"
subq "通过率未显示 —" "$?"
ZEROS=$(grep -o '<p class="num">[^<]*</p>' "$PAGE" | sed 's/<[^>]*>//g' | grep -c '^0$')
sub "0 值统计卡" "$ZEROS" "3"
finish

echo "== 12) 不存在 / 封禁 → 404"
item "不存在与封禁用户均 404"
code=$(curl -s -m 5 -o "$PAGE" -w '%{http_code}' "$BASE/user/nobody12345")
sub "不存在用户" "$code" "404"
grep -q '用户不存在' "$PAGE"
subq "404 文案缺失" "$?"
code=$(curl -s -m 5 -o /dev/null -w '%{http_code}' "$BASE/user/$U3")
sub "封禁用户" "$code" "404"
finish

echo "== 13) 隐私：不渲染邮箱/密码哈希/token_version"
item "页面不泄露敏感字段"
LEAK=0
grep -q "@example.com" "$PAGE" && LEAK=1
grep -q 'password_hash' "$PAGE" && LEAK=1
grep -q 'token_version' "$PAGE" && LEAK=1
subq "页面含 email/password_hash/token_version" "$([ "$LEAK" -eq 0 ] && echo 0 || echo 1)"
finish

echo "== 14) 题目标题 XSS 转义"
item "题目标题已转义"
mysql_oj -N -B -e "INSERT INTO problem (number,title,star,mode) VALUES (9901,'<b>x</b>','简单','func')" 2>/dev/null
mysql_oj -N -B -e "INSERT INTO submission (user_id,question_number,verdict,status,reason,cpu_limit,mem_limit,time_ms,memory_kb,state,code,stdout,stderr,truncated,create_time) VALUES ($UID1,'9901','AC',0,'',1,30000,5,3400,'done','','','',0,'$TODAY 12:00:00')" 2>/dev/null
curl -s -m 5 -o "$PAGE" "$BASE/user/$U1"
grep -q '&lt;b&gt;x&lt;/b&gt;' "$PAGE"
subq "标题未转义（期望 &lt;b&gt;x&lt;/b&gt;）" "$?"
grep -q '<b>x</b>' "$PAGE"
if [ "$?" -eq 0 ]; then ITEM_BAD=1; printf '       - 页面存在未转义 <b>\n'; fi
finish

echo "----------------------------------------"
printf 'PASS=%d FAIL=%d（共 14 项）\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ] && exit 0 || exit 1
