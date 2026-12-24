-- ============================================================
-- S3：新增 submission 表（已有库升级用，可重复执行）
-- 全新安装请按 README 依次执行 db/migrations/001–026，不要跳过前面的迁移。
-- 用法：mysql -uoj -poj123456 -D l_oj < db/migrations/002_create_submission.sql
-- ============================================================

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
