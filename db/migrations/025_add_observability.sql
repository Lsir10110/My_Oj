-- ============================================================
-- D3-a: 可观测性数据基础
--   submission 增加排队/编译/墙钟耗时、重排次数和模式快照
--   metric_sample 增加趋势列（D3-b 开始写入）
--   judge_event 记录判题机后端请求失败尝试（短期保留）
-- 只增列/增表，不修改已有字段；旧数据按 0/空处理。
-- ============================================================
ALTER TABLE submission
    ADD COLUMN mode VARCHAR(8) NOT NULL DEFAULT '' AFTER language,
    ADD COLUMN enqueued_at DATETIME NULL DEFAULT NULL AFTER create_time,
    ADD COLUMN queue_wait_ms INT UNSIGNED NOT NULL DEFAULT 0,
    ADD COLUMN compile_time_ms INT UNSIGNED NOT NULL DEFAULT 0,
    ADD COLUMN run_wall_ms INT UNSIGNED NOT NULL DEFAULT 0,
    ADD COLUMN requeue_count INT UNSIGNED NOT NULL DEFAULT 0;

-- 存量提交的模式快照尽量回填；非数字题号（如 TESTQ）保持空。
UPDATE submission s
JOIN problem p ON p.number = CAST(s.question_number AS UNSIGNED)
SET s.mode = p.mode
WHERE s.mode = '' AND s.question_number REGEXP '^[0-9]+$';

-- 仍在排队的旧记录用创建时间作为本轮排队起点。
UPDATE submission
SET enqueued_at = create_time
WHERE state IN ('pending', 'judging') AND enqueued_at IS NULL;

ALTER TABLE metric_sample
    ADD COLUMN avg_wait_ms INT UNSIGNED NOT NULL DEFAULT 0,
    ADD COLUMN max_wait_ms INT UNSIGNED NOT NULL DEFAULT 0,
    ADD COLUMN avg_compile_ms INT UNSIGNED NOT NULL DEFAULT 0,
    ADD COLUMN max_compile_ms INT UNSIGNED NOT NULL DEFAULT 0,
    ADD COLUMN avg_run_wall_ms INT UNSIGNED NOT NULL DEFAULT 0,
    ADD COLUMN max_run_wall_ms INT UNSIGNED NOT NULL DEFAULT 0,
    ADD COLUMN recent_requeues INT UNSIGNED NOT NULL DEFAULT 0,
    ADD COLUMN recent_backend_failures INT UNSIGNED NOT NULL DEFAULT 0,
    ADD COLUMN min_disk_free_mb INT UNSIGNED NOT NULL DEFAULT 0,
    ADD COLUMN sum_temp_bytes BIGINT UNSIGNED NOT NULL DEFAULT 0;

CREATE TABLE IF NOT EXISTS judge_event (
    id            BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    submission_id BIGINT UNSIGNED NOT NULL DEFAULT 0,
    judge_attempt INT UNSIGNED NOT NULL DEFAULT 0,
    event_type    VARCHAR(24) NOT NULL,
    machine       VARCHAR(64) NOT NULL DEFAULT '',
    code          VARCHAR(32) NOT NULL DEFAULT '',
    detail        VARCHAR(255) NOT NULL DEFAULT '',
    create_time   DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (id),
    KEY idx_submission_id (submission_id, id),
    KEY idx_event_time (create_time, id),
    KEY idx_event_type_time (event_type, create_time)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4
  COMMENT='判题诊断事件（D3）';
