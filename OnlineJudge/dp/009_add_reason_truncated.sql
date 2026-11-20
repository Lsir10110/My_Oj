-- 第 46 轮：提交记录补上 reason（结论说明）与 truncated（输出是否被截断）
-- 只执行一次；重复执行会报 Duplicate column name，可忽略。
USE l_oj;

ALTER TABLE submission
    ADD COLUMN reason VARCHAR(255) NOT NULL DEFAULT '' AFTER status,
    ADD COLUMN truncated TINYINT NOT NULL DEFAULT 0 AFTER stderr;
