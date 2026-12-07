#!/bin/bash
# ============================================================
# M1-3 每日备份：MySQL + 题库文件 + 脱敏配置清单
#
# 产物：$OJ_BACKUP_DIR/my-oj-YYYYmmdd-HHMMSS.tar.gz（600，目录 700）
#   MANIFEST                 元信息（git 提交、表行数、题库文件数/哈希）
#   db/l_oj.sql              mysqldump --single-transaction 一致性快照
#   questions/               题库目录（题面/用例/header/tail 等，不含编译产物）
#   conf/service_machine.conf  非敏感配置原样备份
#   conf/SECRETS-REDACTED.txt  说明哪些密钥被排除及其恢复方式
#
# 安全边界：
#   * 不备份 SMTP 授权码、JWT secret、judge_token 等明文密钥；
#   * 不备份日志、编译产物、二进制；
#   * 备份目录默认在运行目录之外（$HOME/backups/my-oj）。
#
# 保留策略：最近 7 天每日备份 + 最近 4 周每周日备份，其余自动清理。
#
# 用法：
#   ./deploy/backup.sh              # 备份一次并清理过期备份
#   ./deploy/backup.sh --prune-only # 只清理过期备份（演练/手工维护）
#   OJ_BACKUP_DIR=/mnt/backup ./deploy/backup.sh
#
# 环境变量：
#   OJ_BACKUP_DIR        备份目录（默认 $HOME/backups/my-oj）
#   OJ_BACKUP_KEEP_DAYS  每日备份保留天数（默认 7）
#   OJ_BACKUP_KEEP_WEEKS 每周备份保留周数（默认 4）
#   OJ_DB_HOST/PORT/USER/PASS/NAME 数据库连接（默认本机 oj 账户）
# ============================================================
set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
OJ_ROOT=$(cd "$SCRIPT_DIR/.." && pwd)
REPO_ROOT=$(cd "$OJ_ROOT/.." && pwd)

OJ_DB_HOST=${OJ_DB_HOST:-127.0.0.1}
OJ_DB_PORT=${OJ_DB_PORT:-3306}
OJ_DB_USER=${OJ_DB_USER:-oj}
OJ_DB_PASS=${OJ_DB_PASS:-oj123456}
OJ_DB_NAME=${OJ_DB_NAME:-l_oj}
OJ_BACKUP_DIR=${OJ_BACKUP_DIR:-$HOME/backups/my-oj}
KEEP_DAYS=${OJ_BACKUP_KEEP_DAYS:-7}
KEEP_WEEKS=${OJ_BACKUP_KEEP_WEEKS:-4}

QUESTIONS_DIR="$OJ_ROOT/oj_server/questions"
CONF_DIR="$OJ_ROOT/oj_server/conf"
ARCHIVE_PREFIX="my-oj"
LOCK_FILE="$OJ_BACKUP_DIR/.backup.lock"

log() { echo "[backup] $*"; }
die() { echo "[backup][ERROR] $*" >&2; exit 1; }

usage() {
    sed -n '2,30p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
}
if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    usage
    exit 0
fi
PRUNE_ONLY=0
if [ "${1:-}" = "--prune-only" ]; then
    PRUNE_ONLY=1
fi
[ $# -le 1 ] || die "未知参数：$*（-h 查看用法）"

for cmd in mysqldump mysql tar sha256sum flock stat find; do
    command -v "$cmd" >/dev/null 2>&1 || die "缺少命令：$cmd"
done
[ -d "$QUESTIONS_DIR" ] || die "题库目录不存在：$QUESTIONS_DIR"
[ -d "$CONF_DIR" ] || die "配置目录不存在：$CONF_DIR"

install -d -m 700 "$OJ_BACKUP_DIR" || die "无法创建/修正备份目录：$OJ_BACKUP_DIR"
chmod 700 "$OJ_BACKUP_DIR"

# 防止 cron/timer 与手工执行撞车
exec 9>"$LOCK_FILE"
flock -n 9 || die "已有备份任务在运行（锁：$LOCK_FILE）"

# 临时 client 配置放密码，避免出现在进程列表里
CNF=$(mktemp)
WORK=""
cleanup() {
    rm -f "$CNF"
    [ -n "$WORK" ] && rm -rf "$WORK"
}
trap cleanup EXIT
umask 077
cat >"$CNF" <<EOF
[client]
host=$OJ_DB_HOST
port=$OJ_DB_PORT
user=$OJ_DB_USER
password=$OJ_DB_PASS
EOF
chmod 600 "$CNF"

mysql_ok() {
    mysql --defaults-extra-file="$CNF" --connect-timeout=5 -N -B -e "SELECT 1" >/dev/null 2>&1
}

# 清理过期备份：7 天内全留；7~28 天内只留周日；更早删除。
prune_backups() {
    local now ts age dow file removed=0
    now=$(date +%s)
    while IFS= read -r file; do
        [ -f "$file" ] || continue
        ts=$(stat -c %Y "$file")
        age=$(( (now - ts) / 86400 ))
        if [ "$age" -lt "$KEEP_DAYS" ]; then
            continue
        fi
        dow=$(date -d "@$ts" +%u)
        if [ "$dow" = "7" ] && [ "$age" -lt $(( KEEP_WEEKS * 7 )) ]; then
            continue
        fi
        rm -f -- "$file" "$file.sha256"
        removed=$((removed + 1))
    done < <(ls -1t "$OJ_BACKUP_DIR/${ARCHIVE_PREFIX}"-*.tar.gz 2>/dev/null || true)
    log "过期备份清理：删除 $removed 个（保留 ${KEEP_DAYS} 天 + ${KEEP_WEEKS} 周）"
}

if [ "$PRUNE_ONLY" = "1" ]; then
    prune_backups
    exit 0
fi

mysql_ok || die "数据库连接失败（$OJ_DB_USER@$OJ_DB_HOST:$OJ_DB_PORT/$OJ_DB_NAME），请检查 OJ_DB_* 配置"

WORK=$(mktemp -d)
mkdir -p "$WORK/db" "$WORK/conf"
TS=$(date +%Y%m%d-%H%M%S)
ARCHIVE="$OJ_BACKUP_DIR/${ARCHIVE_PREFIX}-${TS}.tar.gz"

log "开始备份：数据库 $OJ_DB_NAME + 题库目录"
# 1) 数据库一致性快照（不带 CREATE DATABASE，恢复时可导入任意临时库验证）
mysqldump --defaults-extra-file="$CNF" \
    --single-transaction --quick --default-character-set=utf8mb4 \
    --no-tablespaces --skip-add-locks --skip-comments \
    "$OJ_DB_NAME" >"$WORK/db/${OJ_DB_NAME}.sql" \
    || die "mysqldump 失败（数据库 $OJ_DB_NAME）"
[ -s "$WORK/db/${OJ_DB_NAME}.sql" ] || die "数据库导出为空：$WORK/db/${OJ_DB_NAME}.sql"

# 2) 题库文件（只拷 oj_server/questions，不含 test/temp 等运行目录）
cp -a "$QUESTIONS_DIR" "$WORK/questions" || die "拷贝题库目录失败：$QUESTIONS_DIR"

# 3) 非敏感配置；密钥只记录"已排除"，绝不入备份
cp -a "$CONF_DIR/service_machine.conf" "$WORK/conf/service_machine.conf" 2>/dev/null \
    || log "提示：未找到 service_machine.conf，跳过"
cat >"$WORK/conf/SECRETS-REDACTED.txt" <<'EOF'
本备份不包含任何明文密钥，以下文件需要单独保管/重建：
- oj_server/conf/mail.conf        SMTP 账号与授权码
- oj_server/conf/jwt.conf         JWT 签名 secret
- oj_server/conf/judge_token      判题机共享口令
- apps/compile_server/conf/judge_token 判题机共享口令

整机重建时：
1. 用密码管理器中的值恢复上述文件（mail.conf / jwt.conf / judge_token，权限 600）；
2. 或者重新生成：jwt.conf 用 `openssl rand -hex 32` 生成 secret 后重启 oj_server（旧会话全部失效）；
3. judge_token 必须是 oj_server 与所有 compile_server 的同一份随机串。
EOF

# 4) MANIFEST：恢复校验用
GIT_COMMIT=$(git -C "$REPO_ROOT" rev-parse --short HEAD 2>/dev/null || echo unknown)
DB_SHA=$(sha256sum "$WORK/db/${OJ_DB_NAME}.sql" | awk '{print $1}')
Q_COUNT=$(find "$WORK/questions" -type f | wc -l | tr -d ' ')
Q_SHA=$(cd "$WORK" && find questions -type f -print0 | sort -z | xargs -0 sha256sum | sha256sum | awk '{print $1}')
{
    echo "created_at=$(date '+%Y-%m-%dT%H:%M:%S%z')"
    echo "host=$(hostname)"
    echo "git_commit=$GIT_COMMIT"
    echo "db_name=$OJ_DB_NAME"
    echo "db_sha256=$DB_SHA"
    echo "questions_count=$Q_COUNT"
    echo "questions_sha256=$Q_SHA"
    echo "table_counts:"
    for t in problem user submission forum_post forum_reply forum_like forum_report admin_log email_token revoked_token user_identity forum_board schema_migration; do
        n=$(mysql --defaults-extra-file="$CNF" -N -B -e "SELECT COUNT(*) FROM \`$OJ_DB_NAME\`.\`$t\`" 2>/dev/null || echo -1)
        echo "  $t=$n"
    done
} >"$WORK/MANIFEST"

# 5) 打包（权限 600）
tar -C "$WORK" -czf "$ARCHIVE" MANIFEST db questions conf \
    || die "打包失败：$ARCHIVE"
chmod 600 "$ARCHIVE"
ARCHIVE_SHA=$(sha256sum "$ARCHIVE" | awk '{print $1}')
echo "$ARCHIVE_SHA  $(basename "$ARCHIVE")" >"$ARCHIVE.sha256"
chmod 600 "$ARCHIVE.sha256"
SIZE=$(du -h "$ARCHIVE" | awk '{print $1}')
log "备份完成：$ARCHIVE（$SIZE，sha256 $ARCHIVE_SHA）"
log "恢复演练：sudo ./deploy/restore.sh '$ARCHIVE' --admin-cnf /etc/mysql/debian.cnf"

prune_backups
