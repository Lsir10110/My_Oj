#!/bin/bash
# ============================================================
# 生成 oj_server 的 JWT 签名密钥文件（默认 apps/oj_server/conf/jwt.conf）。
#
# 用法（请在仓库根目录以 oj_server 的运行用户执行）：
#   ./scripts/tools/gen_jwt_conf.sh          # 不存在则生成；已存在有效密钥则保留
#   ./scripts/tools/gen_jwt_conf.sh --force  # 轮换密钥（所有已登录会话失效）
#   ./scripts/tools/gen_jwt_conf.sh [--force] /path/to/jwt.conf
#
# 行为：
#   * 目标文件已存在且含有效 secret（>=32 字节且非模板占位符）时直接退出 0，不覆盖；
#   * 目标文件损坏或仍是占位符时拒绝覆盖并退出 1，需显式 --force；
#   * 生成的文件权限固定为 600，密钥不会打印到标准输出；
#   * 密钥来自 `openssl rand -hex 32`（64 个十六进制字符）。
#
# 退出码：0 生成成功或已有有效密钥；1 失败。
# ============================================================
set -euo pipefail
export LC_ALL=C

SCRIPT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd "$SCRIPT_DIR/../.." && pwd)
PLACEHOLDER_SECRET="CHANGE_ME_TO_A_LONG_RANDOM_STRING"

usage() {
    awk 'NR == 1 { next } /^#/ { sub(/^# ?/, ""); if ($0 !~ /^=+$/) print; next } { exit }' "${BASH_SOURCE[0]}"
}

die() {
    echo "[gen_jwt_conf][ERROR] $*" >&2
    exit 1
}

FORCE=0
TARGET=""
while [ $# -gt 0 ]; do
    case "$1" in
        --force|-f)
            FORCE=1
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        --)
            shift
            [ $# -le 1 ] || die "只能指定一个目标文件"
            if [ $# -eq 1 ]; then TARGET="$1"; fi
            break
            ;;
        -*)
            die "未知参数：$1（-h 查看用法）"
            ;;
        *)
            [ -n "$TARGET" ] && die "只能指定一个目标文件"
            TARGET="$1"
            ;;
    esac
    shift
done

[ -n "$TARGET" ] || TARGET="$ROOT/apps/oj_server/conf/jwt.conf"
[ -d "$TARGET" ] && die "目标路径是目录：$TARGET"

# 与 user_control.hpp LoadTokenSecret 的解析保持一致：去注释、取第一个非空 secret、
# 去首尾空白与外层引号。只输出值本身，不输出到终端。
read_secret() {
    tr -d '\r' < "$1" | awk -v q="'" '
        {
            line = $0
            sub(/#.*/, "", line)
            p = index(line, "=")
            if (p == 0) next
            key = substr(line, 1, p - 1)
            val = substr(line, p + 1)
            gsub(/^[ \t]+/, "", key)
            gsub(/[ \t]+$/, "", key)
            gsub(/^[ \t]+/, "", val)
            gsub(/[ \t]+$/, "", val)
            if (length(val) == 0) next
            first = substr(val, 1, 1)
            if (length(val) >= 2 && (first == "\"" || first == q) &&
                substr(val, length(val), 1) == first)
                val = substr(val, 2, length(val) - 2)
            if (key == "secret") { print val; exit }
        }'
}

# 与 C++ 侧同样的判定：至少 32 字节，且不能是公开的模板占位符。
secret_valid() {
    local secret="$1"
    [ "${#secret}" -ge 32 ] && [ "$secret" != "$PLACEHOLDER_SECRET" ]
}

if [ -e "$TARGET" ] && [ "$FORCE" -eq 0 ]; then
    existing=$(read_secret "$TARGET" || true)
    if secret_valid "$existing"; then
        echo "[gen_jwt_conf] 已存在有效密钥，保持不变：$TARGET"
        exit 0
    fi
    echo "[gen_jwt_conf][ERROR] 已存在但缺少有效 secret（至少 32 字节且非模板占位符）：$TARGET" >&2
    echo "[gen_jwt_conf][ERROR] 如需重新生成请加 --force（会使所有已登录会话失效）" >&2
    exit 1
fi

command -v openssl >/dev/null 2>&1 || die "缺少 openssl，无法生成随机密钥"
if ! secret=$(openssl rand -hex 32) || [ "${#secret}" -ne 64 ]; then
    die "openssl 生成随机密钥失败"
fi

umask 077
mkdir -p "$(dirname "$TARGET")"
tmp=$(mktemp "${TARGET}.tmp.XXXXXX")
trap 'rm -f "$tmp"' EXIT
printf 'secret = %s\n' "$secret" > "$tmp"
chmod 600 "$tmp"
mv -f "$tmp" "$TARGET"
chmod 600 "$TARGET"
trap - EXIT
echo "[gen_jwt_conf] 已生成密钥文件：$TARGET"
