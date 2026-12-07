-- ============================================================
-- P2：题目元数据入库（D1 拍板方案 B）
--
-- 为什么要有这张表：题目列表、难度筛选、标签分类、分页这些需求本质上是"查询"，
-- 用 questions.list 这种按行切分的文本文件做只能全量扫；而判题时读的题面/用例
-- 又必须走文件（毫秒级、路径确定）。所以这里只搬"元数据"，正文继续留在文件里。
--
-- 本文件由 questions.list 逐行生成，不手抄 —— 手抄最容易漏掉第 13 题这种后加的题。
-- 可重复执行：重复 INSERT 走 ON DUPLICATE KEY UPDATE，不会插出重复题号。
-- ============================================================
CREATE DATABASE IF NOT EXISTS l_oj DEFAULT CHARACTER SET utf8mb4;
USE l_oj;

CREATE TABLE IF NOT EXISTS problem (
    id          INT UNSIGNED NOT NULL AUTO_INCREMENT,
    number      INT UNSIGNED NOT NULL COMMENT '题号，判题与提交记录都用它关联',
    title       VARCHAR(128) NOT NULL,
    star        VARCHAR(16)  NOT NULL DEFAULT '' COMMENT '难度：简单/中等/困难',
    cpu_limit   INT UNSIGNED NOT NULL DEFAULT 1 COMMENT '秒',
    mem_limit   INT UNSIGNED NOT NULL DEFAULT 30000 COMMENT 'KB',
    mode        VARCHAR(8)   NOT NULL DEFAULT 'func' COMMENT 'func=函数式 / acm=标准输入输出',
    status      TINYINT      NOT NULL DEFAULT 0 COMMENT '0 正常 / 1 已下线（软删）',
    tags        VARCHAR(255) DEFAULT NULL COMMENT '预留：逗号分隔的标签，功能后续再做',
    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    update_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
    PRIMARY KEY (id),
    UNIQUE KEY uk_number (number),
    KEY idx_status_number (status, number)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='题目元数据（正文与用例仍在 questions/N/ 目录）';

INSERT INTO problem (number, title, star, cpu_limit, mem_limit, mode) VALUES
  (1, '判断回文数', '简单', 1, 30000, 'func'),
  (2, '求最大值', '简单', 1, 30000, 'func'),
  (3, '数组求和', '简单', 1, 30000, 'func'),
  (4, '两数之和', '简单', 1, 30000, 'func'),
  (5, '斐波那契数', '简单', 1, 30000, 'func'),
  (6, '反转字符串', '中等', 1, 30000, 'func'),
  (7, '合并两个有序链表', '中等', 1, 30000, 'func'),
  (8, '搜索旋转排序数组', '中等', 1, 30000, 'func'),
  (9, '二叉树的最大深度', '中等', 1, 30000, 'func'),
  (10, '最长递增子序列', '中等', 1, 30000, 'func'),
  (11, '全排列', '中等', 1, 30000, 'func'),
  (12, 'LRU缓存', '困难', 1, 30000, 'func'),
  (13, 'A+B问题', '简单', 1, 30000, 'acm')
ON DUPLICATE KEY UPDATE
    title     = VALUES(title),
    star      = VALUES(star),
    cpu_limit = VALUES(cpu_limit),
    mem_limit = VALUES(mem_limit),
    mode      = VALUES(mode);
