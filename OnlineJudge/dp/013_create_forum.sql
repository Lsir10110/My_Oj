-- 论坛（F1）：版块 / 帖子 / 回复 / 点赞 / 举报
-- 设计见 docs/forum-design.md §7；可重复执行（CREATE IF NOT EXISTS + INSERT IGNORE）。
USE l_oj;

CREATE TABLE IF NOT EXISTS forum_board (
    id          BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    slug        VARCHAR(32)  NOT NULL,
    name        VARCHAR(32)  NOT NULL,
    description VARCHAR(200) NOT NULL DEFAULT '',
    min_role    TINYINT      NOT NULL DEFAULT 0,   -- 0 登录用户可发，1 仅管理员
    sort_order  INT          NOT NULL DEFAULT 0,
    status      TINYINT      NOT NULL DEFAULT 0,   -- 0 正常，1 停用
    create_time DATETIME     NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE KEY uk_slug (slug)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='论坛版块';

INSERT IGNORE INTO forum_board (slug, name, description, min_role, sort_order) VALUES
('notice', '站务公告', '站点公告、规则与维护通知', 1, 10),
('help',   '提问求助', '环境、使用与题目之外的疑问', 0, 20),
('chat',   '闲聊灌水', '学习之外的闲聊',           0, 30);

CREATE TABLE IF NOT EXISTS forum_post (
    id               BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    board_id         BIGINT UNSIGNED NOT NULL DEFAULT 0,  -- 0 表示题目讨论
    question_number  VARCHAR(8)  NOT NULL DEFAULT '',     -- '' 表示综合版块
    kind             TINYINT     NOT NULL DEFAULT 0,      -- 0 讨论，1 题解
    title            VARCHAR(120) NOT NULL,
    body             MEDIUMTEXT  NOT NULL,                -- Markdown 原文
    author_id        BIGINT UNSIGNED NOT NULL,
    status           TINYINT     NOT NULL DEFAULT 0,      -- 0 正常，1 隐藏/删除
    is_pinned        TINYINT     NOT NULL DEFAULT 0,
    is_featured      TINYINT     NOT NULL DEFAULT 0,
    accepted_reply_id BIGINT UNSIGNED NOT NULL DEFAULT 0,
    reply_count      INT NOT NULL DEFAULT 0,
    like_count       INT NOT NULL DEFAULT 0,
    view_count       INT NOT NULL DEFAULT 0,
    last_active_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    create_time      DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    update_time      DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    KEY idx_board (board_id, status, is_pinned, last_active_time),
    KEY idx_question (question_number, status, kind, is_pinned, last_active_time),
    KEY idx_author (author_id, status, id),
    KEY idx_recent (status, last_active_time)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='论坛主题（讨论/题解）';

CREATE TABLE IF NOT EXISTS forum_reply (
    id          BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    post_id     BIGINT UNSIGNED NOT NULL,
    author_id   BIGINT UNSIGNED NOT NULL,
    body        TEXT NOT NULL,                 -- Markdown 原文，1–10000 字节
    status      TINYINT NOT NULL DEFAULT 0,    -- 0 正常，1 隐藏/删除
    like_count  INT NOT NULL DEFAULT 0,
    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    update_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    KEY idx_post (post_id, status, id),
    KEY idx_author (author_id, id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='论坛回复';

CREATE TABLE IF NOT EXISTS forum_like (
    id          BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    user_id     BIGINT UNSIGNED NOT NULL,
    target_type TINYINT NOT NULL,              -- 1 帖子，2 回复
    target_id   BIGINT UNSIGNED NOT NULL,
    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE KEY uk_user_target (user_id, target_type, target_id),
    KEY idx_target (target_type, target_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='点赞';

CREATE TABLE IF NOT EXISTS forum_report (
    id          BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    target_type TINYINT NOT NULL,              -- 1 帖子，2 回复
    target_id   BIGINT UNSIGNED NOT NULL,
    reporter_id BIGINT UNSIGNED NOT NULL,
    reason      VARCHAR(255) NOT NULL,
    status      TINYINT NOT NULL DEFAULT 0,    -- 0 待处理，1 已处理，2 驳回
    handler_id  BIGINT UNSIGNED NOT NULL DEFAULT 0,
    handle_note VARCHAR(255) NOT NULL DEFAULT '',
    handle_time DATETIME NULL,
    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE KEY uk_reporter_target (reporter_id, target_type, target_id),
    KEY idx_status (status, id),
    KEY idx_target (target_type, target_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='举报';
