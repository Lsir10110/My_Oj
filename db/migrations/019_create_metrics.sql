-- ============================================================
-- M2-1a：运行指标采样
-- 每分钟一条，供 /admin/metrics 趋势和告警判断使用。
-- 只增不改；由 oj_server 后台线程按 OJ_METRIC_RETENTION_DAYS 清理。
-- ============================================================
USE l_oj;

CREATE TABLE IF NOT EXISTS metric_sample (
    id              BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    sample_time     DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    pending         INT NOT NULL DEFAULT 0,
    judging         INT NOT NULL DEFAULT 0,
    done            INT NOT NULL DEFAULT 0,
    total           INT NOT NULL DEFAULT 0,
    online_machines INT NOT NULL DEFAULT 0,
    total_machines  INT NOT NULL DEFAULT 0,
    recent_done     INT NOT NULL DEFAULT 0,
    recent_failed   INT NOT NULL DEFAULT 0,
    avg_time_ms     INT NOT NULL DEFAULT 0,
    max_time_ms     INT NOT NULL DEFAULT 0,
    KEY idx_time (sample_time, id)
) ENGINE = InnoDB DEFAULT CHARSET = utf8mb4 COMMENT = '运行指标采样（M2-1）';
