-- 判题完成时间：指标按“判完”的时间窗口统计，不再用提交时间近似
ALTER TABLE submission
    ADD COLUMN finish_time DATETIME NULL AFTER judge_time,
    ADD KEY idx_finish (finish_time);

-- 历史数据：done 的记录用 judge_time（没有则 create_time）补齐
UPDATE submission
   SET finish_time = COALESCE(judge_time, create_time)
 WHERE state = 'done' AND finish_time IS NULL;
