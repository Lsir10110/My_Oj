-- M3-2a: 提交记录增加语言字段。存量提交默认 cpp，保持旧行为不变。
ALTER TABLE submission
    ADD COLUMN language VARCHAR(16) NOT NULL DEFAULT 'cpp' AFTER question_number;
