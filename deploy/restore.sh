#!/bin/bash
# ============================================================
# M1-3 备份恢复演练：把 backup.sh 的产物恢复到临时库并逐项校验
#
# 校验内容：
#   1. 归档完整性（sha256、解压、必需文件齐全）
#   2. db/l_oj.sql 的 sha256 与 MANIFEST 一致
#   3. questions 目录文件数与总哈希与 MANIFEST 一致
#   4. 导入临时库后，18 张业务表的行数与 MANIFEST 完全一致（含 problem_set/problem_set_item/judge_event）
#   5. 题库文件可读（抽查 desc.txt / 用例文件）
#
# 用法：
#   sudo ./deploy/restore.sh /home/lsir/backups/my-oj/my-oj-20261207-153000.tar.gz \
#        --admin-cnf /etc/mysql/debian.cnf
#   ./deploy/restore.sh backup.tar.gz --admin-cnf FILE --keep-db   # 保留临时库
#
# 说明：创建/删除临时库需要 MySQL 管理员权限，因此用 --admin-cnf 传入一个
# [client] 段带 user/password 的配置文件（本机可用 /etc/mysql/debian.cnf，仅 root 可读）。
# 生产整机恢复步骤见 README「备份与恢复」。
# ============================================================
set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
OJ_ROOT=$(cd "$SCRIPT_DIR/.." && pwd)

BACKUP=""
ADMIN_CNF=""
KEEP_DB=0

usage() { sed -n '2,22p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; }
die() { echo "[restore][ERROR] $*" >&2; exit 1; }
log() { echo "[restore] $*"; }

while [ $# -gt 0 ]; do
    case "$1" in
        -h|--help) usage; exit 0 ;;
        --admin-cnf) shift; ADMIN_CNF=${1:-}; [ -n "$ADMIN_CNF" ] || die "--admin-cnf 需要文件路径" ;;
        --admin-cnf=*) ADMIN_CNF=${1#*=} ;;
        --keep-db) KEEP_DB=1 ;;
        -*) die "未知参数：$1（-h 查看用法）" ;;
        *)
            [ -z "$BACKUP" ] || die "只能指定一个备份文件"
            BACKUP=$1
            ;;
    esac
    shift
done
[ -n "$BACKUP" ] || { usage; die "缺少备份文件参数"; }
[ -f "$BACKUP" ] || die "备份文件不存在：$BACKUP"
for cmd in tar sha256sum mysql; do
    command -v "$cmd" >/dev/null 2>&1 || die "缺少命令：$cmd"
done
if [ -n "$ADMIN_CNF" ]; then
    [ -r "$ADMIN_CNF" ] || die "无法读取 --admin-cnf：$ADMIN_CNF"
    MYSQL_ADMIN=(mysql --defaults-extra-file="$ADMIN_CNF")
else
    die "需要创建临时库的 MySQL 管理员配置：--admin-cnf /path/to/admin.cnf"
fi

WORK=$(mktemp -d)
TMPDB="oj_restore_$(date +%Y%m%d_%H%M%S)_$$"
DB_CREATED=0
cleanup() {
    if [ "$DB_CREATED" = "1" ] && [ "$KEEP_DB" != "1" ]; then
        "${MYSQL_ADMIN[@]}" -e "DROP DATABASE IF EXISTS \`$TMPDB\`" >/dev/null 2>&1 || true
    fi
    rm -rf "$WORK"
}
trap cleanup EXIT

# 1) 归档完整性
log "校验归档：$BACKUP"
if [ -f "$BACKUP.sha256" ]; then
    ( cd "$(dirname "$BACKUP")" && sha256sum -c "$(basename "$BACKUP").sha256" >/dev/null ) \
        || die "sha256 校验失败（备份文件被改动或下载不完整）"
    log "sha256 与 .sha256 旁车文件一致"
else
    log "提示：没有 .sha256 旁车文件，跳过归档级校验"
fi
tar -C "$WORK" -xzf "$BACKUP" || die "解压失败：$BACKUP"
for f in MANIFEST db/l_oj.sql questions; do
    [ -e "$WORK/$f" ] || die "备份缺少必需内容：$f"
done
[ -d "$WORK/questions" ] || die "备份缺少 questions 目录"
[ -s "$WORK/db/l_oj.sql" ] || die "db/l_oj.sql 为空"

manifest_get() { awk -F= -v k="$1" '$1==k {print $2; exit}' "$WORK/MANIFEST"; }
DB_SHA_WANT=$(manifest_get db_sha256)
DB_SHA_GOT=$(sha256sum "$WORK/db/l_oj.sql" | awk '{print $1}')
[ -n "$DB_SHA_WANT" ] || die "MANIFEST 缺少 db_sha256"
[ "$DB_SHA_WANT" = "$DB_SHA_GOT" ] || die "数据库导出文件 sha256 不一致（MANIFEST $DB_SHA_WANT，实际 $DB_SHA_GOT）"
log "数据库导出文件 sha256 一致（$DB_SHA_GOT）"

# 2) 题库文件校验
Q_COUNT_WANT=$(manifest_get questions_count)
Q_SHA_WANT=$(manifest_get questions_sha256)
Q_COUNT_GOT=$(find "$WORK/questions" -type f | wc -l | tr -d ' ')
Q_SHA_GOT=$(cd "$WORK" && find questions -type f -print0 | sort -z | xargs -0 sha256sum | sha256sum | awk '{print $1}')
[ "$Q_COUNT_WANT" = "$Q_COUNT_GOT" ] || die "题库文件数不一致（MANIFEST $Q_COUNT_WANT，实际 $Q_COUNT_GOT）"
[ "$Q_SHA_WANT" = "$Q_SHA_GOT" ] || die "题库总哈希不一致（MANIFEST $Q_SHA_WANT，实际 $Q_SHA_GOT）"
log "题库文件 $Q_COUNT_GOT 个，总哈希与 MANIFEST 一致"

# 3) 导入临时库
log "创建临时库：$TMPDB"
"${MYSQL_ADMIN[@]}" -e "CREATE DATABASE \`$TMPDB\` CHARACTER SET utf8mb4 COLLATE utf8mb4_0900_ai_ci" \
    || die "创建临时库失败（检查 --admin-cnf 权限）"
DB_CREATED=1
log "导入 db/l_oj.sql ..."
"${MYSQL_ADMIN[@]}" "$TMPDB" <"$WORK/db/l_oj.sql" || die "导入数据库失败（临时库 $TMPDB 保留供排查）"

# 4) 表行数与 MANIFEST 逐项比对
log "比对表行数："
MISMATCH=0
while IFS= read -r line; do
    t=${line%%=*}
    want=${line#*=}
    got=$("${MYSQL_ADMIN[@]}" -N -B -e "SELECT COUNT(*) FROM \`$TMPDB\`.\`$t\`" 2>/dev/null) || got="<不存在>"
    if [ "$want" = "$got" ]; then
        printf '  [OK]   %-18s %s\n' "$t" "$got"
    else
        printf '  [FAIL] %-18s MANIFEST=%s 实际=%s\n' "$t" "$want" "$got"
        MISMATCH=$((MISMATCH + 1))
    fi
done < <(awk '/^table_counts:/{f=1;next} f&&/^  /{sub(/^  /,"");print}' "$WORK/MANIFEST")
[ "$MISMATCH" -eq 0 ] || die "$MISMATCH 张表行数与 MANIFEST 不一致（临时库 $TMPDB 保留供排查）"

# 5) 题目文件可用性抽查
[ -d "$WORK/questions/1" ] || die "题库缺少 1 号题目目录"
[ -f "$WORK/questions/1/desc.txt" ] || die "题库 1 号题目缺少 desc.txt"
CASE_COUNT=$(find "$WORK/questions" -path '*/cases/*.in' -type f | wc -l | tr -d ' ')
[ "$CASE_COUNT" -gt 0 ] || die "题库里没有任何 cases/*.in 用例文件"
log "题库抽查通过（cases/*.in 共 $CASE_COUNT 个）"

if [ "$KEEP_DB" = "1" ]; then
    log "演练通过；临时库保留：$TMPDB（手工检查后 DROP DATABASE）"
else
    log "演练通过；临时库 $TMPDB 已删除"
fi
log "恢复演练全部通过 ✔（备份时间 $(manifest_get created_at)，git $(manifest_get git_commit)）"
