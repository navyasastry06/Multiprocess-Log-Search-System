#include "logsearch/e3_query.hpp"
#include "logsearch/e2_index.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <climits>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <unordered_set>

namespace ls {

namespace {

std::string upper_copy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    return s;
}

std::string trim_copy(const std::string& s) {
    std::size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    std::size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::vector<std::string> dedup_tokens_ordered(const std::string& text) {
    std::vector<std::string> raw = tokenize(text);
    std::vector<std::string> out;
    out.reserve(raw.size());
    std::unordered_set<std::string> seen;
    for (auto& tok : raw) {
        if (seen.insert(tok).second) {
            out.push_back(std::move(tok));
        }
    }
    return out;
}

// Formats a vector of strings into a PostgreSQL text[] literal suitable for
// binding to a single $N::text[] parameter via PQexecParams.
std::string format_pg_text_array(const std::vector<std::string>& items) {
    std::string out = "{";
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out.push_back(',');
        out.push_back('"');
        for (char c : items[i]) {
            if (c == '\\' || c == '"') {
                out.push_back('\\');
            }
            out.push_back(c);
        }
        out.push_back('"');
    }
    out.push_back('}');
    return out;
}

bool split_source_filter(const std::string& raw_source,
                         const std::string& raw_component,
                         std::string& out_dataset,
                         std::string& out_component,
                         std::string& error) {
    std::string src = trim_copy(raw_source);
    std::string comp = trim_copy(raw_component);
    if (!src.empty()) {
        const auto slash = src.find('/');
        if (slash != std::string::npos) {
            out_dataset = trim_copy(src.substr(0, slash));
            std::string inline_comp = trim_copy(src.substr(slash + 1));
            if (out_dataset.empty() || inline_comp.empty()) {
                error = "invalid source filter format; expected 'dataset' or 'dataset/component'";
                return false;
            }
            if (!comp.empty() && lower(comp) != lower(inline_comp)) {
                error = "conflicting source component and component filters";
                return false;
            }
            out_component = inline_comp;
        } else {
            out_dataset = src;
            out_component = comp;
        }
    } else {
        out_dataset.clear();
        out_component = comp;
    }
    return true;
}

bool validate_and_normalize_query(const Query& input,
                                 Query& norm,
                                 std::vector<std::string>& tokens,
                                 std::string& filter_dataset,
                                 std::string& filter_component,
                                 std::string& error) {
    if (input.from_ts < 0 || input.to_ts < 0 || input.from_ts > input.to_ts) {
        error = "invalid timestamp range: expected 0 <= from_ts <= to_ts";
        return false;
    }
    if (input.limit < 0 || input.offset < 0) {
        error = "invalid pagination: limit and offset must be non-negative";
        return false;
    }

    norm = input;
    norm.term = trim_copy(input.term);

    if (!trim_copy(input.severity).empty()) {
        if (!is_valid_severity(input.severity)) {
            error = "invalid severity filter: '" + input.severity + "'";
            return false;
        }
        norm.severity = normalize_severity(input.severity);
    } else {
        norm.severity.clear();
    }

    if (!split_source_filter(input.source, input.component, filter_dataset, filter_component, error)) {
        return false;
    }
    norm.source = filter_dataset;
    norm.component = filter_component;

    tokens = dedup_tokens_ordered(norm.term);
    return true;
}

bool check_db_index_populated(PgConnection& conn, std::string& error) {
    std::string q_err;
    PgResult res = conn.exec_params(
        "SELECT EXISTS(SELECT 1 FROM public.index_term) AS has_terms, "
        "       EXISTS(SELECT 1 FROM public.record_term) AS has_postings",
        std::vector<std::string>{},
        q_err
    );
    if (!res.is_tuples_ok() || res.row_count() == 0) {
        error = q_err.empty() ? "failed to verify database index tables" : q_err;
        return false;
    }
    const bool has_terms = (res.value(0, 0) == "t");
    const bool has_postings = (res.value(0, 1) == "t");
    if (!has_terms || !has_postings) {
        error = "database inverted index mappings (index_term / record_term) are missing or unpopulated";
        return false;
    }
    return true;
}

LogRecord row_to_record(const PgResult& res, int row, int col_offset) {
    LogRecord r;
    r.record_id = res.value(row, col_offset + 0);
    const std::string eng_id = res.value(row, col_offset + 1);
    r.id = eng_id.empty() ? 0ULL : std::stoull(eng_id);
    const std::string ts_str = res.value(row, col_offset + 2);
    r.timestamp = ts_str.empty() ? 0 : std::stoll(ts_str);
    r.timestamp_is_complete = (res.value(row, col_offset + 3) == "t");
    r.severity_raw = res.value(row, col_offset + 4);
    r.severity = res.value(row, col_offset + 5);
    r.source_dataset = res.value(row, col_offset + 6);
    r.component = res.value(row, col_offset + 7);
    r.source = r.component.empty() ? r.source_dataset : (r.source_dataset + "/" + r.component);
    r.message = res.value(row, col_offset + 8);
    r.event_id = res.value(row, col_offset + 9);
    r.event_template = res.value(row, col_offset + 10);
    return r;
}

bool validate_tsv_index_state(const std::string& log_path,
                              const std::string& index_path,
                              IndexCheckpoint& out_cp,
                              std::string& error) {
    out_cp = IndexCheckpoint{};
    std::error_code ec;
    if (!std::filesystem::exists(log_path, ec) || ec) {
        error = "log file does not exist: " + log_path;
        return false;
    }
    if (!std::filesystem::exists(index_path, ec) || ec) {
        error = "index file does not exist: " + index_path;
        return false;
    }

    const std::uint64_t actual_log_size = std::filesystem::file_size(log_path, ec);
    if (ec) {
        error = "cannot stat log file: " + log_path;
        return false;
    }
    const std::uint64_t actual_index_size = std::filesystem::file_size(index_path, ec);
    if (ec) {
        error = "cannot stat index file: " + index_path;
        return false;
    }

    const std::string cp_path = get_checkpoint_path(index_path);
    std::string cp_err;
    if (!load_checkpoint(cp_path, out_cp, cp_err) || !out_cp.valid) {
        error = cp_err.empty() ? ("invalid or missing checkpoint file: " + cp_path) : cp_err;
        out_cp = IndexCheckpoint{};
        return false;
    }

    if (out_cp.index_size != actual_index_size) {
        error = "index file size mismatch against checkpoint";
        out_cp = IndexCheckpoint{};
        return false;
    }

    std::uint64_t actual_checksum = 0;
    std::string chk_err;
    if (!compute_index_checksum(index_path, actual_checksum, chk_err)) {
        error = chk_err.empty() ? "failed to compute index checksum" : chk_err;
        out_cp = IndexCheckpoint{};
        return false;
    }
    if (actual_checksum != out_cp.index_checksum) {
        error = "index checksum mismatch against checkpoint";
        out_cp = IndexCheckpoint{};
        return false;
    }

    if (out_cp.log_offset > actual_log_size) {
        error = "checkpoint log offset exceeds log file size";
        out_cp = IndexCheckpoint{};
        return false;
    }

    std::uint64_t actual_fp = 0;
    std::string fp_err;
    if (!compute_log_fingerprint(log_path, out_cp.log_offset, actual_fp, fp_err)) {
        error = fp_err.empty() ? "failed to compute log prefix fingerprint" : fp_err;
        out_cp = IndexCheckpoint{};
        return false;
    }
    if (actual_fp != out_cp.log_fingerprint) {
        error = "log prefix fingerprint mismatch against checkpoint";
        out_cp = IndexCheckpoint{};
        return false;
    }

    return true;
}

void split_tsv_source(const std::string& raw_source,
                      std::string& out_dataset,
                      std::string& out_component) {
    const auto slash = raw_source.find('/');
    if (slash == std::string::npos) {
        out_dataset = raw_source;
        out_component.clear();
    } else {
        out_dataset = raw_source.substr(0, slash);
        out_component = raw_source.substr(slash + 1);
    }
}

void enrich_tsv_record(LogRecord& r) {
    r.record_id = std::to_string(r.id);
    r.timestamp_is_complete = (r.timestamp > 0);
    r.severity_raw = r.severity;
    r.severity = r.severity.empty() ? "UNKNOWN" : normalize_severity(r.severity);
    split_tsv_source(r.source, r.source_dataset, r.component);
}

} // namespace

std::string normalize_severity(const std::string& raw) {
    std::string u = upper_copy(trim_copy(raw));
    if (u == "WARNING") return "WARN";
    return u;
}

bool is_valid_severity(const std::string& severity) {
    const std::string norm = normalize_severity(severity);
    return norm == "DEBUG" || norm == "VERBOSE" || norm == "INFO" ||
           norm == "NOTICE" || norm == "WARN" || norm == "ERROR" ||
           norm == "SEVERE" || norm == "CRITICAL" || norm == "ALERT" ||
           norm == "EMERGENCY" || norm == "FATAL" || norm == "UNKNOWN";
}

bool check_health(HealthStatus& out, PgConnectionPool* pool) {
    out = HealthStatus{};
    const auto t0 = std::chrono::steady_clock::now();

    PgConnectionPool& target_pool = pool ? *pool : default_db_pool();
    for (int attempt = 0; attempt < 2; ++attempt) {
        out.error.clear();
        PooledConnection lease;
        if (!target_pool.acquire(lease, out.error)) {
            const auto t1 = std::chrono::steady_clock::now();
            out.check_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            return false;
        }

        std::string q_err;
        PgResult res = lease->exec_params(
            "SELECT EXISTS(SELECT 1 FROM public.logs) AS has_logs, "
            "       EXISTS(SELECT 1 FROM public.index_term) AS has_terms, "
            "       EXISTS(SELECT 1 FROM public.record_term) AS has_postings",
            std::vector<std::string>{},
            q_err
        );
        if (!res.is_tuples_ok() || res.row_count() == 0) {
            const bool stale_reused = lease.reused() && !lease->is_alive();
            if (!lease->is_alive()) lease.mark_broken();
            if (stale_reused && attempt == 0) continue;
            out.error = q_err.empty() ? "health check query failed" : q_err;
            const auto t1 = std::chrono::steady_clock::now();
            out.check_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            return false;
        }

        out.db_connected = true;
        const bool has_terms = (res.value(0, 1) == "t");
        const bool has_postings = (res.value(0, 2) == "t");
        out.index_populated = has_terms && has_postings;
        if (!out.index_populated) {
            out.error = "database inverted index tables (index_term / record_term) are not populated";
        }
        out.ok = out.db_connected && out.index_populated;
        const auto t1 = std::chrono::steady_clock::now();
        out.check_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return out.ok;
    }

    const auto t1 = std::chrono::steady_clock::now();
    out.check_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return false;
}

bool list_sources(std::vector<std::string>& out_sources,
                  std::string& error,
                  PgConnectionPool* pool) {
    out_sources.clear();
    error.clear();

    PgConnectionPool& target_pool = pool ? *pool : default_db_pool();
    for (int attempt = 0; attempt < 2; ++attempt) {
        error.clear();
        PooledConnection lease;
        if (!target_pool.acquire(lease, error)) {
            return false;
        }

        PgResult res = lease->exec_params(
            "SELECT source_dataset FROM public.source ORDER BY source_dataset ASC",
            std::vector<std::string>{},
            error
        );
        if (!res.is_tuples_ok()) {
            const bool stale_reused = lease.reused() && !lease->is_alive();
            if (!lease->is_alive()) lease.mark_broken();
            if (stale_reused && attempt == 0) continue;
            return false;
        }

        out_sources.reserve(static_cast<std::size_t>(res.row_count()));
        for (int i = 0; i < res.row_count(); ++i) {
            out_sources.push_back(res.value(i, 0));
        }
        return true;
    }
    return false;
}

bool search_logs(const Query& query,
                 QueryResult& result,
                 std::string& error,
                 PgConnectionPool* pool) {
    error.clear();
    result = QueryResult{};

    const auto total_t0 = std::chrono::steady_clock::now();

    Query norm;
    std::vector<std::string> tokens;
    std::string filter_dataset;
    std::string filter_component;
    if (!validate_and_normalize_query(query, norm, tokens, filter_dataset, filter_component, error)) {
        return false;
    }

    result.normalized_query = norm;
    result.tokens = tokens;

    const bool has_filters = !norm.severity.empty() || !filter_dataset.empty() ||
                             !filter_component.empty() || norm.from_ts > 0 ||
                             norm.to_ts < INT64_MAX;

    // Empty or punctuation-only keyword query returns 0 results without error.
    // (When norm.term is empty AND filters are present, run indexed filter-only search.)
    if (tokens.empty() && (!norm.term.empty() || !has_filters)) {
        const auto total_t1 = std::chrono::steady_clock::now();
        result.latency_ms = std::chrono::duration<double, std::milli>(total_t1 - total_t0).count();
        return true;
    }

    PgConnectionPool& target_pool = pool ? *pool : default_db_pool();

    for (int conn_attempt = 0; conn_attempt < 2; ++conn_attempt) {
        error.clear();
        result.records.clear();
        result.total_matches = 0;
        result.candidate_count = 0;

        PooledConnection lease;
        if (!target_pool.acquire(lease, error)) {
            return false;
        }
        result.connect_ms = lease.acquire_connect_ms();
        result.used_reused_connection = lease.reused();

        std::vector<std::string> candidate_ids;

        if (!tokens.empty()) {
            const auto cand_t0 = std::chrono::steady_clock::now();

            // Build positional parameter placeholders ($1, $2, ..., $k)
            std::ostringstream in_list;
            std::vector<std::string> term_params;
            term_params.reserve(tokens.size() + 1);
            for (std::size_t i = 0; i < tokens.size(); ++i) {
                if (i > 0) in_list << ", ";
                in_list << '$' << (i + 1);
                term_params.push_back(tokens[i]);
            }

            // Step 1: Verify terms against public.index_term
            const std::string term_sql =
                "SELECT it.term FROM public.index_term it WHERE it.term IN (" + in_list.str() + ")";
            PgResult term_res = lease->exec_params(term_sql, term_params, error);
            if (!term_res.is_tuples_ok()) {
                const bool stale_reused = lease.reused() && !lease->is_alive();
                if (!lease->is_alive()) lease.mark_broken();
                if (stale_reused && conn_attempt == 0) continue;
                return false;
            }

            const std::size_t matched_term_count = static_cast<std::size_t>(term_res.row_count());
            if (matched_term_count == 0) {
                // Confirm index_term / record_term are actually populated before returning 0 results
                if (!check_db_index_populated(*lease.get(), error)) {
                    const bool stale_reused = lease.reused() && !lease->is_alive();
                    if (!lease->is_alive()) lease.mark_broken();
                    if (stale_reused && conn_attempt == 0) continue;
                    return false;
                }
                const auto cand_t1 = std::chrono::steady_clock::now();
                result.candidate_ms = std::chrono::duration<double, std::milli>(cand_t1 - cand_t0).count();
                result.latency_ms = std::chrono::duration<double, std::milli>(cand_t1 - total_t0).count();
                return true;
            }

            if (norm.mode == MatchMode::AND && matched_term_count < tokens.size()) {
                // At least one required AND term does not exist in index_term
                const auto cand_t1 = std::chrono::steady_clock::now();
                result.candidate_ms = std::chrono::duration<double, std::milli>(cand_t1 - cand_t0).count();
                result.latency_ms = std::chrono::duration<double, std::milli>(cand_t1 - total_t0).count();
                return true;
            }

            // Step 2: Retrieve candidate record_ids from public.record_term
            std::string cand_sql;
            if (norm.mode == MatchMode::AND) {
                term_params.push_back(std::to_string(tokens.size()));
                cand_sql =
                    "SELECT rt.record_id "
                    "FROM public.record_term rt "
                    "JOIN public.index_term it ON it.term = rt.term "
                    "WHERE it.term IN (" + in_list.str() + ") "
                    "GROUP BY rt.record_id "
                    "HAVING COUNT(*) = $" + std::to_string(term_params.size());
            } else {
                cand_sql =
                    "SELECT DISTINCT rt.record_id "
                    "FROM public.record_term rt "
                    "JOIN public.index_term it ON it.term = rt.term "
                    "WHERE it.term IN (" + in_list.str() + ")";
            }

            PgResult cand_res = lease->exec_params(cand_sql, term_params, error);
            if (!cand_res.is_tuples_ok()) {
                const bool stale_reused = lease.reused() && !lease->is_alive();
                if (!lease->is_alive()) lease.mark_broken();
                if (stale_reused && conn_attempt == 0) continue;
                return false;
            }

            candidate_ids.reserve(static_cast<std::size_t>(cand_res.row_count()));
            for (int i = 0; i < cand_res.row_count(); ++i) {
                candidate_ids.push_back(cand_res.value(i, 0));
            }

            const auto cand_t1 = std::chrono::steady_clock::now();
            result.candidate_ms = std::chrono::duration<double, std::milli>(cand_t1 - cand_t0).count();
            result.candidate_count = candidate_ids.size();

            if (candidate_ids.empty()) {
                // Ensure record_term itself is not empty/missing if terms existed in index_term
                if (!check_db_index_populated(*lease.get(), error)) {
                    const bool stale_reused = lease.reused() && !lease->is_alive();
                    if (!lease->is_alive()) lease.mark_broken();
                    if (stale_reused && conn_attempt == 0) continue;
                    return false;
                }
                result.latency_ms = std::chrono::duration<double, std::milli>(cand_t1 - total_t0).count();
                return true;
            }
        }

        // Step 3: Filter & paginate against public.logs
        const auto fetch_t0 = std::chrono::steady_clock::now();

        std::vector<std::string> sql_params;
        std::vector<std::string> where_clauses;

        auto add_param = [&](const std::string& val) -> std::string {
            sql_params.push_back(val);
            return "$" + std::to_string(sql_params.size());
        };

        if (!candidate_ids.empty()) {
            std::string p = add_param(format_pg_text_array(candidate_ids));
            where_clauses.push_back("l.record_id = ANY(" + p + "::text[])");
        }

        if (!norm.severity.empty()) {
            if (norm.severity == "UNKNOWN") {
                where_clauses.push_back("l.severity_category IS NULL");
            } else if (norm.severity == "WARN") {
                where_clauses.push_back("l.severity_category IN ('WARN', 'WARNING')");
            } else {
                std::string p = add_param(norm.severity);
                where_clauses.push_back("l.severity_category = " + p);
            }
        }

        if (!filter_dataset.empty()) {
            std::string p = add_param(filter_dataset);
            where_clauses.push_back(
                "l.source_dataset = COALESCE("
                "(SELECT s.source_dataset FROM public.source s WHERE LOWER(s.source_dataset) = LOWER(" + p + ") LIMIT 1), "
                + p + ")");
        }

        if (!filter_component.empty()) {
            std::string p = add_param(filter_component);
            where_clauses.push_back("LOWER(COALESCE(l.component, '')) = LOWER(" + p + ")");
        }

        if (norm.from_ts > 0) {
            std::string p = add_param(std::to_string(norm.from_ts));
            where_clauses.push_back(
                "l.event_timestamp IS NOT NULL AND l.event_timestamp >= to_timestamp(" + p + "::double precision)");
        }

        if (norm.to_ts < INT64_MAX) {
            std::string p = add_param(std::to_string(norm.to_ts + 1));
            if (norm.from_ts > 0) {
                where_clauses.push_back("l.event_timestamp < to_timestamp(" + p + "::double precision)");
            } else {
                where_clauses.push_back(
                    "(l.event_timestamp IS NULL OR l.event_timestamp < to_timestamp(" + p + "::double precision))");
            }
        }

        std::ostringstream where_sql;
        if (!where_clauses.empty()) {
            where_sql << "WHERE ";
            for (std::size_t i = 0; i < where_clauses.size(); ++i) {
                if (i > 0) where_sql << " AND ";
                where_sql << where_clauses[i];
            }
        }

        std::ostringstream page_sql;
        page_sql << "ORDER BY engine_record_id ASC ";
        if (norm.limit > 0) {
            std::string p = add_param(std::to_string(norm.limit));
            page_sql << "LIMIT " << p << "::bigint ";
        }
        if (norm.offset > 0) {
            std::string p = add_param(std::to_string(norm.offset));
            page_sql << "OFFSET " << p << "::bigint ";
        }

        const std::string final_sql =
            "WITH matched AS ("
            "  SELECT "
            "    l.record_id, "
            "    l.engine_record_id, "
            "    COALESCE(FLOOR(EXTRACT(EPOCH FROM l.event_timestamp))::bigint, 0) AS ts_epoch, "
            "    l.timestamp_is_complete, "
            "    COALESCE(l.severity_raw, '') AS severity_raw, "
            "    CASE "
            "      WHEN l.severity_category IS NULL THEN 'UNKNOWN' "
            "      WHEN UPPER(l.severity_category) = 'WARNING' THEN 'WARN' "
            "      ELSE UPPER(l.severity_category) "
            "    END AS severity, "
            "    l.source_dataset, "
            "    COALESCE(l.component, '') AS component, "
            "    COALESCE(l.content, '') AS content, "
            "    COALESCE(l.event_id, '') AS event_id, "
            "    COALESCE(l.event_template, '') AS event_template "
            "  FROM public.logs l "
            "  " + where_sql.str() +
            "), total AS ("
            "  SELECT COUNT(*)::bigint AS total_matches FROM matched"
            ") "
            "SELECT "
            "  t.total_matches, "
            "  p.record_id, p.engine_record_id, p.ts_epoch, p.timestamp_is_complete, "
            "  p.severity_raw, p.severity, p.source_dataset, p.component, "
            "  p.content, p.event_id, p.event_template "
            "FROM total t "
            "LEFT JOIN LATERAL (SELECT * FROM matched " + page_sql.str() + ") p ON TRUE";

        PgResult fetch_res = lease->exec_params(final_sql, sql_params, error);
        if (!fetch_res.is_tuples_ok()) {
            const bool stale_reused = lease.reused() && !lease->is_alive();
            if (!lease->is_alive()) lease.mark_broken();
            if (stale_reused && conn_attempt == 0) continue;
            return false;
        }

        if (fetch_res.row_count() > 0) {
            const std::string tot_str = fetch_res.value(0, 0);
            result.total_matches = tot_str.empty() ? 0 : static_cast<std::size_t>(std::stoull(tot_str));
            if (tokens.empty()) {
                result.candidate_count = result.total_matches;
            }
            result.records.reserve(static_cast<std::size_t>(fetch_res.row_count()));
            for (int i = 0; i < fetch_res.row_count(); ++i) {
                if (fetch_res.is_null(i, 1)) continue; // LEFT JOIN LATERAL produced stats-only row
                result.records.push_back(row_to_record(fetch_res, i, 1));
            }
        }

        const auto fetch_t1 = std::chrono::steady_clock::now();
        result.fetch_ms = std::chrono::duration<double, std::milli>(fetch_t1 - fetch_t0).count();
        result.latency_ms = std::chrono::duration<double, std::milli>(fetch_t1 - total_t0).count();
        return true;
    }

    return false;
}

std::vector<LogRecord> search_logs(const Query& query, std::string& error) {
    QueryResult res;
    if (!search_logs(query, res, error, nullptr)) {
        return {};
    }
    return std::move(res.records);
}

bool search_logs_tsv(const std::string& log_path,
                     const std::string& index_path,
                     const Query& query,
                     QueryResult& result,
                     std::string& error) {
    error.clear();
    result = QueryResult{};
    const auto total_t0 = std::chrono::steady_clock::now();

    Query norm;
    std::vector<std::string> tokens;
    std::string filter_dataset;
    std::string filter_component;
    if (!validate_and_normalize_query(query, norm, tokens, filter_dataset, filter_component, error)) {
        return false;
    }

    result.normalized_query = norm;
    result.tokens = tokens;

    const bool has_filters = !norm.severity.empty() || !filter_dataset.empty() ||
                             !filter_component.empty() || norm.from_ts > 0 ||
                             norm.to_ts < INT64_MAX;

    if (tokens.empty() && (!norm.term.empty() || !has_filters)) {
        const auto total_t1 = std::chrono::steady_clock::now();
        result.latency_ms = std::chrono::duration<double, std::milli>(total_t1 - total_t0).count();
        return true;
    }

    const auto cand_t0 = std::chrono::steady_clock::now();
    IndexCheckpoint cp;
    if (!validate_tsv_index_state(log_path, index_path, cp, error)) {
        return false;
    }

    InvertedIndex idx;
    if (!load_index(index_path, idx, error)) {
        return false;
    }

    std::set<unsigned long long> ids;
    const bool use_id_set = !tokens.empty();
    if (use_id_set) {
        if (norm.mode == MatchMode::AND) {
            auto first_it = idx.find(tokens[0]);
            if (first_it == idx.end()) {
                const auto cand_t1 = std::chrono::steady_clock::now();
                result.candidate_ms = std::chrono::duration<double, std::milli>(cand_t1 - cand_t0).count();
                result.latency_ms = std::chrono::duration<double, std::milli>(cand_t1 - total_t0).count();
                return true;
            }
            ids = first_it->second;
            for (std::size_t i = 1; i < tokens.size(); ++i) {
                auto it = idx.find(tokens[i]);
                if (it == idx.end()) {
                    const auto cand_t1 = std::chrono::steady_clock::now();
                    result.candidate_ms = std::chrono::duration<double, std::milli>(cand_t1 - cand_t0).count();
                    result.latency_ms = std::chrono::duration<double, std::milli>(cand_t1 - total_t0).count();
                    return true;
                }
                std::set<unsigned long long> intersected;
                std::set_intersection(ids.begin(), ids.end(),
                                      it->second.begin(), it->second.end(),
                                      std::inserter(intersected, intersected.begin()));
                ids = std::move(intersected);
                if (ids.empty()) {
                    const auto cand_t1 = std::chrono::steady_clock::now();
                    result.candidate_ms = std::chrono::duration<double, std::milli>(cand_t1 - cand_t0).count();
                    result.latency_ms = std::chrono::duration<double, std::milli>(cand_t1 - total_t0).count();
                    return true;
                }
            }
        } else {
            for (const auto& tok : tokens) {
                auto it = idx.find(tok);
                if (it != idx.end()) {
                    ids.insert(it->second.begin(), it->second.end());
                }
            }
            if (ids.empty()) {
                const auto cand_t1 = std::chrono::steady_clock::now();
                result.candidate_ms = std::chrono::duration<double, std::milli>(cand_t1 - cand_t0).count();
                result.latency_ms = std::chrono::duration<double, std::milli>(cand_t1 - total_t0).count();
                return true;
            }
        }
    }

    const auto cand_t1 = std::chrono::steady_clock::now();
    result.candidate_ms = std::chrono::duration<double, std::milli>(cand_t1 - cand_t0).count();
    result.candidate_count = use_id_set ? ids.size() : 0;

    if (cp.log_offset == 0 || cp.indexed_records == 0) {
        result.latency_ms = std::chrono::duration<double, std::milli>(cand_t1 - total_t0).count();
        return true;
    }

    const auto fetch_t0 = std::chrono::steady_clock::now();
    std::ifstream in(log_path, std::ios::binary);
    if (!in) {
        error = "cannot open log file";
        return false;
    }

    std::vector<LogRecord> matched;
    std::string line;
    LogRecord r;
    while (in && !in.eof()) {
        const std::streampos pos = in.tellg();
        if (pos == std::streampos(-1) || pos < 0 ||
            static_cast<std::uint64_t>(pos) >= cp.log_offset) {
            break;
        }
        if (!std::getline(in, line)) break;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (!parse_record(line, r)) continue;
        if (use_id_set && ids.find(r.id) == ids.end()) continue;

        enrich_tsv_record(r);

        if (!norm.severity.empty() && r.severity != norm.severity) continue;
        if (!filter_dataset.empty()) {
            if (lower(r.source_dataset) != lower(filter_dataset)) continue;
            if (!filter_component.empty() && lower(r.component) != lower(filter_component)) continue;
        } else if (!filter_component.empty()) {
            if (lower(r.component) != lower(filter_component)) continue;
        }
        if (norm.from_ts > 0 && (r.timestamp == 0 || r.timestamp < norm.from_ts)) continue;
        if (norm.to_ts < INT64_MAX && r.timestamp > norm.to_ts && !(norm.from_ts == 0 && r.timestamp == 0)) continue;

        matched.push_back(std::move(r));
    }

    std::sort(matched.begin(), matched.end(), [](const LogRecord& a, const LogRecord& b) {
        return a.id < b.id;
    });

    result.total_matches = matched.size();
    if (!use_id_set) {
        result.candidate_count = result.total_matches;
    }

    const std::size_t off = static_cast<std::size_t>(norm.offset);
    if (off < matched.size()) {
        const std::size_t end = (norm.limit > 0)
            ? std::min(matched.size(), off + static_cast<std::size_t>(norm.limit))
            : matched.size();
        result.records.reserve(end - off);
        for (std::size_t i = off; i < end; ++i) {
            result.records.push_back(std::move(matched[i]));
        }
    }

    const auto fetch_t1 = std::chrono::steady_clock::now();
    result.fetch_ms = std::chrono::duration<double, std::milli>(fetch_t1 - fetch_t0).count();
    result.latency_ms = std::chrono::duration<double, std::milli>(fetch_t1 - total_t0).count();
    return true;
}

std::vector<LogRecord> search_logs_tsv(const std::string& log_path,
                                       const std::string& index_path,
                                       const Query& query,
                                       std::string& error) {
    QueryResult res;
    if (!search_logs_tsv(log_path, index_path, query, res, error)) {
        return {};
    }
    return std::move(res.records);
}

bool check_health_tsv(const std::string& log_path,
                      const std::string& index_path,
                      HealthStatus& out) {
    out = HealthStatus{};
    const auto t0 = std::chrono::steady_clock::now();

    std::error_code ec;
    const bool has_log = std::filesystem::exists(log_path, ec) && !ec;
    const bool has_idx = std::filesystem::exists(index_path, ec) && !ec;
    if (!has_log || !has_idx) {
        out.error = !has_log
            ? ("producer log file does not exist: " + log_path)
            : ("inverted index file does not exist: " + index_path);
        const auto t1 = std::chrono::steady_clock::now();
        out.check_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return false;
    }

    IndexCheckpoint cp;
    if (!validate_tsv_index_state(log_path, index_path, cp, out.error)) {
        const auto t1 = std::chrono::steady_clock::now();
        out.check_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return false;
    }

    out.index_populated = (cp.indexed_records > 0);
    if (!out.index_populated) {
        out.error = "producer inverted index is empty; run ingestion and indexing first";
    }
    out.ok = out.index_populated;

    const auto t1 = std::chrono::steady_clock::now();
    out.check_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return out.ok;
}

bool list_sources_tsv(const std::string& log_path,
                      const std::string& index_path,
                      std::vector<std::string>& out_sources,
                      std::string& error) {
    out_sources.clear();
    error.clear();

    std::error_code ec;
    const bool has_log = std::filesystem::exists(log_path, ec) && !ec;
    const bool has_idx = std::filesystem::exists(index_path, ec) && !ec;
    if (!has_idx) {
        if (!has_log) {
            return true;
        }
        // Log exists without index yet: do not expose unindexed source names.
        return true;
    }

    IndexCheckpoint cp;
    if (!validate_tsv_index_state(log_path, index_path, cp, error)) {
        return false;
    }

    if (cp.log_offset == 0 || cp.indexed_records == 0) {
        return true;
    }

    std::ifstream in(log_path, std::ios::binary);
    if (!in) {
        error = "cannot open log file: " + log_path;
        return false;
    }

    std::set<std::string> unique_sources;
    std::string line;
    LogRecord r;
    while (in && !in.eof()) {
        const std::streampos pos = in.tellg();
        if (pos == std::streampos(-1) || pos < 0 ||
            static_cast<std::uint64_t>(pos) >= cp.log_offset) {
            break;
        }
        if (!std::getline(in, line)) break;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (!parse_record(line, r)) continue;

        std::string ds;
        std::string comp;
        split_tsv_source(r.source, ds, comp);
        if (!ds.empty()) {
            unique_sources.insert(std::move(ds));
        }
    }

    out_sources.assign(unique_sources.begin(), unique_sources.end());
    return true;
}

} // namespace ls
