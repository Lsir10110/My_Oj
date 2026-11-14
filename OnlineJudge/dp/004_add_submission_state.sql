-- S11a：提交记录加"判题状态"，为异步判题队列做准备
--
-- state 的三态：
--   pending  排队中，等待 worker 认领
--   judging  已被 worker 认领，正在判
--   done     判完（老记录默认就是它）
-- judge_time 记录"开始判"的时间，用来发现卡死的 judging（worker 崩了/重启了）
--
-- 可重复执行：列/索引已存在会报错，用 --force 或在客户端里忽略 1060/1061 即可。

USE l_oj;

ALTER TABLE submission
    ADD COLUMN state VARCHAR(16) NOT NULL DEFAULT 'done' AFTER memory_kb,
    ADD COLUMN judge_time DATETIME NULL DEFAULT NULL AFTER create_time,
    ADD KEY idx_state_id (state, id);
