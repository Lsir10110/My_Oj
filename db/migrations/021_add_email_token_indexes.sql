-- 第 4 批运维收尾：email_token 查询/清理索引
-- 只加索引，不改列；ALTER 不是幂等的，只执行一次（release.sh 会记入 schema_migration）。
USE l_oj;

ALTER TABLE email_token
    ADD KEY idx_email_purpose_time (email, purpose, create_time),
    ADD KEY idx_ip_purpose_time (ip, purpose, create_time),
    ADD KEY idx_user_purpose_time (user_id, purpose, create_time),
    ADD KEY idx_expire_used (expire_time, used),
    ADD KEY idx_used_create (used, create_time);
