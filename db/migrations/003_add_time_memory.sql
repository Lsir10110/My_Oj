-- S9：给提交记录加上"耗时 / 峰值内存"。
-- 只加列、不改已有列，老数据默认 0（表示当时没有度量）。
-- 用法（oj 账号对 l_oj 有全部权限，不需要 root）：
--   mysql -uoj -poj123456 -D l_oj < db/migrations/003_add_time_memory.sql
ALTER TABLE submission
    ADD COLUMN time_ms INT UNSIGNED NOT NULL DEFAULT 0 COMMENT '用户程序 CPU 时间(ms)' AFTER mem_limit,
    ADD COLUMN memory_kb INT UNSIGNED NOT NULL DEFAULT 0 COMMENT '用户程序峰值内存(KB)' AFTER time_ms;
