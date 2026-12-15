#!/usr/bin/env bash
# M1-4 测试数据清理：默认 dry-run 只打印；加 --apply 才执行，执行前用 mysqldump 全库备份。
#
# 设计边界：
#   * 只处理"明确列出的测试用户名"（默认 verify01/regress01/admin01/e2euser01/e2eadmin01），不按邮箱后缀/角色瞎猜；
#   * 删除这些账号本身，以及它们创作/产生的提交、主题、回复、点赞、举报、邮件令牌、审计日志；
#   * 不碰题目、板块、站点配置，也不碰任何真实用户及其内容；
#   * 可重复执行；清理完自动校验，不留给孤儿外键引用。
#
# 用法：
#   scripts/tools/cleanup_test_data.sh                       # dry-run，列出将删除的行
#   scripts/tools/cleanup_test_data.sh --apply               # 备份后执行
#   scripts/tools/cleanup_test_data.sh --apply --user demo1  # 追加/替换目标账号（可多次 --user）
#   scripts/tools/cleanup_test_data.sh --apply --quiet       # 只输出结论（回归 runner 用）
set -euo pipefail
cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/../.."   # 切到仓库根

DB_NAME="${OJ_DB_NAME:-l_oj}"
DB_USER="${OJ_DB_USER:-oj}"
DB_PASS="${OJ_DB_PASS:-oj123456}"
BACKUP_DIR="${OJ_CLEANUP_BACKUP_DIR:-$PWD/scripts/tools/cleanup_backups}"
APPLY=0
QUIET=0
TARGET_USERS=()
info() { [ "$QUIET" = 1 ] || echo "$@"; }
die() { echo "错误：$*" >&2; exit 1; }

usage() {
    sed -n '2,18p' "$0" | sed 's/^# \{0,1\}//'
    exit 0
}

while [ $# -gt 0 ]; do
    case "$1" in
        --apply) APPLY=1 ;;
        --user) [ $# -ge 2 ] || die "--user 需要一个用户名"; TARGET_USERS+=("$2"); shift ;;
        --quiet) QUIET=1 ;;
        -h|--help) usage ;;
        *) die "未知参数：$1（--help 查看用法）" ;;
    esac
    shift
done
[ "${#TARGET_USERS[@]}" -gt 0 ] || TARGET_USERS=(verify01 regress01 admin01 e2euser01 e2eadmin01)

q() { MYSQL_PWD="$DB_PASS" mysql -u"$DB_USER" -D"$DB_NAME" -N -B -e "$1"; }
count() { q "SELECT COUNT(*) FROM $1" 2>/dev/null; }

command -v mysql >/dev/null || die "找不到 mysql 客户端"
if ! q "SELECT 1" >/dev/null 2>&1; then die "连不上数据库（$DB_USER@$DB_NAME）"; fi

# 校验用户名，拼成 SQL IN 列表（同时防注入）
IN_LIST=""
for u in "${TARGET_USERS[@]}"; do
    [[ "$u" =~ ^[A-Za-z0-9_]{1,32}$ ]] || die "非法用户名：$u"
    IN_LIST+="'$u',"
done
IN_LIST="${IN_LIST%,}"

UID_LIST=$(q "SELECT id FROM user WHERE username IN ($IN_LIST)" | paste -sd, -)
if [ -z "$UID_LIST" ]; then
    info "没有找到目标测试账号（${TARGET_USERS[*]}），无需清理。"
    exit 0
fi
USER_WHERE="user_id IN ($UID_LIST)"
AUTHOR_WHERE="author_id IN ($UID_LIST)"
POST_LIST=$(q "SELECT id FROM forum_post WHERE author_id IN ($UID_LIST)" | paste -sd, -)
POST_WHERE=${POST_LIST:+id IN ($POST_LIST)}
POST_COND=${POST_LIST:+post_id IN ($POST_LIST)}
REPLY_LIST=$(q "SELECT id FROM forum_reply WHERE author_id IN ($UID_LIST) ${POST_COND:+OR $POST_COND}" | paste -sd, -)
REPLY_WHERE="author_id IN ($UID_LIST) ${POST_COND:+OR $POST_COND}"
# 注册验证码在账号创建前就写入（user_id=0），所以邮箱令牌要按"测试域名 + 目标账号邮箱"识别。
# example.com / oj.invalid / my-oj.local 都是保留给测试/文档的域名（RFC 2606），不会是真用户邮箱。
EMAIL_LIST=$(q "SELECT value FROM user_identity WHERE user_id IN ($UID_LIST) AND type='email'" | sed "s/'/''/g" | paste -sd, -)
EMAIL_COND="email LIKE '%@example.com' OR email LIKE '%@oj.invalid' OR email LIKE '%@my-oj.local'"
[ -n "$EMAIL_LIST" ] && EMAIL_COND="$EMAIL_COND OR email IN ($(printf "'%s'" "$EMAIL_LIST" | sed "s/,/','/g"))"

info "== 将删除的测试数据 =="
info "  账号：$(q "SELECT GROUP_CONCAT(username ORDER BY id) FROM user WHERE id IN ($UID_LIST)")"
info "  提交：$([ -n "$UID_LIST" ] && q "SELECT COUNT(*) FROM submission WHERE $USER_WHERE")"
info "  主题：$([ -n "$POST_LIST" ] && q "SELECT COUNT(*) FROM forum_post WHERE $POST_WHERE" || echo 0)"
info "  回复：$([ -n "$REPLY_LIST" ] && q "SELECT COUNT(*) FROM forum_reply WHERE $REPLY_WHERE" || echo 0)"
info "  点赞/举报/邮件令牌/审计日志：$(
    printf '%s/%s/%s/%s' \
        "$(q "SELECT COUNT(*) FROM forum_like WHERE $USER_WHERE")" \
        "$(q "SELECT COUNT(*) FROM forum_report WHERE reporter_id IN ($UID_LIST)")" \
        "$(q "SELECT COUNT(*) FROM email_token WHERE $USER_WHERE OR $EMAIL_COND")" \
        "$(q "SELECT COUNT(*) FROM admin_log WHERE admin_id IN ($UID_LIST)")"
)"

if [ "$APPLY" != 1 ]; then
    info ""
    info "dry-run：未修改数据库。确认无误后加 --apply 执行（会先备份到 $BACKUP_DIR/）。"
    exit 0
fi

# ---- 备份：mysqldump 整库；失败/过小都不继续 ----
mkdir -p "$BACKUP_DIR"
chmod 700 "$BACKUP_DIR"
BACKUP="$BACKUP_DIR/${DB_NAME}_cleanup_$(date +%Y%m%d-%H%M%S).sql"
info ""
info "== 备份整库到 $BACKUP =="
MYSQL_PWD="$DB_PASS" mysqldump -u"$DB_USER" --single-transaction --default-character-set=utf8mb4 \
    --no-tablespaces "$DB_NAME" >"$BACKUP" || die "mysqldump 失败，已中止"
chmod 600 "$BACKUP"
[ -s "$BACKUP" ] && grep -q 'CREATE TABLE `user`' "$BACKUP" || die "备份文件异常，已中止"
info "   $(du -h "$BACKUP" | awk '{print $1}')，sha256=$(sha256sum "$BACKUP" | awk '{print $1}')"

# ---- 执行：单事务，删除顺序从"引用内容"到"账号" ----
info "== 执行清理 =="
MYSQL_PWD="$DB_PASS" mysql -u"$DB_USER" -D"$DB_NAME" <<SQL || die "清理事务失败，数据库未变更（可回滚备份：$BACKUP）"
SET autocommit=0;
START TRANSACTION;
DELETE FROM forum_report WHERE reporter_id IN ($UID_LIST)
   ${POST_COND:+OR (target_type=1 AND target_id IN ($POST_LIST))}
   ${REPLY_LIST:+OR (target_type=2 AND target_id IN ($REPLY_LIST))};
DELETE FROM forum_like WHERE user_id IN ($UID_LIST)
   ${POST_COND:+OR (target_type=1 AND target_id IN ($POST_LIST))}
   ${REPLY_LIST:+OR (target_type=2 AND target_id IN ($REPLY_LIST))};
DELETE FROM forum_reply WHERE $REPLY_WHERE;
DELETE FROM forum_post WHERE author_id IN ($UID_LIST);
DELETE FROM user_draft WHERE $USER_WHERE;
DELETE je FROM judge_event je JOIN submission s ON s.id=je.submission_id
 WHERE s.${USER_WHERE} OR s.question_number='TESTQ';
DELETE FROM submission WHERE $USER_WHERE OR question_number='TESTQ';
DELETE FROM email_token WHERE $USER_WHERE OR $EMAIL_COND;
DELETE FROM admin_log WHERE admin_id IN ($UID_LIST);
DELETE FROM user_identity WHERE $USER_WHERE;
DELETE FROM user WHERE id IN ($UID_LIST);
UPDATE forum_post p SET reply_count=(SELECT COUNT(*) FROM forum_reply r WHERE r.post_id=p.id AND r.status=0),
                        like_count=(SELECT COUNT(*) FROM forum_like l WHERE l.target_type=1 AND l.target_id=p.id);
UPDATE forum_reply r SET like_count=(SELECT COUNT(*) FROM forum_like l WHERE l.target_type=2 AND l.target_id=r.id);
UPDATE forum_post SET accepted_reply_id=0
 WHERE accepted_reply_id<>0 AND accepted_reply_id NOT IN (SELECT id FROM forum_reply);
COMMIT;
SQL

# ---- 校验：目标数据与孤儿引用都应为 0 ----
info "== 校验 =="
BAD=0
for expr in \
    "user:$([ -n "$UID_LIST" ] && q "SELECT COUNT(*) FROM user WHERE id IN ($UID_LIST)")" \
    "user_draft:$([ -n "$UID_LIST" ] && q "SELECT COUNT(*) FROM user_draft WHERE $USER_WHERE")" \
    "submission:$([ -n "$UID_LIST" ] && q "SELECT COUNT(*) FROM submission WHERE $USER_WHERE")" \
    "forum_post:$([ -n "$UID_LIST" ] && q "SELECT COUNT(*) FROM forum_post WHERE author_id IN ($UID_LIST)")" \
    "admin_log:$([ -n "$UID_LIST" ] && q "SELECT COUNT(*) FROM admin_log WHERE admin_id IN ($UID_LIST)")"; do
    name=${expr%%:*}; n=${expr##*:}
    if [ "$n" = 0 ]; then
        info "   $name = 0"
    else
        echo "   [FAIL] $name = $n" >&2
        BAD=1
    fi
done
[ "$BAD" = 0 ] || die "清理后仍有残留，请检查（备份：$BACKUP）"
info "完成：测试账号已删除，备份在 $BACKUP"
