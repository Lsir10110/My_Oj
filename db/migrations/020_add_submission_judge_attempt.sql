-- 020: 判题认领令牌。worker 认领时自增，回填时带上令牌，
-- 防止超时重置后旧 worker 把新 worker 正在判/已判完的结果覆盖掉。
ALTER TABLE submission
    ADD COLUMN judge_attempt INT NOT NULL DEFAULT 0 AFTER state;
