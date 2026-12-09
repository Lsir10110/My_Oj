-- 018: 用户草稿（M4-4a 自动保存）。
-- 一个用户一道题一份草稿；提交成功/手动重置时由应用层删除，不保留历史版本。
-- 草稿正文只由登录用户本人读写（服务端按 JWT 的 sub 定位），接口不接受 user_id 参数。
CREATE TABLE IF NOT EXISTS user_draft (
  user_id BIGINT UNSIGNED NOT NULL,
  question_number VARCHAR(8) NOT NULL,
  code MEDIUMTEXT NOT NULL,
  created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
  updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
  PRIMARY KEY (user_id, question_number),
  KEY idx_user_draft_updated (user_id, updated_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;
