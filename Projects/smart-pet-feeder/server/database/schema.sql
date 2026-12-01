CREATE DATABASE IF NOT EXISTS smart_pet_feeder
  CHARACTER SET utf8mb4
  COLLATE utf8mb4_unicode_ci;

USE smart_pet_feeder;

CREATE TABLE IF NOT EXISTS FeedingEvents (
  event_id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
  timestamp TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,
  duration_s INT NOT NULL,
  ATE_g DECIMAL(10,2) NOT NULL,
  code TINYINT NOT NULL,
  device_event_key VARCHAR(36) NOT NULL,
  PRIMARY KEY (event_id),
  UNIQUE KEY uq_device_event_key (device_event_key),
  KEY idx_timestamp_code (timestamp, code),
  CONSTRAINT chk_feeding_event_code CHECK (code IN (-1, 1)),
  CONSTRAINT chk_feeding_grams CHECK (ATE_g >= 0)
) ENGINE=InnoDB;

