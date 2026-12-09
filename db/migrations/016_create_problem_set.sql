-- 题单（M4-2）：管理员维护的题目集合；每日一题不落表，按日期从在架题目确定性选取。
-- 可重复执行（CREATE IF NOT EXISTS）。
USE l_oj;

CREATE TABLE IF NOT EXISTS problem_set (
    id          BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    title       VARCHAR(64)  NOT NULL,
    description VARCHAR(512) NOT NULL DEFAULT '',
    is_public   TINYINT      NOT NULL DEFAULT 1,   -- 1 公开 / 0 仅管理员可见
    created_by  BIGINT UNSIGNED NOT NULL DEFAULT 0,
    create_time DATETIME     NOT NULL DEFAULT CURRENT_TIMESTAMP,
    update_time DATETIME     NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
    KEY idx_public_update (is_public, update_time)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='题单（M4-2）';

CREATE TABLE IF NOT EXISTS problem_set_item (
    set_id         BIGINT UNSIGNED NOT NULL,
    problem_number INT UNSIGNED    NOT NULL,
    position       INT             NOT NULL DEFAULT 0,  -- 展示顺序，从 0 递增
    PRIMARY KEY (set_id, problem_number),
    KEY idx_set_position (set_id, position)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='题单条目（M4-2）';
