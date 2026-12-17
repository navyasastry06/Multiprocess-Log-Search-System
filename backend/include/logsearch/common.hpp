#pragma once
#include <climits>
#include <cstdint>
#include <string>
#include <vector>

namespace ls {

enum class MatchMode {
    AND,
    OR
};

struct LogRecord {
    std::uint64_t id{};
    std::int64_t timestamp{};
    std::string severity;
    std::string source;
    std::string message;

    // Optional rich metadata populated from PostgreSQL public.logs
    std::string record_id;
    std::string source_dataset;
    std::string component;
    std::string severity_raw;
    std::string event_id;
    std::string event_template;
    bool timestamp_is_complete = false;

    LogRecord() = default;
    LogRecord(std::uint64_t id_,
              std::int64_t ts_,
              std::string sev_,
              std::string src_,
              std::string msg_)
        : id(id_),
          timestamp(ts_),
          severity(std::move(sev_)),
          source(std::move(src_)),
          message(std::move(msg_)) {}
};

struct Query {
    std::string term;
    std::string severity;
    std::string source;
    std::string component;
    std::int64_t from_ts = 0;
    std::int64_t to_ts = INT64_MAX;
    MatchMode mode = MatchMode::AND;
    std::int64_t limit = 0;   // 0 means unlimited
    std::int64_t offset = 0;
};

std::string serialize(const LogRecord& r);
bool parse_record(const std::string& line, LogRecord& out);
std::string lower(std::string s);
std::vector<std::string> tokenize(const std::string& text);

} // namespace ls
