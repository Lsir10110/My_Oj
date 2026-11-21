-- 第 47 轮 E1：邮箱验证 / 重置密码令牌
-- 注意：库里只存 sha256(token)，明文只出现在邮件链接中
USE l_oj;

CREATE TABLE IF NOT EXISTS email_token (
    id          BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    user_id     BIGINT UNSIGNED NOT NULL,
    email       VARCHAR(128) NOT NULL,
    token_hash  CHAR(64) NOT NULL,
    purpose     VARCHAR(16) NOT NULL,             -- verify | reset
    expire_time DATETIME NOT NULL,
    used        TINYINT NOT NULL DEFAULT 0,
    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE KEY uk_token (token_hash),
    KEY idx_user_purpose (user_id, purpose)
) ENGINE = InnoDB DEFAULT CHARSET = utf8mb4;
