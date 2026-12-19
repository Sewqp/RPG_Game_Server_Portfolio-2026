-- Apply after character_owner.sql. A receipt and the token credit commit together.
CREATE TABLE IF NOT EXISTS dungeon_receipt (
  run_id BINARY(16) NOT NULL,
  character_id BIGINT UNSIGNED NOT NULL,
  map_id INT UNSIGNED NOT NULL,
  tokens INT UNSIGNED NOT NULL,
  cleared_at TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,
  PRIMARY KEY(run_id,character_id),
  KEY recent_clears(character_id,cleared_at),
  FOREIGN KEY(character_id) REFERENCES `character`(character_id)
) ENGINE=InnoDB;

CREATE TABLE IF NOT EXISTS dungeon_wallet (
  character_id BIGINT UNSIGNED PRIMARY KEY,
  tokens BIGINT UNSIGNED NOT NULL DEFAULT 0,
  FOREIGN KEY(character_id) REFERENCES `character`(character_id)
) ENGINE=InnoDB;
