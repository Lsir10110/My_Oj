CREATE DATABASE IF NOT EXISTS oj DEFAULT CHARSET utf8mb4;
USE oj;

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
GRANT SELECT, INSERT, UPDATE, DELETE ON oj.* TO 'oj'@'localhost';
FLUSH PRIVILEGES;