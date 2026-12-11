-- 第 47 轮（E0）：账号身份模型
--
-- 背景：账号 = 注册手段（邮箱，未来可扩展手机号）+ 用户名 + 密码。
--       邮箱在业务上是"登录凭据"而不是资料字段，所以单独成表；
--       这样以后加手机号只是多一行 type='phone'，登录判定与 user 表都不用动。
--
-- 执行：mysql -uoj -p l_oj < db/migrations/010_add_identity.sql
-- 注意：本脚本只执行一次（ALTER 不是幂等的）。

USE l_oj;

-- 1) 令牌版本号：改密/重置密码时 +1，JWT 里的 tv 与它对不上即失效
ALTER TABLE user ADD COLUMN token_version INT NOT NULL DEFAULT 0 AFTER status;

-- 2) 身份表（一个用户可以有多个身份，但同一 (type, value) 全局唯一）
CREATE TABLE IF NOT EXISTS user_identity (
    id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    user_id BIGINT UNSIGNED NOT NULL,
    type VARCHAR(16) NOT NULL COMMENT 'email；未来 phone',
    value VARCHAR(128) NOT NULL COMMENT '邮箱统一 lower+trim；手机 E.164',
    verified TINYINT NOT NULL DEFAULT 0,
    is_primary TINYINT NOT NULL DEFAULT 1,
    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE KEY uk_type_value (type, value),
    KEY idx_user (user_id)
) ENGINE = InnoDB DEFAULT CHARSET = utf8mb4;

-- 3) 存量邮箱搬进身份表（本机目前 email 全为空串，这一步只是形式）
INSERT IGNORE INTO user_identity (user_id, type, value, verified, is_primary)
SELECT id, 'email', LOWER(TRIM(email)), 0, 1
FROM user
WHERE email <> '';

-- 4) 去掉 user.email，避免"同一事实两处存储"造成漂移
ALTER TABLE user DROP COLUMN email;
