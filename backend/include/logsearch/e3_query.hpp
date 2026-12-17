#pragma once
#include "logsearch/common.hpp"
#include "logsearch/db.hpp"
#include <cstddef>
#include <string>
#include <vector>

namespace ls {

struct QueryResult {
    Query normalized_query;
    std::vector<std::string> tokens;
    std::size_t total_matches = 0;
    std::size_t candidate_count = 0;
    double connect_ms = 0.0;
    double candidate_ms = 0.0;
    double fetch_ms = 0.0;
    double latency_ms = 0.0;
    bool used_reused_connection = false;
    std::vector<LogRecord> records;
};

struct HealthStatus {
    bool ok = false;
    bool db_connected = false;
    bool index_populated = false;
    double check_ms = 0.0;
    std::string error;
};

/// Normalizes severity strings (uppercases and maps WARNING -> WARN).
std::string normalize_severity(const std::string& raw);

/// Validates whether a non-empty severity string is a recognized severity category.
bool is_valid_severity(const std::string& severity);

/// Verifies live PostgreSQL connectivity and that index_term/record_term are populated.
bool check_health(HealthStatus& out, PgConnectionPool* pool = nullptr);

/// Lists distinct source_dataset values from public.source.
bool list_sources(std::vector<std::string>& out_sources,
                  std::string& error,
                  PgConnectionPool* pool = nullptr);

/// Primary E3 search: queries the live Supabase PostgreSQL database using
/// public.index_term, public.record_term, and public.logs.
bool search_logs(const Query& query,
                 QueryResult& result,
                 std::string& error,
                 PgConnectionPool* pool = nullptr);

/// Convenience wrapper returning only the matched records from Supabase PostgreSQL.
std::vector<LogRecord> search_logs(const Query& query, std::string& error);

/// Explicit offline TSV search mode (kept strictly separate from normal Supabase search).
bool search_logs_tsv(const std::string& log_path,
                     const std::string& index_path,
                     const Query& query,
                     QueryResult& result,
                     std::string& error);

/// Convenience wrapper returning only the matched records from local TSV + E2 index.
std::vector<LogRecord> search_logs_tsv(const std::string& log_path,
                                       const std::string& index_path,
                                       const Query& query,
                                       std::string& error);

/// Verifies local E1 log TSV and E2 index/checkpoint integrity and readiness.
bool check_health_tsv(const std::string& log_path,
                      const std::string& index_path,
                      HealthStatus& out);

/// Lists distinct source_dataset values present in the indexed portion of the local TSV log.
bool list_sources_tsv(const std::string& log_path,
                      const std::string& index_path,
                      std::vector<std::string>& out_sources,
                      std::string& error);

} // namespace ls
