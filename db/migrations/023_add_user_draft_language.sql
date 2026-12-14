-- A1: 草稿按语言隔离。
-- 旧数据没有语言信息，统一回填 cpp（旧 API 的默认语言也是 cpp）。
ALTER TABLE user_draft
    ADD COLUMN language VARCHAR(16) NOT NULL DEFAULT 'cpp' AFTER question_number,
    DROP PRIMARY KEY,
    ADD PRIMARY KEY (user_id, question_number, language);
