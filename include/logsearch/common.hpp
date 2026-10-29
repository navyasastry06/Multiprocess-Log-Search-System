#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ls {
struct LogRecord {
    std::uint64_t id{};
    std::int64_t timestamp{};
    std::string severity;
    std::string source;
    std::string message;
};
struct Query {
    std::string term;
    std::string severity;
    std::int64_t from_ts = 0;
    std::int64_t to_ts = INT64_MAX;
};
std::string serialize(const LogRecord& r);
bool parse_record(const std::string& line, LogRecord& out);
std::string lower(std::string s);
std::vector<std::string> tokenize(const std::string& text);
}
