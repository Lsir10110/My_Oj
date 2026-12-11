#!/bin/bash
# ============================================================
# M2-3 单机发布：备份 → 构建 → 迁移 → 重启 → 冒烟 → 失败回滚
#
# 设计边界：
#   * 单机，不做蓝绿/滚动；
#   * 迁移前必须先成功备份；迁移文件由 --migrate 显式传入，绝不自动跑全目录
#     （020 等 ALTER 不幂等，重复执行会失败）；
#   * 只自动回滚二进制和重启服务；数据库回滚需要人工用备份执行 restore.sh；
#   * 默认要求 git 工作区干净；开发机可用 --allow-dirty。
#
# 用法：
#   ./deploy/release.sh --dry-run
#   ./deploy/release.sh --migrate db/migrations/021_xxx.sql
#   ./deploy/release.sh --skip-restart --allow-dirty   # 开发机验证构建/冒烟
#
# 需要 sudo 的步骤：systemctl restart oj_server。无交互 sudo -n 失败即回滚。
# ============================================================
set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd "$SCRIPT_DIR/.." && pwd)
VERSION_FILE="$ROOT/VERSION"
REL_DIR="$ROOT/.release"
RECORD="$REL_DIR/releases.log"

DRY_RUN=0
SKIP_RESTART=0
SKIP_SMOKE=0
ALLOW_DIRTY=0
MIGRATIONS=()
BACKUP_DIR=${OJ_BACKUP_DIR:-$HOME/backups/my-oj}

log() { echo "[release] $*"; }
die() { echo "[release][ERROR] $*" >&2; exit 1; }
run() {
    if [ "$DRY_RUN" = 1 ]; then
        log "[dry-run] $*"
        return 0
    fi
    "$@"
}

usage() {
    awk 'NR == 1 { next } /^#/ { sub(/^# ?/, ""); print; next } { exit }' "${BASH_SOURCE[0]}"
}
while [ $# -gt 0 ]; do
    case "$1" in
        --dry-run) DRY_RUN=1 ;;
        --skip-restart) SKIP_RESTART=1 ;;
        --skip-smoke) SKIP_SMOKE=1 ;;
        --allow-dirty) ALLOW_DIRTY=1 ;;
        --migrate)
            [ $# -ge 2 ] || die "--migrate 需要文件路径"
            MIGRATIONS+=("$2"); shift ;;
        --backup-dir)
            [ $# -ge 2 ] || die "--backup-dir 需要目录"
            BACKUP_DIR="$2"; shift ;;
        -h|--help) usage; exit 0 ;;
        *) die "未知参数：$1（-h 查看用法）" ;;
    esac
    shift
done

for cmd in git make mysql curl install cp tar; do
    command -v "$cmd" >/dev/null 2>&1 || die "缺少命令：$cmd"
done
[ -f "$VERSION_FILE" ] || die "缺少 VERSION 文件"
VERSION=$(tr -d '[:space:]' < "$VERSION_FILE")
[ -n "$VERSION" ] || die "VERSION 为空"
git -C "$ROOT" rev-parse --is-inside-work-tree >/dev/null 2>&1 || die "不是 git 工作区"
COMMIT=$(git -C "$ROOT" rev-parse --short HEAD)
BRANCH=$(git -C "$ROOT" rev-parse --abbrev-ref HEAD)
if [ "$DRY_RUN" = 0 ] && [ "$ALLOW_DIRTY" = 0 ] &&
   [ -n "$(git -C "$ROOT" status --porcelain)" ]; then
    die "工作区不干净；提交后再发布，或开发机加 --allow-dirty"
fi
for f in "${MIGRATIONS[@]}"; do
    [ -f "$ROOT/$f" ] || die "迁移文件不存在：$f"
    case "$f" in
        db/migrations/*.sql) ;;
        *) die "迁移文件必须在 db/migrations/ 下：$f" ;;
    esac
done

log "版本 $VERSION，提交 $COMMIT（$BRANCH）"
[ "$DRY_RUN" = 1 ] && log "dry-run：不写备份、不构建、不迁移、不重启"

# 1) 强制备份
BACKUP=""
if [ "$DRY_RUN" = 0 ]; then
    mkdir -p "$BACKUP_DIR"
    BACKUP_OUT=$(OJ_BACKUP_DIR="$BACKUP_DIR" "$ROOT/deploy/backup.sh" 2>&1) || die "备份失败，发布中止"
    printf '%s\n' "$BACKUP_OUT" | tail -3
    BACKUP=$(printf '%s\n' "$BACKUP_OUT" | sed -n 's/.*备份完成：\([^（]*\)（.*/\1/p' | tail -1)
    [ -n "$BACKUP" ] && [ -f "$BACKUP" ] || die "未找到备份产物，发布中止"
    log "备份：$BACKUP"
else
    log "[dry-run] deploy/backup.sh"
fi

# 2) 保存旧二进制，构建失败时回滚
PREV="$REL_DIR/prev-$VERSION-$(date +%Y%m%d-%H%M%S)"
if [ "$DRY_RUN" = 0 ]; then
    mkdir -p "$PREV"
    [ -f "$ROOT/apps/oj_server/oj_server" ] && cp -p "$ROOT/apps/oj_server/oj_server" "$PREV/oj_server"
    [ -f "$ROOT/apps/compile_server/compile_server" ] && cp -p "$ROOT/apps/compile_server/compile_server" "$PREV/compile_server"
fi

rollback() {
    local reason="$1"
    echo "[release][ERROR] $reason" >&2
    if [ "$DRY_RUN" = 0 ]; then
        if [ -f "$PREV/oj_server" ]; then
            cp -p "$PREV/oj_server" "$ROOT/apps/oj_server/oj_server"
            log "已恢复旧 oj_server 二进制"
        fi
        if [ "$SKIP_RESTART" = 0 ] && command -v systemctl >/dev/null 2>&1; then
            sudo -n systemctl restart oj_server 2>/dev/null || true
        fi
        log "数据库回滚请人工执行：sudo ./deploy/restore.sh '$BACKUP' --admin-cnf /etc/mysql/debian.cnf"
    fi
    exit 1
}

# 3) 构建（Makefile 不跟踪头文件，必须 clean）
if [ "$DRY_RUN" = 0 ]; then
    log "构建 oj_server ..."
    make -C "$ROOT/apps/oj_server" clean oj_server >/dev/null || rollback "oj_server 构建失败"
    log "构建 compile_server ..."
    make -C "$ROOT/apps/compile_server" clean compile_server >/dev/null || rollback "compile_server 构建失败"
else
    log "[dry-run] make -C apps/oj_server clean oj_server"
    log "[dry-run] make -C apps/compile_server clean compile_server"
fi

# 4) 迁移（显式传入；先备份后执行；写 schema_migration 标记）
if [ ${#MIGRATIONS[@]} -gt 0 ] && [ "$DRY_RUN" = 0 ]; then
    CNF=$(mktemp)
    chmod 600 "$CNF"
    trap 'rm -f "$CNF"' EXIT
    cat >"$CNF" <<CNF
[client]
host=${OJ_DB_HOST:-127.0.0.1}
port=${OJ_DB_PORT:-3306}
user=${OJ_DB_USER:-oj}
password=${OJ_DB_PASS:-oj123456}
CNF
    DB=${OJ_DB_NAME:-l_oj}
    mysql --defaults-extra-file="$CNF" "$DB" -e "CREATE TABLE IF NOT EXISTS schema_migration (name VARCHAR(64) NOT NULL PRIMARY KEY, applied_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4" || rollback "迁移账本初始化失败"
    for f in "${MIGRATIONS[@]}"; do
        base=$(basename "$f" .sql)
        applied=$(mysql --defaults-extra-file="$CNF" "$DB" -N -e "SELECT COUNT(*) FROM schema_migration WHERE name='$base'")
        if [ "$applied" != "0" ]; then
            log "迁移已执行，跳过：$f"
            continue
        fi
        log "执行迁移：$f"
        mysql --defaults-extra-file="$CNF" "$DB" < "$ROOT/$f" || rollback "迁移失败：$f"
        mysql --defaults-extra-file="$CNF" "$DB" -e "INSERT IGNORE INTO schema_migration(name) VALUES('$base')" || rollback "写迁移账本失败：$f"
    done
elif [ ${#MIGRATIONS[@]} -gt 0 ]; then
    log "[dry-run] 迁移：${MIGRATIONS[*]}"
fi

# 5) 重启（无交互 sudo；失败回滚）
if [ "$SKIP_RESTART" = 0 ]; then
    if [ "$DRY_RUN" = 1 ]; then
        log "[dry-run] sudo -n systemctl restart oj_server"
    else
        log "重启 oj_server ..."
        sudo -n systemctl restart oj_server || rollback "systemctl restart oj_server 失败（需要无交互 sudo）"
    fi
else
    log "跳过重启（--skip-restart）"
fi

# 6) 冒烟
if [ "$SKIP_SMOKE" = 0 ] && [ "$DRY_RUN" = 1 ]; then
    log "[dry-run] curl -fsS http://127.0.0.1:8080/"
elif [ "$SKIP_SMOKE" = 0 ]; then
    code=""
    for _ in $(seq 1 15); do
        code=$(curl -s -o /dev/null -w '%{http_code}' --max-time 3 http://127.0.0.1:8080/ || true)
        [ "$code" = "200" ] && break
        sleep 1
    done
    if [ "$code" != "200" ]; then
        rollback "冒烟失败：GET / 返回 $code"
    fi
    log "冒烟通过：GET / 200"
else
    log "跳过冒烟（--skip-smoke）"
fi

# 7) 发布记录（本地，不 push）
if [ "$DRY_RUN" = 0 ]; then
    mkdir -p "$REL_DIR"
    printf '%s\t%s\t%s\t%s\t%s\tOK\n' \
        "$(date '+%Y-%m-%d %H:%M:%S')" "$VERSION" "$COMMIT" "$BRANCH" "$BACKUP" >> "$RECORD"
    log "发布记录：$RECORD"
fi
log "发布完成：$VERSION"
