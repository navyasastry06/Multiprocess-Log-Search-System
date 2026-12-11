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

/// Normalizes severity strings (uppercases and maps WARNING -> WARN).
std::string normalize_severity(const std::string& raw);

/// Validates whether a non-empty severity string is a recognized severity category.
bool is_valid_severity(const std::string& severity);

/// Primary E3 search: queries the live Supabase PostgreSQL database using
/// public.index_term, public.record_term, and public.logs.
bool search_logs(const Query& query,
                 QueryResult& result,
                 std::string& error,
                 PgConnectionPool* pool = nullptr);

/// Convenience wrapper returning only the matched records from Supabase PostgreSQL.
std::vector<LogRecord> search_logs(const Query& query, std::string& error);

/// Explicit offline TSV search mode (kept strictly separate from normal Supabase search).
std::vector<LogRecord> search_logs_tsv(const std::string& log_path,
                                       const std::string& index_path,
                                       const Query& query,
                                       std::string& error);

} // namespace ls
