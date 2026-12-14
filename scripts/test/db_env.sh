#!/bin/bash
# 回归/运维脚本统一的数据库连接参数（各脚本 source 本文件）。
#
# 优先级：调用方环境变量 > /etc/my-oj/db.env（存在且可读时）> 本机开发默认值。
# 生产部署把凭据放在 root 600 的 /etc/my-oj/db.env（模板见 deploy/db.env.example），
# 用 root 跑 run_regression.sh 时会自动读取；直接以普通用户跑测试时用开发默认值。
# 用法：
#   . "$(dirname "$0")/db_env.sh"
#   mysql_oj -N -B -e "SELECT 1"
# 先保存调用方显式传入的值：/etc/my-oj/db.env 只提供默认值，不能覆盖它们。
_oj_db_keep=""
for _oj_db_key in OJ_DB_HOST OJ_DB_PORT OJ_DB_USER OJ_DB_PASS OJ_DB_NAME; do
    if [ "${!_oj_db_key+x}" = x ]; then
        printf -v "_oj_db_saved_$_oj_db_key" '%s' "${!_oj_db_key}"
        _oj_db_keep="$_oj_db_keep $_oj_db_key"
    fi
done
if [ -r /etc/my-oj/db.env ]; then
    set -a
    # shellcheck disable=SC1091
    . /etc/my-oj/db.env
    set +a
fi
for _oj_db_key in $_oj_db_keep; do
    _oj_db_val="_oj_db_saved_$_oj_db_key"
    printf -v "$_oj_db_key" '%s' "${!_oj_db_val}"
    unset "$_oj_db_val"
done
unset _oj_db_key _oj_db_keep

OJ_DB_HOST=${OJ_DB_HOST:-127.0.0.1}
OJ_DB_PORT=${OJ_DB_PORT:-3306}
OJ_DB_USER=${OJ_DB_USER:-oj}
OJ_DB_PASS=${OJ_DB_PASS:-oj123456}
OJ_DB_NAME=${OJ_DB_NAME:-l_oj}

mysql_oj() {
    mysql -h "$OJ_DB_HOST" -P "$OJ_DB_PORT" -u "$OJ_DB_USER" -p"$OJ_DB_PASS" "$OJ_DB_NAME" "$@"
}
