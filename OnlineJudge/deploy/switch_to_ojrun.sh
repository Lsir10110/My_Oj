#!/bin/bash
# 以 root 执行：把判题机切换成"直接以专用低权限用户启动"的形态，并收紧相关权限。
#
#   sudo ./deploy/switch_to_ojrun.sh
#
# 做四件事：
#   1. temp/ 归判题用户所有，且只有它能读写（服务身份和临时文件属主一致）
#   2. token 文件只给属主和判题用户组读（oj_server 仍以自己的用户读自己那份）
#   3. 收紧仓库里不该给判题用户看的目录
#   4. 安装 systemd 单元并启动（没有 systemd 就打印手动启动命令）
set -euo pipefail

RUN_USER="${OJ_RUN_USER:-ojrun}"
REPO="$(cd "$(dirname "$0")/.." && pwd)"
CS="$REPO/compile_server"

if ! id "$RUN_USER" >/dev/null 2>&1; then
    echo "用户 $RUN_USER 不存在，先建：useradd -r -s /sbin/nologin $RUN_USER"
    exit 1
fi

echo "== 1) temp/ 交给 $RUN_USER，权限 700"
chown -R "$RUN_USER:$RUN_USER" "$CS/temp"
chmod 700 "$CS/temp"

echo "== 2) token 只给属主和 $RUN_USER 组读"
if [ -f "$CS/conf/judge_token" ]; then
    chgrp "$RUN_USER" "$CS/conf/judge_token"
    chmod 640 "$CS/conf/judge_token"
fi

echo "== 3) 收紧不该给判题用户看的目录（oj_server 以自己的用户跑）"
[ -d "$REPO/oj_server" ] && chmod 750 "$REPO/oj_server"
[ -f "$REPO/oj_server/conf/judge_token" ] && chmod 640 "$REPO/oj_server/conf/judge_token"

echo "== 4) 安装并启动 systemd 单元"
if command -v systemctl >/dev/null 2>&1; then
    # 先停掉手动拉起的旧进程，避免 SO_REUSEPORT 让两个实例同时绑 8081
    pkill -x compile_server 2>/dev/null || true
    sleep 0.5
    install -m 644 "$REPO/deploy/compile_server.service" /etc/systemd/system/compile_server.service
    systemctl daemon-reload
    systemctl enable --now compile_server
    sleep 1
    systemctl --no-pager --lines=5 status compile_server || true
else
    echo "没有 systemd，手动启动："
    echo "  sudo -u $RUN_USER $CS/compile_server 8081"
fi

echo
echo "== 当前判题服务身份（应该是 $RUN_USER，不是 root）"
ps -o uid,user,cmd -C compile_server || true
echo
echo "== 记得：以 systemd 方式运行时，回归脚本的 --offline 分支要用"
echo "   OJ_START_CMD='sudo systemctl restart compile_server' ./test/judge_regression.sh --offline"
