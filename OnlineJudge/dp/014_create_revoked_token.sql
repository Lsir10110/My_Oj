-- 登出黑名单：只存 JWT 的 jti（随机 16 位十六进制）与过期时间。
-- 放在库里而不是进程内存：oj_server 重启、以及将来多实例部署时，已登出的 token 仍然无效。
CREATE TABLE IF NOT EXISTS revoked_token (
    jti         VARCHAR(64)  NOT NULL,
    expire_at   DATETIME     NOT NULL,
    create_time DATETIME     NOT NULL DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (jti),
    KEY idx_expire (expire_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
