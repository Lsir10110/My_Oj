#!/bin/bash
# ============================================================
# CI 全新 MySQL 8 数据库初始化（D2）
#
# 只用于 CI 或全新的临时 MySQL 实例：创建一个空库 l_oj，按序执行
# 001–025 全部迁移（写 schema_migration 账本），再导入 140 道题的元数据。
# 为兼容 001 的可选旧库迁移，会额外创建空的遗留库 oj.user；不会写任何仓库文件。
#
# 用法（GitHub Actions 或本地临时 MySQL）：
#   CI=true OJ_DB_ROOT_USER=root OJ_DB_ROOT_PASS=root \
#     OJ_DB_HOST=127.0.0.1 OJ_DB_PORT=3306 \
#     OJ_DB_USER=oj OJ_DB_PASS=oj123456 OJ_DB_NAME=l_oj \
#     ./scripts/test/ci_db_init.sh
#
# 安全边界：
#   * 默认拒绝非 CI 运行；本地演练可显式设置 OJ_DB_INIT_ALLOW=1；
#   * 只接受空库 l_oj，发现已有表立即退出，绝不删除/覆盖任何库表；
#   * 需要 root 执行 001（建库/建账号），其余迁移以应用账号执行。
# ============================================================
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
MIG_DIR="$ROOT/db/migrations"
PROBLEMS="$ROOT/scripts/tools/gen_bank/problems.sql"

# shellcheck source=db_env.sh
. "$ROOT/scripts/test/db_env.sh"

ROOT_USER="${OJ_DB_ROOT_USER:-root}"
ROOT_PASS="${OJ_DB_ROOT_PASS:-}"

die() { echo "[FATAL] $*" >&2; exit 1; }
info() { echo "==> $*"; }

if [ "${CI:-}" != "true" ] && [ "${OJ_DB_INIT_ALLOW:-}" != "1" ]; then
    die "ci_db_init.sh 只用于 CI / 全新临时库；本地演练请显式设置 OJ_DB_INIT_ALLOW=1"
fi
if [ "$OJ_DB_NAME" != "l_oj" ]; then
    die "ci_db_init.sh 固定初始化 l_oj（当前 OJ_DB_NAME=$OJ_DB_NAME）"
fi
for cmd in mysql; do
    command -v "$cmd" >/dev/null 2>&1 || die "缺少命令: $cmd"
done
for f in "$MIG_DIR/001_create_l_oj.sql" "$PROBLEMS"; do
    [ -f "$f" ] || die "缺少文件: $f"
done

root_mysql() {
    MYSQL_PWD="$ROOT_PASS" mysql --protocol=tcp \
        -h "$OJ_DB_HOST" -P "$OJ_DB_PORT" -u "$ROOT_USER" "$@"
}
app_mysql() {
    MYSQL_PWD="$OJ_DB_PASS" mysql --protocol=tcp \
        -h "$OJ_DB_HOST" -P "$OJ_DB_PORT" -u "$OJ_DB_USER" "$OJ_DB_NAME" "$@"
}

info "目标 MySQL: ${ROOT_USER}@${OJ_DB_HOST}:${OJ_DB_PORT}（root）/ ${OJ_DB_USER}@${OJ_DB_HOST}:${OJ_DB_PORT}/${OJ_DB_NAME}（app）"
root_mysql -N -B -e "SELECT VERSION()" >/dev/null \
    || die "无法以 root 连接 MySQL（检查 OJ_DB_ROOT_USER/OJ_DB_ROOT_PASS 与 OJ_DB_HOST/OJ_DB_PORT）"

table_count="$(root_mysql -N -B -e \
    "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema='$OJ_DB_NAME'" 2>/dev/null || echo -1)"
[ "$table_count" = "0" ] || die "库 $OJ_DB_NAME 不是全新空库（已有表数量: $table_count），拒绝继续"
info "确认 $OJ_DB_NAME 为空库，开始执行 001"

# 001 末尾会从 oj.user 迁移历史用户；全新库没有它，先造一个空表模拟旧库。
root_mysql <<'SQL'
CREATE DATABASE IF NOT EXISTS `oj` DEFAULT CHARSET utf8mb4;
CREATE TABLE IF NOT EXISTS `oj`.`user` (
    id            BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    username      VARCHAR(32)  NOT NULL,
    password_hash VARCHAR(128) NOT NULL,
    email         VARCHAR(64)  NOT NULL DEFAULT '',
    role          TINYINT      NOT NULL DEFAULT 0,
    status        TINYINT      NOT NULL DEFAULT 0,
    create_time   DATETIME     NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE KEY uk_username (username)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
SQL

root_mysql < "$MIG_DIR/001_create_l_oj.sql"

# 应用账号对 l_oj 拥有全部权限；账本从 007 开始才由迁移自己建，这里先建好。
app_mysql -e "CREATE TABLE IF NOT EXISTS schema_migration (
    name       VARCHAR(64) NOT NULL PRIMARY KEY,
    applied_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4"
app_mysql -e "INSERT IGNORE INTO schema_migration(name) VALUES('001_create_l_oj')"

total_migrations="$(ls "$MIG_DIR"/[0-9][0-9][0-9]_*.sql | wc -l | tr -d ' ')"
for f in "$MIG_DIR"/[0-9][0-9][0-9]_*.sql; do
    base="$(basename "$f" .sql)"
    [ "$base" = "001_create_l_oj" ] && continue
    app_mysql < "$f"
    app_mysql -e "INSERT IGNORE INTO schema_migration(name) VALUES('$base')"
done

info "导入题库元数据"
app_mysql < "$PROBLEMS"

problem_count="$(app_mysql -N -B -e "SELECT COUNT(*) FROM problem")"
[ "$problem_count" = "140" ] || die "题库题数异常: $problem_count（期望 140）"
ledger_count="$(app_mysql -N -B -e "SELECT COUNT(*) FROM schema_migration")"
[ "$ledger_count" = "$total_migrations" ] || die "迁移账本数量异常: $ledger_count（期望 $total_migrations）"
user_count="$(app_mysql -N -B -e "SELECT COUNT(*) FROM user")"
info "初始化完成：迁移 $ledger_count 个，题目 $problem_count 道，用户 $user_count 个"
