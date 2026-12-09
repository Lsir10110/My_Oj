-- 017: 内置三个新手题单，丰富首次部署后的公开页面。
-- 幂等：按标题判断；已存在则跳过；条目按 (set_id, problem_number) 去重。

INSERT INTO problem_set (title, description, is_public, created_by)
SELECT '新手热身：从零开始',
       '第一次来 OJ？先做这几道最基础的读写与模拟题，把提交、编译、结果反馈的流程跑通。',
       1, 0 FROM DUAL
WHERE NOT EXISTS (SELECT 1 FROM problem_set WHERE title = '新手热身：从零开始');

INSERT INTO problem_set (title, description, is_public, created_by)
SELECT '数组基础练习',
       '数组求和、循环移位、去重与矩阵转置——把下标和边界处理练熟。',
       1, 0 FROM DUAL
WHERE NOT EXISTS (SELECT 1 FROM problem_set WHERE title = '数组基础练习');

INSERT INTO problem_set (title, description, is_public, created_by)
SELECT '语法与模拟小练',
       '循环、条件与简单的数学模拟，适合学完语法后找手感。',
       1, 0 FROM DUAL
WHERE NOT EXISTS (SELECT 1 FROM problem_set WHERE title = '语法与模拟小练');

INSERT IGNORE INTO problem_set_item (set_id, problem_number, position)
SELECT s.id, v.n, v.p
FROM problem_set s
JOIN (
    SELECT 13 AS n, 1 AS p UNION ALL SELECT 1, 2 UNION ALL SELECT 2, 3
    UNION ALL SELECT 3, 4 UNION ALL SELECT 4, 5
) v
WHERE s.title = '新手热身：从零开始';

INSERT IGNORE INTO problem_set_item (set_id, problem_number, position)
SELECT s.id, v.n, v.p
FROM problem_set s
JOIN (
    SELECT 14 AS n, 1 AS p UNION ALL SELECT 17, 2 UNION ALL SELECT 19, 3
    UNION ALL SELECT 20, 4 UNION ALL SELECT 21, 5
) v
WHERE s.title = '数组基础练习';

INSERT IGNORE INTO problem_set_item (set_id, problem_number, position)
SELECT s.id, v.n, v.p
FROM problem_set s
JOIN (
    SELECT 5 AS n, 1 AS p UNION ALL SELECT 22, 2 UNION ALL SELECT 23, 3
    UNION ALL SELECT 15, 4 UNION ALL SELECT 27, 5
) v
WHERE s.title = '语法与模拟小练';
