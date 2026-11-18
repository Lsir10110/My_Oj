-- 007: 修正历史时间戳的时区（UTC -> 东八区）
--
-- 背景：主机和 MySQL 都按 UTC 走，建库初期 NOW() / CURRENT_TIMESTAMP 写进去的是 UTC 时间，
-- 页面直接显示，东八区用户看到的时间比本地慢 8 小时。
-- 修复分两步：
--   1) 代码侧：db_conf.hpp 的 ApplySessionTz() 在每个连接建立后执行 SET time_zone = '+08:00'，
--      之后 NOW() 写进来的就是北京时间；
--   2) 本脚本：把修复之前写进去的历史数据整体 +8 小时。
--
-- 用 schema_migration 记一次账，保证重复执行不会把时间又加 8 小时。

CREATE TABLE IF NOT EXISTS schema_migration (
    name       VARCHAR(64) NOT NULL PRIMARY KEY,
    applied_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP
) ENGINE = InnoDB DEFAULT CHARSET = utf8mb4;

UPDATE submission
   SET create_time = DATE_ADD(create_time, INTERVAL 8 HOUR),
       judge_time  = DATE_ADD(judge_time, INTERVAL 8 HOUR)
 WHERE create_time IS NOT NULL
   AND NOT EXISTS (SELECT 1 FROM schema_migration WHERE name = '007_fix_timezone');

UPDATE admin_log
   SET create_time = DATE_ADD(create_time, INTERVAL 8 HOUR)
 WHERE create_time IS NOT NULL
   AND NOT EXISTS (SELECT 1 FROM schema_migration WHERE name = '007_fix_timezone');

UPDATE problem
   SET create_time = DATE_ADD(create_time, INTERVAL 8 HOUR),
       update_time = DATE_ADD(update_time, INTERVAL 8 HOUR)
 WHERE create_time IS NOT NULL
   AND NOT EXISTS (SELECT 1 FROM schema_migration WHERE name = '007_fix_timezone');

INSERT IGNORE INTO schema_migration (name) VALUES ('007_fix_timezone');
