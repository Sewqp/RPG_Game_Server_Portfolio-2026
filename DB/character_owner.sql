-- users_table.sql 및 character 테이블 생성 후 적용. 기존 캐릭터는 검증한 계정에만 별도 연결.
CREATE TABLE IF NOT EXISTS character_owner (
  character_id BIGINT UNSIGNED PRIMARY KEY,
  user_id BIGINT UNSIGNED NOT NULL,
  KEY idx_owner_user (user_id),
  FOREIGN KEY (character_id) REFERENCES `character` (character_id) ON DELETE CASCADE,
  FOREIGN KEY (user_id) REFERENCES users (user_id) ON DELETE CASCADE
) ENGINE=InnoDB;
