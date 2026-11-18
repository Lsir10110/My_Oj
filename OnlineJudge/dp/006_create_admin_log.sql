-- P7：管理端操作审计
-- 目的：谁在什么时候对哪道题做了什么。只增不改，不做删除入口（要清理由 DBA 手工处理）。
USE l_oj;

CREATE TABLE IF NOT EXISTS admin_log (
    id          BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    admin_id    BIGINT UNSIGNED NOT NULL DEFAULT 0,
    admin_name  VARCHAR(64)  NOT NULL DEFAULT '',
    action      VARCHAR(32)  NOT NULL,              -- create / update / offline / restore / case_add / case_update / case_delete
    target      VARCHAR(64)  NOT NULL DEFAULT '',   -- 题目号，或 case:<题号>#<序号>
    detail      VARCHAR(1024) NOT NULL DEFAULT '',
    ip          VARCHAR(64)  NOT NULL DEFAULT '',
    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    KEY idx_time (create_time, id)
) ENGINE = InnoDB DEFAULT CHARSET = utf8mb4;
