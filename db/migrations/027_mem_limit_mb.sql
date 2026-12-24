-- ============================================================
-- 027：题目/提交记录的内存限制单位统一为 MB
--
-- 历史数据以 KB 存储（默认 30000，即约 30MB）。现在按 MB 存储，
-- 旧值向上取整（30000 KB -> 30 MB、32768 KB -> 32 MB），保证不会收紧限制。
-- 判题协议 compile_server 仍使用 KB，由 judge_control 在发送前乘 1024。
-- 只转换 >= 1024 的旧值，避免重复执行时把已经转换过的 MB 再转一次。
-- ============================================================
USE l_oj;

UPDATE problem
   SET mem_limit = CEIL(mem_limit / 1024)
 WHERE mem_limit >= 1024;

UPDATE submission
   SET mem_limit = CEIL(mem_limit / 1024)
 WHERE mem_limit >= 1024;

ALTER TABLE problem
    MODIFY mem_limit INT UNSIGNED NOT NULL DEFAULT 30 COMMENT 'MB';

ALTER TABLE submission
    MODIFY mem_limit INT NOT NULL DEFAULT 0 COMMENT '单位 MB';
