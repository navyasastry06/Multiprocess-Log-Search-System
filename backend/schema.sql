-- MySQL schema for the unified log dataset
-- Create the database first, then run this file.
CREATE DATABASE IF NOT EXISTS log_analytics
  CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
USE log_analytics;

CREATE TABLE IF NOT EXISTS logs (
    record_id VARCHAR(80) NOT NULL PRIMARY KEY,
    source_dataset VARCHAR(40) NOT NULL,
    source_line_id BIGINT NULL,
    event_timestamp DATETIME(6) NULL,
    timestamp_is_complete BOOLEAN NOT NULL DEFAULT FALSE,
    severity_raw VARCHAR(40) NULL,
    severity_category VARCHAR(20) NULL,
    component VARCHAR(255) NULL,
    content LONGTEXT NULL,
    event_id VARCHAR(100) NULL,
    event_template LONGTEXT NULL,
    raw_record JSON NOT NULL,
    INDEX idx_logs_timestamp (event_timestamp),
    INDEX idx_logs_severity_time (severity_category, event_timestamp),
    INDEX idx_logs_source (source_dataset),
    INDEX idx_logs_event_id (source_dataset, event_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

-- Example queries after importing combined_logs_30000.csv via phpMyAdmin:
-- Filter by normalized severity:
-- SELECT * FROM logs WHERE severity_category = 'ERROR';
-- Filter by complete timestamp range:
-- SELECT * FROM logs WHERE event_timestamp >= '2016-01-01 00:00:00'
--   AND event_timestamp < '2017-01-01 00:00:00';
-- Combine severity and time filters:
-- SELECT * FROM logs WHERE severity_category IN ('ERROR','FATAL','SEVERE')
--   AND event_timestamp BETWEEN '2016-01-01 00:00:00' AND '2017-01-01 00:00:00';
-- Rows without a complete source date/year have event_timestamp NULL; their original
-- date/time fields remain available inside raw_record and should not be assigned a guessed year.
