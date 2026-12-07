-- ============================================================
-- 008_seed_tags.sql —— 给已有 13 道题补一批初始标签（N5）
--
-- 为什么要有这个脚本：
--   problem.tags 从 P2 起就预留了，但一直没人往里写，题库页的"按标签筛选"
--   就只能看到一个空下拉。这里按知识点给已有题目补一份起步数据。
--
-- 约定（与 admin_control.hpp 的 NormalizeTags 保持一致）：
--   * 逗号分隔、**不带空格**——题库页用 FIND_IN_SET 过滤，带空格会漏
--   * 一道题最多 8 个标签，单个标签不超过 16 字节
--
-- 可重复执行：只在 tags 为空时写入，管理员改过的标签不会被覆盖。
-- ============================================================

UPDATE problem SET tags = '数学,字符串'      WHERE number = 1  AND (tags IS NULL OR tags = '');
UPDATE problem SET tags = '数组'            WHERE number = 2  AND (tags IS NULL OR tags = '');
UPDATE problem SET tags = '数组,前缀和'      WHERE number = 3  AND (tags IS NULL OR tags = '');
UPDATE problem SET tags = '数组,哈希表'      WHERE number = 4  AND (tags IS NULL OR tags = '');
UPDATE problem SET tags = '数学,动态规划'    WHERE number = 5  AND (tags IS NULL OR tags = '');
UPDATE problem SET tags = '字符串,双指针'    WHERE number = 6  AND (tags IS NULL OR tags = '');
UPDATE problem SET tags = '链表'            WHERE number = 7  AND (tags IS NULL OR tags = '');
UPDATE problem SET tags = '数组,二分查找'    WHERE number = 8  AND (tags IS NULL OR tags = '');
UPDATE problem SET tags = '二叉树,递归'      WHERE number = 9  AND (tags IS NULL OR tags = '');
UPDATE problem SET tags = '动态规划,二分查找' WHERE number = 10 AND (tags IS NULL OR tags = '');
UPDATE problem SET tags = '回溯'            WHERE number = 11 AND (tags IS NULL OR tags = '');
UPDATE problem SET tags = '哈希表,链表,设计' WHERE number = 12 AND (tags IS NULL OR tags = '');
UPDATE problem SET tags = '数学'            WHERE number = 13 AND (tags IS NULL OR tags = '');
