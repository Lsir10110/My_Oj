-- 本项目独立库 l_oj（oj 库被另一个 OJ 项目占用，见 dp/001_create_l_oj.sql）
CREATE DATABASE IF NOT EXISTS l_oj DEFAULT CHARSET utf8mb4;
USE l_oj;

CREATE TABLE IF NOT EXISTS user (
    id            BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    username      VARCHAR(32)  NOT NULL,
    password_hash VARCHAR(128) NOT NULL,
    email         VARCHAR(64)  NOT NULL DEFAULT '',
    role          TINYINT      NOT NULL DEFAULT 0, -- 0普通用户 1管理员
    status        TINYINT      NOT NULL DEFAULT 0, -- 0正常 1封禁
    create_time   DATETIME     NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE KEY uk_username (username)             -- 唯一索引兜底并发重名
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE USER IF NOT EXISTS 'oj'@'localhost' IDENTIFIED BY 'oj123456';
GRANT ALL PRIVILEGES ON l_oj.* TO 'oj'@'localhost';
FLUSH PRIVILEGES;
-- 提交记录（S3）：判题成功后只写不读，列表页在 S4/S5 再消费
CREATE TABLE IF NOT EXISTS submission (
    id              BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    user_id         BIGINT UNSIGNED NOT NULL,             -- 提交人，对应 user.id
    question_number VARCHAR(8)  NOT NULL,                 -- 题目号，如 "1"
    verdict         VARCHAR(8)  NOT NULL,                 -- AC/CE/TLE/MLE/RE/SE
    status          INT         NOT NULL,                 -- compile_server 原始 status
    cpu_limit       INT         NOT NULL DEFAULT 0,        -- 单位秒
    mem_limit       INT         NOT NULL DEFAULT 0,        -- 单位 KB
    code            MEDIUMTEXT  NOT NULL,                 -- 用户提交的原始代码
    stdout          MEDIUMTEXT  NOT NULL DEFAULT (''),    -- 程序输出（落库前截断到 16KB）
    stderr          MEDIUMTEXT  NOT NULL DEFAULT (''),    -- 编译/运行错误
    create_time     DATETIME    NOT NULL DEFAULT CURRENT_TIMESTAMP,
    KEY idx_user_time (user_id, id),                      -- "我的提交"按 id 倒序
    KEY idx_question (question_number)                    -- 按题目筛选
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
