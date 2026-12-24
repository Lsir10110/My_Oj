-- 026: 补充 7 个专题题单，丰富首页与题单页内容。
-- 幂等：按标题判断；已存在则跳过；条目按 (set_id, problem_number) 去重。

INSERT INTO problem_set (title, description, is_public, created_by)
SELECT '数组与滑动窗口',
       '用前缀和、双指针和滑动窗口处理连续区间问题，重点练习边界与窗口收缩。',
       1, 0 FROM DUAL
WHERE NOT EXISTS (SELECT 1 FROM problem_set WHERE title = '数组与滑动窗口');

INSERT INTO problem_set (title, description, is_public, created_by)
SELECT '二分与分治',
       '从第一个大于等于 x 的位置，到区间最值和逆序对，熟悉二分与分治的写法。',
       1, 0 FROM DUAL
WHERE NOT EXISTS (SELECT 1 FROM problem_set WHERE title = '二分与分治');

INSERT INTO problem_set (title, description, is_public, created_by)
SELECT '贪心与排序',
       '排序与贪心结合：排队、装载、会议安排和区间覆盖，练习交换论证。',
       1, 0 FROM DUAL
WHERE NOT EXISTS (SELECT 1 FROM problem_set WHERE title = '贪心与排序');

INSERT INTO problem_set (title, description, is_public, created_by)
SELECT '动态规划入门',
       '从 01 背包、零钱兑换到 LCS 与编辑距离，建立状态定义和转移方程的习惯。',
       1, 0 FROM DUAL
WHERE NOT EXISTS (SELECT 1 FROM problem_set WHERE title = '动态规划入门');

INSERT INTO problem_set (title, description, is_public, created_by)
SELECT '数论与组合数学',
       '整数拆分、快速幂、欧拉函数与中国剩余定理，补全数论常用工具。',
       1, 0 FROM DUAL
WHERE NOT EXISTS (SELECT 1 FROM problem_set WHERE title = '数论与组合数学');

INSERT INTO problem_set (title, description, is_public, created_by)
SELECT '图论与最短路',
       '并查集、拓扑排序、Dijkstra 与最小生成树，覆盖图论入门主线。',
       1, 0 FROM DUAL
WHERE NOT EXISTS (SELECT 1 FROM problem_set WHERE title = '图论与最短路');

INSERT INTO problem_set (title, description, is_public, created_by)
SELECT '栈、队列与链表',
       '用栈、队列和链表解决括号、滑动窗口、最小栈与链表操作问题。',
       1, 0 FROM DUAL
WHERE NOT EXISTS (SELECT 1 FROM problem_set WHERE title = '栈、队列与链表');

INSERT IGNORE INTO problem_set_item (set_id, problem_number, position)
SELECT s.id, v.n, v.p
FROM problem_set s
JOIN (
    SELECT 24 AS n, 1 AS p UNION ALL SELECT 25, 2 UNION ALL SELECT 26, 3
    UNION ALL SELECT 33, 4 UNION ALL SELECT 35, 5 UNION ALL SELECT 36, 6
) v
WHERE s.title = '数组与滑动窗口';

INSERT IGNORE INTO problem_set_item (set_id, problem_number, position)
SELECT s.id, v.n, v.p
FROM problem_set s
JOIN (
    SELECT 64 AS n, 1 AS p UNION ALL SELECT 65, 2 UNION ALL SELECT 73, 3
    UNION ALL SELECT 79, 4 UNION ALL SELECT 84, 5 UNION ALL SELECT 87, 6
) v
WHERE s.title = '二分与分治';

INSERT IGNORE INTO problem_set_item (set_id, problem_number, position)
SELECT s.id, v.n, v.p
FROM problem_set s
JOIN (
    SELECT 22 AS n, 1 AS p UNION ALL SELECT 68, 2 UNION ALL SELECT 72, 3
    UNION ALL SELECT 74, 4 UNION ALL SELECT 77, 5 UNION ALL SELECT 82, 6
    UNION ALL SELECT 85, 7 UNION ALL SELECT 88, 8
) v
WHERE s.title = '贪心与排序';

INSERT IGNORE INTO problem_set_item (set_id, problem_number, position)
SELECT s.id, v.n, v.p
FROM problem_set s
JOIN (
    SELECT 97 AS n, 1 AS p UNION ALL SELECT 98, 2 UNION ALL SELECT 99, 3
    UNION ALL SELECT 100, 4 UNION ALL SELECT 101, 5 UNION ALL SELECT 108, 6
) v
WHERE s.title = '动态规划入门';

INSERT IGNORE INTO problem_set_item (set_id, problem_number, position)
SELECT s.id, v.n, v.p
FROM problem_set s
JOIN (
    SELECT 93 AS n, 1 AS p UNION ALL SELECT 94, 2 UNION ALL SELECT 102, 3
    UNION ALL SELECT 103, 4 UNION ALL SELECT 106, 5 UNION ALL SELECT 111, 6
) v
WHERE s.title = '数论与组合数学';

INSERT IGNORE INTO problem_set_item (set_id, problem_number, position)
SELECT s.id, v.n, v.p
FROM problem_set s
JOIN (
    SELECT 122 AS n, 1 AS p UNION ALL SELECT 124, 2 UNION ALL SELECT 125, 3
    UNION ALL SELECT 126, 4 UNION ALL SELECT 127, 5 UNION ALL SELECT 134, 6
    UNION ALL SELECT 135, 7
) v
WHERE s.title = '图论与最短路';

INSERT IGNORE INTO problem_set_item (set_id, problem_number, position)
SELECT s.id, v.n, v.p
FROM problem_set s
JOIN (
    SELECT 50 AS n, 1 AS p UNION ALL SELECT 52, 2 UNION ALL SELECT 53, 3
    UNION ALL SELECT 118, 4 UNION ALL SELECT 119, 5 UNION ALL SELECT 120, 6
    UNION ALL SELECT 121, 7 UNION ALL SELECT 132, 8 UNION ALL SELECT 133, 9
) v
WHERE s.title = '栈、队列与链表';
