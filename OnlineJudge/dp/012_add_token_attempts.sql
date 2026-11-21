-- 第 47 轮 E1.5：验证码注册
-- 6 位数字码需要"错误次数"与来源 IP（限流按 IP 统计）
USE l_oj;

ALTER TABLE email_token
    ADD COLUMN attempts TINYINT NOT NULL DEFAULT 0 AFTER used,
    ADD COLUMN ip VARCHAR(64) NOT NULL DEFAULT '' AFTER attempts;
