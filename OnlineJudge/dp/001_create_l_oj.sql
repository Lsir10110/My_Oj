-- ============================================================
-- 为本项目单独建库 l_oj（需要 root 执行）
--
-- 背景：机器上的 oj 库被另一个 OJ 项目占用，里面有 problems/submissions/
--       sheets/users/tokens 等一套完整表，与本项目自己的 user 表混在一起，
--       两边一旦各自加表，很容易撞名、撞 id。
--
-- 用法（在 OnlineJudge/ 目录下执行一次即可）：
--   sudo mysql < dp/001_create_l_oj.sql
--
-- 脚本可重复执行：建库建表都是 IF NOT EXISTS，账号是 INSERT IGNORE。
-- ============================================================

CREATE DATABASE IF NOT EXISTS l_oj DEFAULT CHARSET utf8mb4;
USE l_oj;

-- 用户表：字段与 oj.user 完全一致，迁移后可直接复用原来的密码哈希
CREATE TABLE IF NOT EXISTS user (
    id            BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    username      VARCHAR(32)  NOT NULL,
    password_hash VARCHAR(128) NOT NULL,
    email         VARCHAR(64)  NOT NULL DEFAULT '',
    role          TINYINT      NOT NULL DEFAULT 0, -- 0普通用户 1管理员
    status        TINYINT      NOT NULL DEFAULT 0, -- 0正常 1封禁
    create_time   DATETIME     NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE KEY uk_username (username)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 应用仍然用 oj 这个 MySQL 账号连接，只是把权限扩到 l_oj 库。
-- 给 ALL 是为了后续新增 submission 等表时不必再找 root。
CREATE USER IF NOT EXISTS 'oj'@'localhost' IDENTIFIED BY 'oj123456';
GRANT ALL PRIVILEGES ON l_oj.* TO 'oj'@'localhost';
FLUSH PRIVILEGES;

-- ---------- 可选：把 oj.user 里已有账号搬过来 ----------
-- 密码哈希算法一致（PBKDF2-HMAC-SHA256），搬过来就能直接登录。
-- 如果执行时报 Unknown database 'oj'，把下面三行删掉再跑。
INSERT IGNORE INTO l_oj.user (id, username, password_hash, email, role, status, create_time)
SELECT id, username, password_hash, email, role, status, create_time FROM oj.user;

SELECT ' l_oj 初始化完成，用户数 = ' AS msg, COUNT(*) AS users FROM l_oj.user;
