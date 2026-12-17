#include "logsearch/e4_http.hpp"
#include "logsearch/e1_ingestion.hpp"
#include "logsearch/e2_index.hpp"
#include "logsearch/e3_query.hpp"
#include "logsearch/e5_recovery.hpp"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace ls {

namespace {

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

bool is_valid_http_version_syntax(const std::string& version) {
    return version.size() == 8 &&
           version.compare(0, 5, "HTTP/") == 0 &&
           std::isdigit(static_cast<unsigned char>(version[5])) &&
           version[6] == '.' &&
           std::isdigit(static_cast<unsigned char>(version[7]));
}

bool is_valid_origin_target(const std::string& target) {
    if (target.empty() || target[0] != '/') return false;
    if (target.size() >= 2 && target[1] == '/') return false;
    if (target.find('#') != std::string::npos) return false;
    for (unsigned char c : target) {
        if (c < 0x20 || c == 0x7F) return false;
    }
    return true;
}

bool parse_int64_strict(const std::string& s, std::int64_t& out) {
    if (s.empty()) return false;
    for (unsigned char c : s) {
        if (!std::isdigit(c)) return false;
    }
    try {
        std::size_t idx = 0;
        long long v = std::stoll(s, &idx);
        if (idx != s.size() || v < 0) return false;
        out = static_cast<std::int64_t>(v);
        return true;
    } catch (...) {
        return false;
    }
}

double finite_or_zero(double v) {
    return std::isfinite(v) ? v : 0.0;
}

std::string trim_copy_http(const std::string& s) {
    std::size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r')) {
        ++start;
    }
    std::size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r')) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string serialize_error_json(const std::string& message) {
    return "{\"error\":\"" + json_escape(message) + "\"}";
}

HttpResponse make_json_error(int status,
                             const char* status_text,
                             const std::string& message,
                             bool is_auth_or_admin = false,
                             const std::string& cors_origin = "",
                             bool cors_credentials = false,
                             int retry_after_seconds = 0,
                             const std::string& allow_methods = "") {
    HttpResponse resp;
    resp.status = status;
    resp.status_text = status_text;
    resp.content_type = "application/json";
    resp.body = serialize_error_json(message);
    resp.retry_after_seconds = retry_after_seconds;
    resp.allow_methods = allow_methods;
    resp.cors_origin = cors_origin;
    resp.cors_credentials = cors_credentials;
    resp.expose_retry_after = (retry_after_seconds > 0 || status == 503 || status == 429);
    resp.is_auth_or_admin = is_auth_or_admin;
    return resp;
}

std::string origin_from_referer(const std::string& referer) {
    const auto sep = referer.find("://");
    if (sep == std::string::npos) return "";
    const auto slash = referer.find('/', sep + 3);
    const auto q = referer.find('?', sep + 3);
    const auto end = std::min(slash, q);
    return (end == std::string::npos) ? referer : referer.substr(0, end);
}

struct ParsedHttpInput {
    std::string method;
    std::string target;
    std::string version;
    std::string origin;
    std::string referer;
    std::string content_type;
    std::string csrf_token;
    std::string presented_token;
    bool used_cookie_auth = false;
    std::string body;
    bool has_content_length = false;
    std::size_t content_length = 0;
    bool bad_content_length = false;
    bool unsupported_transfer_encoding = false;
};

ParsedHttpInput parse_raw_http_input(const std::string& raw_request) {
    ParsedHttpInput out;
    std::size_t hdr_end = std::string::npos;
    std::size_t sep_len = 0;
    const auto crlf_sep = raw_request.find("\r\n\r\n");
    const auto lf_sep = raw_request.find("\n\n");
    if (crlf_sep != std::string::npos && (lf_sep == std::string::npos || crlf_sep < lf_sep)) {
        hdr_end = crlf_sep;
        sep_len = 4;
    } else if (lf_sep != std::string::npos) {
        hdr_end = lf_sep;
        sep_len = 2;
    }

    const std::string header_block = (hdr_end == std::string::npos)
        ? raw_request
        : raw_request.substr(0, hdr_end);
    if (hdr_end != std::string::npos) {
        out.body = raw_request.substr(hdr_end + sep_len);
    }

    std::istringstream stream(header_block);
    std::string req_line;
    if (std::getline(stream, req_line)) {
        if (!req_line.empty() && req_line.back() == '\r') req_line.pop_back();
        std::istringstream rl(req_line);
        std::string extra;
        if (!(rl >> out.method >> out.target >> out.version) || (rl >> extra)) {
            out.method.clear();
            out.target.clear();
            out.version.clear();
        }
    }

    std::string line;
    std::string bearer_token;
    std::string cookie_token;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) break;
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        const std::string name = lower(trim_copy_http(line.substr(0, colon)));
        const std::string val = trim_copy_http(line.substr(colon + 1));

        if (name == "origin") {
            out.origin = val;
        } else if (name == "referer") {
            out.referer = val;
        } else if (name == "x-csrf-token") {
            out.csrf_token = val;
        } else if (name == "content-type") {
            const auto semi = val.find(';');
            out.content_type = lower(trim_copy_http(semi == std::string::npos ? val : val.substr(0, semi)));
        } else if (name == "content-length") {
            std::size_t parsed = 0;
            bool ok = !val.empty();
            for (unsigned char c : val) {
                if (!std::isdigit(c)) {
                    ok = false;
                    break;
                }
            }
            if (ok) {
                try {
                    const unsigned long long v = std::stoull(val);
                    parsed = static_cast<std::size_t>(std::min<unsigned long long>(v, 1048576ULL));
                } catch (...) {
                    ok = false;
                }
            }
            if (!ok) {
                out.bad_content_length = true;
            } else if (out.has_content_length && out.content_length != parsed) {
                out.bad_content_length = true;
            } else {
                out.has_content_length = true;
                out.content_length = parsed;
            }
        } else if (name == "transfer-encoding") {
            if (lower(val) != "identity") {
                out.unsupported_transfer_encoding = true;
            }
        } else if (name == "authorization") {
            if (val.size() > 7 && lower(val.substr(0, 7)) == "bearer ") {
                bearer_token = trim_copy_http(val.substr(7));
            }
        } else if (name == "cookie") {
            std::size_t pos = 0;
            while (pos <= val.size()) {
                const auto semi = val.find(';', pos);
                const std::string pair = trim_copy_http(
                    semi == std::string::npos ? val.substr(pos) : val.substr(pos, semi - pos));
                const auto eq = pair.find('=');
                if (eq != std::string::npos) {
                    const std::string ck_name = trim_copy_http(pair.substr(0, eq));
                    const std::string ck_val = trim_copy_http(pair.substr(eq + 1));
                    if (ck_name == "logsearch_admin_session") {
                        cookie_token = ck_val;
                    }
                }
                if (semi == std::string::npos) break;
                pos = semi + 1;
            }
        }
    }

    if (!bearer_token.empty()) {
        out.presented_token = bearer_token;
        out.used_cookie_auth = false;
    } else if (!cookie_token.empty()) {
        out.presented_token = cookie_token;
        out.used_cookie_auth = true;
    }
    return out;
}

bool parse_json_string_token(const std::string& s, std::size_t& pos, std::string& out) {
    if (pos >= s.size() || s[pos] != '"') return false;
    ++pos;
    out.clear();
    while (pos < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[pos]);
        if (c == '"') {
            ++pos;
            return true;
        }
        if (c < 0x20) return false;
        if (c == '\\') {
            ++pos;
            if (pos >= s.size()) return false;
            const char esc = s[pos++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    if (pos + 4 > s.size()) return false;
                    unsigned int cp = 0;
                    for (int k = 0; k < 4; ++k) {
                        const int hv = hex_value(s[pos + k]);
                        if (hv < 0) return false;
                        cp = (cp << 4) | static_cast<unsigned int>(hv);
                    }
                    pos += 4;
                    if (cp == 0) return false; // Reject embedded NUL
                    if (cp <= 0x7F) {
                        out.push_back(static_cast<char>(cp));
                    } else if (cp <= 0x7FF) {
                        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                    } else {
                        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                    }
                    break;
                }
                default:
                    return false;
            }
        } else {
            out.push_back(static_cast<char>(c));
            ++pos;
        }
    }
    return false;
}

bool parse_json_flat_object(const std::string& body,
                            std::unordered_map<std::string, std::string>& out_strings,
                            std::unordered_map<std::string, std::int64_t>& out_ints,
                            std::string& error) {
    out_strings.clear();
    out_ints.clear();
    error.clear();

    auto skip_ws = [&](std::size_t& p) {
        while (p < body.size() &&
               (body[p] == ' ' || body[p] == '\t' || body[p] == '\r' || body[p] == '\n')) {
            ++p;
        }
    };

    std::size_t pos = 0;
    skip_ws(pos);
    if (pos >= body.size() || body[pos] != '{') {
        error = "request body must be a JSON object";
        return false;
    }
    ++pos;
    skip_ws(pos);
    if (pos < body.size() && body[pos] == '}') {
        ++pos;
        skip_ws(pos);
        if (pos != body.size()) {
            error = "unexpected trailing characters after JSON object";
            return false;
        }
        return true;
    }

    std::unordered_set<std::string> seen_keys;
    for (;;) {
        skip_ws(pos);
        std::string key;
        if (!parse_json_string_token(body, pos, key) || key.empty()) {
            error = "invalid JSON property key";
            return false;
        }
        if (!seen_keys.insert(key).second) {
            error = "duplicate JSON property: '" + key + "'";
            return false;
        }
        skip_ws(pos);
        if (pos >= body.size() || body[pos] != ':') {
            error = "expected ':' in JSON object";
            return false;
        }
        ++pos;
        skip_ws(pos);
        if (pos >= body.size()) {
            error = "unexpected end of JSON body";
            return false;
        }

        if (body[pos] == '"') {
            std::string val;
            if (!parse_json_string_token(body, pos, val)) {
                error = "invalid JSON string value for '" + key + "'";
                return false;
            }
            out_strings[key] = std::move(val);
        } else if (body[pos] == '-' || std::isdigit(static_cast<unsigned char>(body[pos]))) {
            const std::size_t num_start = pos;
            if (body[pos] == '-') ++pos;
            if (pos >= body.size() || !std::isdigit(static_cast<unsigned char>(body[pos]))) {
                error = "invalid JSON integer value for '" + key + "'";
                return false;
            }
            while (pos < body.size() && std::isdigit(static_cast<unsigned char>(body[pos]))) {
                ++pos;
            }
            if (pos < body.size() && (body[pos] == '.' || body[pos] == 'e' || body[pos] == 'E')) {
                error = "floating-point numbers are not supported for '" + key + "'";
                return false;
            }
            try {
                const std::string num_str = body.substr(num_start, pos - num_start);
                std::size_t idx = 0;
                long long v = std::stoll(num_str, &idx);
                if (idx != num_str.size()) {
                    error = "invalid JSON integer for '" + key + "'";
                    return false;
                }
                out_ints[key] = static_cast<std::int64_t>(v);
            } catch (...) {
                error = "integer out of range for '" + key + "'";
                return false;
            }
        } else {
            error = "unsupported JSON value type for '" + key + "'";
            return false;
        }

        skip_ws(pos);
        if (pos >= body.size()) {
            error = "unterminated JSON object";
            return false;
        }
        if (body[pos] == '}') {
            ++pos;
            break;
        }
        if (body[pos] != ',') {
            error = "expected ',' or '}' in JSON object";
            return false;
        }
        ++pos;
    }

    skip_ws(pos);
    if (pos != body.size()) {
        error = "unexpected trailing data after JSON object";
        return false;
    }
    return true;
}

std::string serialize_health_json(const HealthStatus& hs,
                                  bool ok,
                                  const std::string& admin_user = "",
                                  const std::string& backend_name = "postgresql") {
    std::ostringstream out;
    out << std::fixed << std::setprecision(3);
    out << "{"
        << "\"status\":\"" << (ok ? "ok" : "unavailable") << "\","
        << "\"engine\":\"E4\","
        << "\"backend\":\"" << json_escape(backend_name) << "\","
        << "\"e3_ready\":" << (ok ? "true" : "false") << ","
        << "\"db_connected\":" << (hs.db_connected ? "true" : "false") << ","
        << "\"index_populated\":" << (hs.index_populated ? "true" : "false") << ","
        << "\"check_ms\":" << finite_or_zero(hs.check_ms);
    if (!admin_user.empty()) {
        out << ",\"authenticated_user\":\"" << json_escape(admin_user) << "\"";
    }
    if (!hs.error.empty()) {
        out << ",\"error\":\"" << json_escape(hs.error) << "\"";
    }
    out << "}";
    return out.str();
}

std::string serialize_public_health_json(bool ok) {
    return ok
        ? "{\"status\":\"available\",\"search_ready\":true}"
        : "{\"status\":\"unavailable\",\"search_ready\":false}";
}

std::string serialize_sources_json(const std::vector<std::string>& sources) {
    std::ostringstream out;
    out << "{\"sources\":[";
    for (std::size_t i = 0; i < sources.size(); ++i) {
        if (i > 0) out << ',';
        out << '"' << json_escape(sources[i]) << '"';
    }
    out << "]}";
    return out.str();
}

std::string format_http_response(const HttpResponse& resp) {
    std::ostringstream out;
    out << "HTTP/1.1 " << resp.status << ' ' << resp.status_text << "\r\n";
    if (resp.cors_credentials && !resp.cors_origin.empty()) {
        out << "Access-Control-Allow-Origin: " << resp.cors_origin << "\r\n"
            << "Access-Control-Allow-Credentials: true\r\n"
            << "Vary: Origin\r\n";
    } else {
        out << "Access-Control-Allow-Origin: *\r\n";
    }
    if (resp.is_auth_or_admin) {
        out << "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
            << "Access-Control-Allow-Headers: Content-Type, Accept, Authorization, X-CSRF-Token\r\n";
    } else {
        out << "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
            << "Access-Control-Allow-Headers: Content-Type, Accept\r\n";
    }
    if (resp.expose_retry_after || resp.retry_after_seconds > 0 || resp.status == 503 || resp.status == 429) {
        out << "Access-Control-Expose-Headers: Retry-After\r\n";
    }
    out << "Access-Control-Max-Age: 86400\r\n"
        << "Cache-Control: no-store\r\n"
        << "Connection: close\r\n";
    if (resp.status == 405) {
        const std::string allow = resp.allow_methods.empty() ? "GET, OPTIONS" : resp.allow_methods;
        out << "Allow: " << allow << "\r\n";
    }
    if (resp.retry_after_seconds > 0) {
        out << "Retry-After: " << resp.retry_after_seconds << "\r\n";
    }
    if (!resp.set_cookie.empty()) {
        out << "Set-Cookie: " << resp.set_cookie << "\r\n";
    }
    if (resp.status == 204) {
        out << "\r\n";
        return out.str();
    }
    const std::string content_type = (resp.content_type == "application/json")
        ? "application/json; charset=utf-8"
        : resp.content_type;
    out << "Content-Type: " << content_type << "\r\n"
        << "Content-Length: " << resp.body.size() << "\r\n"
        << "\r\n"
        << resp.body;
    return out.str();
}

std::string serialize_public_search_json(const QueryResult& res) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(3);
    out << "{"
        << "\"query\":{"
        << "\"term\":\"" << json_escape(res.normalized_query.term) << "\","
        << "\"mode\":\"" << (res.normalized_query.mode == MatchMode::OR ? "or" : "and") << "\","
        << "\"severity\":\"" << json_escape(res.normalized_query.severity) << "\","
        << "\"source\":\"" << json_escape(res.normalized_query.source) << "\","
        << "\"component\":\"" << json_escape(res.normalized_query.component) << "\","
        << "\"from_ts\":" << res.normalized_query.from_ts << ","
        << "\"to_ts\":" << res.normalized_query.to_ts << ","
        << "\"limit\":" << res.normalized_query.limit << ","
        << "\"offset\":" << res.normalized_query.offset
        << "},"
        << "\"count\":" << res.records.size() << ","
        << "\"total_matches\":" << res.total_matches << ","
        << "\"latency_ms\":" << finite_or_zero(res.latency_ms) << ","
        << "\"results\":[";

    for (std::size_t i = 0; i < res.records.size(); ++i) {
        if (i > 0) out << ',';
        const auto& r = res.records[i];
        out << "{"
            << "\"record_id\":\"" << json_escape(r.record_id) << "\","
            << "\"timestamp\":" << r.timestamp << ","
            << "\"timestamp_is_complete\":" << (r.timestamp_is_complete ? "true" : "false") << ","
            << "\"severity\":\"" << json_escape(r.severity) << "\","
            << "\"source\":\"" << json_escape(redact_sensitive_text(r.source)) << "\","
            << "\"source_dataset\":\"" << json_escape(redact_sensitive_text(r.source_dataset)) << "\","
            << "\"component\":\"" << json_escape(redact_sensitive_text(r.component)) << "\","
            << "\"message\":\"" << json_escape(redact_sensitive_text(r.message)) << "\","
            << "\"event_id\":\"" << json_escape(r.event_id) << "\""
            << "}";
    }
    out << "]}";
    return out.str();
}

std::string serialize_search_json(const QueryResult& res) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(3);
    out << "{"
        << "\"query\":{"
        << "\"term\":\"" << json_escape(res.normalized_query.term) << "\","
        << "\"tokens\":[";
    for (std::size_t i = 0; i < res.tokens.size(); ++i) {
        if (i > 0) out << ',';
        out << '"' << json_escape(res.tokens[i]) << '"';
    }
    out << "],"
        << "\"mode\":\"" << (res.normalized_query.mode == MatchMode::OR ? "or" : "and") << "\","
        << "\"severity\":\"" << json_escape(res.normalized_query.severity) << "\","
        << "\"source\":\"" << json_escape(res.normalized_query.source) << "\","
        << "\"component\":\"" << json_escape(res.normalized_query.component) << "\","
        << "\"from_ts\":" << res.normalized_query.from_ts << ","
        << "\"to_ts\":" << res.normalized_query.to_ts << ","
        << "\"limit\":" << res.normalized_query.limit << ","
        << "\"offset\":" << res.normalized_query.offset
        << "},"
        << "\"count\":" << res.records.size() << ","
        << "\"total_matches\":" << res.total_matches << ","
        << "\"candidate_count\":" << res.candidate_count << ","
        << "\"latency_ms\":" << finite_or_zero(res.latency_ms) << ","
        << "\"connect_ms\":" << finite_or_zero(res.connect_ms) << ","
        << "\"candidate_ms\":" << finite_or_zero(res.candidate_ms) << ","
        << "\"fetch_ms\":" << finite_or_zero(res.fetch_ms) << ","
        << "\"results\":[";

    for (std::size_t i = 0; i < res.records.size(); ++i) {
        if (i > 0) out << ',';
        const auto& r = res.records[i];
        out << "{"
            << "\"id\":" << r.id << ","
            << "\"record_id\":\"" << json_escape(r.record_id) << "\","
            << "\"timestamp\":" << r.timestamp << ","
            << "\"timestamp_is_complete\":" << (r.timestamp_is_complete ? "true" : "false") << ","
            << "\"severity\":\"" << json_escape(r.severity) << "\","
            << "\"severity_raw\":\"" << json_escape(r.severity_raw) << "\","
            << "\"source\":\"" << json_escape(r.source) << "\","
            << "\"source_dataset\":\"" << json_escape(r.source_dataset) << "\","
            << "\"component\":\"" << json_escape(r.component) << "\","
            << "\"message\":\"" << json_escape(r.message) << "\","
            << "\"event_id\":\"" << json_escape(r.event_id) << "\","
            << "\"event_template\":\"" << json_escape(r.event_template) << "\""
            << "}";
    }
    out << "]}";
    return out.str();
}

#ifdef _WIN32
using NativeSocket = SOCKET;
constexpr NativeSocket kInvalidNativeSocket = INVALID_SOCKET;
void close_native_socket(std::intptr_t s) {
    if (s != static_cast<std::intptr_t>(INVALID_SOCKET)) {
        closesocket(static_cast<SOCKET>(s));
    }
}
std::string last_socket_error_string() {
    return "WSA error " + std::to_string(WSAGetLastError());
}
#else
using NativeSocket = int;
constexpr NativeSocket kInvalidNativeSocket = -1;
void close_native_socket(std::intptr_t s) {
    if (s >= 0) ::close(static_cast<int>(s));
}
std::string last_socket_error_string() {
    return std::strerror(errno);
}
#endif

int sanitize_io_timeout_ms(int io_timeout_ms) {
    if (io_timeout_ms <= 0) return 5000;
    return std::min(io_timeout_ms, 300000);
}

void apply_socket_timeouts(NativeSocket sock, int timeout_ms) {
#ifdef _WIN32
    DWORD tv_ms = static_cast<DWORD>(timeout_ms);
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv_ms), sizeof(tv_ms));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&tv_ms), sizeof(tv_ms));
#else
    timeval tv{};
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = static_cast<suseconds_t>((timeout_ms % 1000) * 1000);
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#ifdef SO_NOSIGPIPE
    int no_sigpipe = 1;
    setsockopt(sock, SOL_SOCKET, SO_NOSIGPIPE, &no_sigpipe, sizeof(no_sigpipe));
#endif
#endif
}

enum class AcceptErrorKind {
    Fatal,
    ResourceExhausted,
    Transient
};

AcceptErrorKind classify_accept_error() {
#ifdef _WIN32
    const int err = WSAGetLastError();
    if (err == WSAENOTSOCK || err == WSAEINVAL || err == WSANOTINITIALISED || err == WSAEFAULT) {
        return AcceptErrorKind::Fatal;
    }
    if (err == WSAEMFILE || err == WSAENOBUFS) {
        return AcceptErrorKind::ResourceExhausted;
    }
    if (err == WSAEINTR || err == WSAECONNRESET || err == WSAEWOULDBLOCK) {
        return AcceptErrorKind::Transient;
    }
    return AcceptErrorKind::ResourceExhausted;
#else
    const int err = errno;
    if (err == EBADF || err == EINVAL || err == ENOTSOCK || err == EOPNOTSUPP) {
        return AcceptErrorKind::Fatal;
    }
    if (err == EMFILE || err == ENFILE || err == ENOBUFS || err == ENOMEM) {
        return AcceptErrorKind::ResourceExhausted;
    }
    if (err == EINTR || err == ECONNABORTED
#ifdef EPROTO
        || err == EPROTO
#endif
#ifdef EAGAIN
        || err == EAGAIN
#endif
#if defined(EWOULDBLOCK) && (!defined(EAGAIN) || EWOULDBLOCK != EAGAIN)
        || err == EWOULDBLOCK
#endif
    ) {
        return AcceptErrorKind::Transient;
    }
    return AcceptErrorKind::ResourceExhausted;
#endif
}

void send_all_and_close(std::intptr_t raw_sock, const std::string& wire) {
    NativeSocket sock = static_cast<NativeSocket>(raw_sock);
    std::size_t sent = 0;
    while (sent < wire.size()) {
        const std::size_t remaining = wire.size() - sent;
#ifdef _WIN32
        const int chunk = static_cast<int>(std::min<std::size_t>(remaining, 65536));
        int n = ::send(sock, wire.data() + sent, chunk, 0);
        if (n <= 0) break;
#else
#ifdef MSG_NOSIGNAL
        const int send_flags = MSG_NOSIGNAL;
#else
        const int send_flags = 0;
#endif
        ssize_t n = ::send(sock, wire.data() + sent, remaining, send_flags);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
#endif
        sent += static_cast<std::size_t>(n);
    }

    // Half-close write side and briefly drain unread request bytes / client FIN
    // so Windows does not emit TCP RST when unread bytes remain in recv buffer.
#ifdef _WIN32
    ::shutdown(sock, SD_SEND);
#else
    ::shutdown(sock, SHUT_WR);
#endif
    const auto drain_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(25);
    std::size_t drained = 0;
    constexpr std::size_t kMaxDrainBytes = 32768;
    char drain_buf[1024];
    while (drained < kMaxDrainBytes) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= drain_deadline) break;
        const auto rem_us = std::chrono::duration_cast<std::chrono::microseconds>(drain_deadline - now).count();
        const long poll_us = static_cast<long>(std::min<long long>(rem_us, 5000));

        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(sock, &rfds);
        timeval tv{};
        tv.tv_sec = 0;
        tv.tv_usec = poll_us;
#ifdef _WIN32
        const int ready = ::select(0, &rfds, nullptr, nullptr, &tv);
        if (ready < 0) break;
        if (ready == 0) {
            if (drained == 0) continue;
            break;
        }
        const int r = ::recv(sock, drain_buf, sizeof(drain_buf), 0);
        if (r <= 0) break;
#else
        const int ready = ::select(sock + 1, &rfds, nullptr, nullptr, &tv);
        if (ready < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (ready == 0) {
            if (drained == 0) continue;
            break;
        }
        const ssize_t r = ::recv(sock, drain_buf, sizeof(drain_buf), 0);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
#endif
        drained += static_cast<std::size_t>(r);
    }

    close_native_socket(raw_sock);
}

} // namespace

std::string json_escape(const std::string& s) {
    std::ostringstream o;
    for (unsigned char c : s) {
        switch (c) {
            case '"':  o << "\\\""; break;
            case '\\': o << "\\\\"; break;
            case '\b': o << "\\b"; break;
            case '\f': o << "\\f"; break;
            case '\n': o << "\\n"; break;
            case '\r': o << "\\r"; break;
            case '\t': o << "\\t"; break;
            default:
                if (c < 0x20) {
                    o << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                      << static_cast<unsigned int>(c) << std::dec;
                } else {
                    o << static_cast<char>(c);
                }
                break;
        }
    }
    return o.str();
}

bool url_decode(const std::string& in, std::string& out) {
    out.clear();
    out.reserve(in.size());
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '+') {
            out.push_back(' ');
        } else if (in[i] == '%') {
            if (i + 2 >= in.size()) return false;
            const int hi = hex_value(in[i + 1]);
            const int lo = hex_value(in[i + 2]);
            if (hi < 0 || lo < 0) return false;
            const char decoded_ch = static_cast<char>((hi << 4) | lo);
            if (decoded_ch == '\0') return false;
            out.push_back(decoded_ch);
            i += 2;
        } else {
            out.push_back(in[i]);
        }
    }
    return true;
}

namespace {

bool parse_search_query_params(const std::string& query_str,
                               bool is_admin,
                               Query& out_q,
                               std::string& out_error) {
    out_q = Query{};
    out_error.clear();
    bool has_explicit_limit = false;

    if (!query_str.empty()) {
        std::unordered_set<std::string> seen_params;
        std::size_t pos = 0;
        while (pos <= query_str.size()) {
            const auto amp = query_str.find('&', pos);
            const std::string part = (amp == std::string::npos)
                ? query_str.substr(pos)
                : query_str.substr(pos, amp - pos);
            if (!part.empty()) {
                const auto eq = part.find('=');
                const std::string raw_k = (eq == std::string::npos) ? part : part.substr(0, eq);
                const std::string raw_v = (eq == std::string::npos) ? std::string() : part.substr(eq + 1);

                std::string k, v;
                if (!url_decode(raw_k, k) || !url_decode(raw_v, v)) {
                    out_error = "invalid percent-encoding in query parameter";
                    return false;
                }
                if (k.empty()) {
                    out_error = "empty query parameter name";
                    return false;
                }
                if (!seen_params.insert(k).second) {
                    out_error = "duplicate query parameter: '" + k + "'";
                    return false;
                }

                if (k == "q") {
                    out_q.term = v;
                } else if (k == "severity") {
                    out_q.severity = v;
                } else if (k == "source") {
                    out_q.source = v;
                } else if (k == "component") {
                    out_q.component = v;
                } else if (k == "mode") {
                    const std::string m = lower(v);
                    if (m.empty() || m == "and") out_q.mode = MatchMode::AND;
                    else if (m == "or") out_q.mode = MatchMode::OR;
                    else {
                        out_error = "invalid mode; expected 'and' or 'or'";
                        return false;
                    }
                } else if (k == "from") {
                    if (!v.empty() && !parse_int64_strict(v, out_q.from_ts)) {
                        out_error = "invalid 'from' timestamp";
                        return false;
                    }
                } else if (k == "to") {
                    if (!v.empty() && !parse_int64_strict(v, out_q.to_ts)) {
                        out_error = "invalid 'to' timestamp";
                        return false;
                    }
                } else if (k == "limit") {
                    if (!v.empty()) {
                        if (!parse_int64_strict(v, out_q.limit)) {
                            out_error = "invalid 'limit' parameter";
                            return false;
                        }
                        has_explicit_limit = true;
                    }
                } else if (k == "offset") {
                    if (!v.empty() && !parse_int64_strict(v, out_q.offset)) {
                        out_error = "invalid 'offset' parameter";
                        return false;
                    }
                } else {
                    out_error = "unknown query parameter: '" + k + "'";
                    return false;
                }
            }
            if (amp == std::string::npos) break;
            pos = amp + 1;
        }
    }

    if (!is_admin) {
        if (out_q.term.size() > 512) {
            out_error = "query term exceeds maximum length of 512 bytes";
            return false;
        }
        if (!has_explicit_limit) {
            out_q.limit = 20;
        } else if (out_q.limit < 1 || out_q.limit > 100) {
            out_error = "limit must be between 1 and 100 for public search";
            return false;
        }
        if (out_q.offset > 1000000) {
            out_error = "offset exceeds maximum allowed bound";
            return false;
        }
    } else {
        if (out_q.limit > 1000) {
            out_error = "limit must not exceed 1000 for administrator search";
            return false;
        }
    }
    return true;
}

bool is_query_validation_error_msg(const std::string& error) {
    return error.rfind("invalid timestamp range", 0) == 0 ||
           error.rfind("invalid pagination", 0) == 0 ||
           error.rfind("invalid severity filter", 0) == 0 ||
           error.rfind("invalid source filter", 0) == 0 ||
           error.rfind("conflicting ", 0) == 0;
}

std::string build_session_cookie(const std::string& token, int max_age_seconds, bool secure_cookie) {
    std::ostringstream ck;
    ck << "logsearch_admin_session=" << token
       << "; HttpOnly; Path=/; SameSite=Lax; Max-Age=" << max_age_seconds;
    if (secure_cookie) {
        ck << "; Secure";
    }
    return ck.str();
}

std::string serialize_admin_engine_status_json(const HealthStatus& hs,
                                               bool e3_ok,
                                               const std::string& data_dir,
                                               const IndexCheckpoint& cp,
                                               bool log_exists,
                                               bool index_exists) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(3);
    out << "{"
        << "\"e3\":{"
        << "\"e3_ready\":" << (e3_ok ? "true" : "false") << ","
        << "\"db_connected\":" << (hs.db_connected ? "true" : "false") << ","
        << "\"index_populated\":" << (hs.index_populated ? "true" : "false") << ","
        << "\"check_ms\":" << finite_or_zero(hs.check_ms) << ","
        << "\"error\":\"" << json_escape(hs.error) << "\""
        << "},"
        << "\"local_pipeline\":{"
        << "\"data_dir\":\"" << json_escape(data_dir) << "\","
        << "\"log_exists\":" << (log_exists ? "true" : "false") << ","
        << "\"index_exists\":" << (index_exists ? "true" : "false") << ","
        << "\"checkpoint_valid\":" << (cp.valid ? "true" : "false") << ","
        << "\"log_offset\":" << cp.log_offset << ","
        << "\"indexed_records\":" << cp.indexed_records << ","
        << "\"last_record_id\":" << cp.last_record_id << ","
        << "\"index_size\":" << cp.index_size << ","
        << "\"index_checksum\":" << cp.index_checksum << ","
        << "\"log_fingerprint\":" << cp.log_fingerprint
        << "},"
        << "\"capabilities\":{"
        << "\"e1_produce_local_tsv\":true,"
        << "\"e2_index_local_tsv\":true,"
        << "\"e5_recover_local_tsv\":true,"
        << "\"e3_postgres_search\":true,"
        << "\"http_postgres_ingestion\":false,"
        << "\"worker_pool_live_pause_resume\":false,"
        << "\"persistent_audit_log\":false"
        << "}"
        << "}";
    return out.str();
}

std::string peer_ip_from_socket(NativeSocket sock) {
    sockaddr_in peer{};
#ifdef _WIN32
    int len = sizeof(peer);
#else
    socklen_t len = sizeof(peer);
#endif
    if (::getpeername(sock, reinterpret_cast<sockaddr*>(&peer), &len) == 0 &&
        peer.sin_family == AF_INET) {
        char buf[INET_ADDRSTRLEN]{};
        if (::inet_ntop(AF_INET, &peer.sin_addr, buf, sizeof(buf)) != nullptr) {
            return std::string(buf);
        }
    }
    return "127.0.0.1";
}

} // namespace

HttpResponse handle_http_request(const std::string& raw_request,
                                 PgConnectionPool* pool,
                                 SecurityManager* security,
                                 const std::string& client_ip) {
    SecurityManager& sec = security ? *security : default_security_manager();
    const ParsedHttpInput req = parse_raw_http_input(raw_request);

    if (req.method.empty() || req.target.empty() || req.version.empty()) {
        return make_json_error(400, "Bad Request", "malformed HTTP request line");
    }

    if (!is_valid_http_version_syntax(req.version)) {
        return make_json_error(400, "Bad Request", "malformed HTTP version");
    }

    if (req.version != "HTTP/1.1" && req.version != "HTTP/1.0") {
        return make_json_error(505, "HTTP Version Not Supported",
                               "HTTP version not supported; use HTTP/1.0 or HTTP/1.1");
    }

    if (req.bad_content_length) {
        return make_json_error(400, "Bad Request", "invalid Content-Length header");
    }
    if (req.unsupported_transfer_encoding) {
        return make_json_error(501, "Not Implemented", "Transfer-Encoding is not supported");
    }
    if (req.has_content_length && req.content_length > 16384) {
        return make_json_error(413, "Payload Too Large", "request body exceeds maximum allowed size");
    }
    if (req.has_content_length && req.body.size() < req.content_length) {
        return make_json_error(400, "Bad Request", "incomplete HTTP request body");
    }
    const std::string exact_body = req.has_content_length
        ? req.body.substr(0, req.content_length)
        : req.body;

    auto is_auth_or_admin_path = [](const std::string& p) -> bool {
        return p.rfind("/api/auth/", 0) == 0 ||
               p.rfind("/api/admin/", 0) == 0 ||
               p == "/health" ||
               p == "/sources";
    };

    const bool origin_trusted = !req.origin.empty() && sec.is_trusted_origin(req.origin);

    if (req.method == "OPTIONS") {
        if (req.target != "*" && !is_valid_origin_target(req.target)) {
            return make_json_error(400, "Bad Request",
                                   "invalid request target; expected origin-form path starting with '/'");
        }
        const auto qpos_opt = req.target.find('?');
        const std::string opt_path = (qpos_opt == std::string::npos)
            ? req.target
            : req.target.substr(0, qpos_opt);
        const bool auth_admin = is_auth_or_admin_path(opt_path);
        HttpResponse preflight;
        preflight.status = 204;
        preflight.status_text = "No Content";
        preflight.content_type = "";
        preflight.is_auth_or_admin = auth_admin;
        if (auth_admin && origin_trusted) {
            preflight.cors_origin = req.origin;
            preflight.cors_credentials = true;
        }
        return preflight;
    }

    if (!is_valid_origin_target(req.target)) {
        return make_json_error(400, "Bad Request",
                               "invalid request target; expected origin-form path starting with '/' without fragments");
    }

    const auto qpos = req.target.find('?');
    const std::string path = (qpos == std::string::npos) ? req.target : req.target.substr(0, qpos);
    const std::string query_str = (qpos == std::string::npos) ? std::string() : req.target.substr(qpos + 1);
    const bool auth_admin_route = is_auth_or_admin_path(path);
    const std::string cors_origin = (auth_admin_route && origin_trusted) ? req.origin : std::string();
    const bool cors_creds = (auth_admin_route && origin_trusted);

    auto validate_post_origin_and_csrf = [&](const SessionInfo* cookie_sess, HttpResponse& out_err) -> bool {
        if (!req.origin.empty() && !origin_trusted) {
            out_err = make_json_error(403, "Forbidden", "untrusted request origin",
                                      true, cors_origin, cors_creds);
            return false;
        }
        if (req.used_cookie_auth && req.origin.empty() && !req.referer.empty()) {
            const std::string ref_origin = origin_from_referer(req.referer);
            if (!sec.is_trusted_origin(ref_origin)) {
                out_err = make_json_error(403, "Forbidden", "untrusted request referer",
                                          true, cors_origin, cors_creds);
                return false;
            }
        }
        if (cookie_sess && cookie_sess->valid && req.used_cookie_auth) {
            if (req.csrf_token.empty() || !constant_time_equals(req.csrf_token, cookie_sess->csrf_token)) {
                out_err = make_json_error(403, "Forbidden", "missing or invalid CSRF token",
                                          true, cors_origin, cors_creds);
                return false;
            }
        }
        return true;
    };

    auto make_route_resp = [&](int status, const char* status_text, const std::string& body) {
        HttpResponse r;
        r.status = status;
        r.status_text = status_text;
        r.content_type = "application/json";
        r.body = body;
        r.is_auth_or_admin = auth_admin_route;
        r.cors_origin = cors_origin;
        r.cors_credentials = cors_creds;
        r.expose_retry_after = (status == 503 || status == 429);
        return r;
    };

    const bool use_tsv_mode = (pool == nullptr && sec.producer_tsv_mode());
    const std::string tsv_log_path = sec.local_log_path();
    const std::string tsv_idx_path = sec.local_index_path();

    auto fetch_tsv_page = [&](const Query& fq, QueryResult& fres, std::string& ferr) -> bool {
        std::lock_guard<std::mutex> engine_lock(sec.local_engine_mutex());
        if (search_logs_tsv(tsv_log_path, tsv_idx_path, fq, fres, ferr)) {
            return true;
        }
        std::error_code ec;
        const bool has_idx = std::filesystem::exists(tsv_idx_path, ec);
        const bool has_cp = std::filesystem::exists(get_checkpoint_path(tsv_idx_path), ec);
        if (!is_query_validation_error_msg(ferr) && !has_idx && !has_cp) {
            fres.total_matches = 0;
            fres.candidate_count = 0;
            fres.records.clear();
            ferr.clear();
            return true;
        }
        return false;
    };

    // -------------------------------------------------------------------------
    // Authentication Endpoints (Single Admin Provisioned via Environment)
    // -------------------------------------------------------------------------
    if (path == "/api/auth/login") {
        if (req.method != "POST") {
            return make_json_error(405, "Method Not Allowed", "method not allowed; use POST",
                                   true, cors_origin, cors_creds, 0, "POST, OPTIONS");
        }
        HttpResponse post_err;
        if (!validate_post_origin_and_csrf(nullptr, post_err)) return post_err;
        int retry_after = 0;
        if (!sec.check_login_rate_limit(client_ip, retry_after)) {
            return make_json_error(429, "Too Many Requests",
                                   "too many login attempts; try again later",
                                   true, cors_origin, cors_creds, retry_after);
        }
        if (req.content_type != "application/json") {
            return make_json_error(400, "Bad Request", "Content-Type must be application/json",
                                   true, cors_origin, cors_creds);
        }
        std::unordered_map<std::string, std::string> json_str;
        std::unordered_map<std::string, std::int64_t> json_int;
        std::string parse_err;
        if (!parse_json_flat_object(exact_body, json_str, json_int, parse_err)) {
            return make_json_error(400, "Bad Request", parse_err, true, cors_origin, cors_creds);
        }
        if (!json_int.empty() || json_str.size() != 2 ||
            json_str.find("username") == json_str.end() ||
            json_str.find("password") == json_str.end()) {
            return make_json_error(400, "Bad Request",
                                   "expected JSON body with 'username' and 'password'",
                                   true, cors_origin, cors_creds);
        }

        const std::string& username = json_str["username"];
        const std::string& password = json_str["password"];
        if (username.empty() || password.empty()) {
            return make_json_error(400, "Bad Request", "username and password must not be empty",
                                   true, cors_origin, cors_creds);
        }

        std::string token;
        std::string csrf_token;
        int ttl_sec = 0;
        std::string login_err;
        const LoginResult lr = sec.login(username, password, token, csrf_token, ttl_sec, login_err);
        if (lr == LoginResult::NotConfigured) {
            return make_json_error(503, "Service Unavailable", login_err,
                                   true, cors_origin, cors_creds);
        }
        if (lr == LoginResult::InvalidCredentials) {
            return make_json_error(401, "Unauthorized", login_err,
                                   true, cors_origin, cors_creds);
        }

        const AdminAuthConfig active_cfg = sec.current_admin_config();
        std::ostringstream out;
        out << "{\"authenticated\":true,\"username\":\"" << json_escape(username)
            << "\",\"csrf_token\":\"" << json_escape(csrf_token)
            << "\",\"expires_in\":" << ttl_sec;
        if (active_cfg.allow_json_token) {
            out << ",\"token\":\"" << json_escape(token) << "\"";
        }
        out << "}";
        HttpResponse ok = make_route_resp(200, "OK", out.str());
        ok.set_cookie = build_session_cookie(token, ttl_sec, active_cfg.secure_cookies);
        return ok;
    }

    if (path == "/api/auth/logout") {
        if (req.method != "POST") {
            return make_json_error(405, "Method Not Allowed", "method not allowed; use POST",
                                   true, cors_origin, cors_creds, 0, "POST, OPTIONS");
        }
        if (req.content_type != "application/json") {
            return make_json_error(400, "Bad Request", "Content-Type must be application/json",
                                   true, cors_origin, cors_creds);
        }
        const SessionInfo sess = sec.validate_session(req.presented_token);
        HttpResponse post_err;
        if (!validate_post_origin_and_csrf(&sess, post_err)) return post_err;
        sec.logout(req.presented_token);
        HttpResponse ok = make_route_resp(200, "OK", "{\"authenticated\":false,\"logged_out\":true}");
        ok.set_cookie = build_session_cookie("", 0, sec.secure_cookies_enabled());
        return ok;
    }

    if (path == "/api/auth/session") {
        if (req.method != "GET") {
            return make_json_error(405, "Method Not Allowed", "method not allowed; use GET",
                                   true, cors_origin, cors_creds, 0, "GET, OPTIONS");
        }
        const AdminAuthConfig cfg = sec.current_admin_config();
        const SessionInfo sess = sec.validate_session(req.presented_token);
        std::ostringstream out;
        if (sess.valid) {
            out << "{\"authenticated\":true,\"configured\":true,\"username\":\""
                << json_escape(sess.username)
                << "\",\"csrf_token\":\"" << json_escape(sess.csrf_token)
                << "\",\"expires_in\":" << sess.expires_in_seconds << "}";
        } else {
            out << "{\"authenticated\":false,\"configured\":" << (cfg.configured ? "true" : "false") << "}";
        }
        return make_route_resp(200, "OK", out.str());
    }

    // -------------------------------------------------------------------------
    // Public Read-Only API (No Login Required; Redacted, Bounded, Rate-Limited)
    // -------------------------------------------------------------------------
    if (path == "/api/public/health") {
        if (req.method != "GET") {
            return make_json_error(405, "Method Not Allowed", "method not allowed; use GET",
                                   false, "", false, 0, "GET, OPTIONS");
        }
        int retry_after = 0;
        if (!sec.check_public_rate_limit(client_ip, retry_after)) {
            return make_json_error(429, "Too Many Requests",
                                   "rate limit exceeded; try again later",
                                   false, "", false, retry_after);
        }
        HealthStatus hs;
        bool ok = false;
        if (use_tsv_mode) {
            std::lock_guard<std::mutex> engine_lock(sec.local_engine_mutex());
            ok = check_health_tsv(tsv_log_path, tsv_idx_path, hs);
        } else {
            ok = check_health(hs, pool);
        }
        return make_route_resp(ok ? 200 : 503,
                               ok ? "OK" : "Service Unavailable",
                               serialize_public_health_json(ok));
    }

    if (path == "/api/public/sources") {
        if (req.method != "GET") {
            return make_json_error(405, "Method Not Allowed", "method not allowed; use GET",
                                   false, "", false, 0, "GET, OPTIONS");
        }
        int retry_after = 0;
        if (!sec.check_public_rate_limit(client_ip, retry_after)) {
            return make_json_error(429, "Too Many Requests",
                                   "rate limit exceeded; try again later",
                                   false, "", false, retry_after);
        }
        std::vector<std::string> sources;
        std::string error;
        bool ok = false;
        if (use_tsv_mode) {
            std::lock_guard<std::mutex> engine_lock(sec.local_engine_mutex());
            ok = list_sources_tsv(tsv_log_path, tsv_idx_path, sources, error);
        } else {
            ok = list_sources(sources, error, pool);
        }
        if (!ok) {
            return make_json_error(503, "Service Unavailable",
                                   "search service is temporarily unavailable");
        }
        return make_route_resp(200, "OK", serialize_sources_json(sources));
    }

    if (path == "/api/public/search" || path == "/search") {
        if (req.method != "GET") {
            return make_json_error(405, "Method Not Allowed", "method not allowed; use GET",
                                   false, "", false, 0, "GET, OPTIONS");
        }
        int retry_after = 0;
        if (!sec.check_public_rate_limit(client_ip, retry_after)) {
            return make_json_error(429, "Too Many Requests",
                                   "rate limit exceeded; try again later",
                                   false, "", false, retry_after);
        }

        Query q;
        std::string parse_err;
        if (!parse_search_query_params(query_str, false, q, parse_err)) {
            return make_json_error(400, "Bad Request", parse_err);
        }

        QueryResult res;
        std::string error;
        const auto e3_fetch = [&](const Query& fq, QueryResult& fres, std::string& ferr) {
            return use_tsv_mode
                ? fetch_tsv_page(fq, fres, ferr)
                : search_logs(fq, fres, ferr, pool);
        };
        if (!execute_public_search(q, e3_fetch, res, error)) {
            if (is_query_validation_error_msg(error)) {
                return make_json_error(400, "Bad Request", error);
            }
            return make_json_error(500, "Internal Server Error",
                                   "search service is temporarily unavailable");
        }
        return make_route_resp(200, "OK", serialize_public_search_json(res));
    }

    // -------------------------------------------------------------------------
    // Administrator-Only API (Server-Side Session Protection Required)
    // -------------------------------------------------------------------------
    auto require_admin = [&](const char* expected_method,
                             const char* allow_hdr,
                             SessionInfo& out_session,
                             HttpResponse& out_err) -> bool {
        if (req.method != expected_method) {
            out_err = make_json_error(405, "Method Not Allowed",
                                      std::string("method not allowed; use ") + expected_method,
                                      true, cors_origin, cors_creds, 0, allow_hdr);
            return false;
        }
        out_session = sec.validate_session(req.presented_token);
        if (!out_session.valid) {
            out_err = make_json_error(401, "Unauthorized", "administrator authentication required",
                                      true, cors_origin, cors_creds);
            return false;
        }
        int retry_after = 0;
        if (!sec.check_admin_rate_limit(client_ip, retry_after)) {
            out_err = make_json_error(429, "Too Many Requests", "administrator rate limit exceeded",
                                      true, cors_origin, cors_creds, retry_after);
            return false;
        }
        if (std::string(expected_method) == "POST") {
            if (!validate_post_origin_and_csrf(&out_session, out_err)) {
                return false;
            }
        }
        return true;
    };

    if (path == "/api/admin/health" || path == "/health") {
        SessionInfo sess;
        HttpResponse err_resp;
        if (!require_admin("GET", "GET, OPTIONS", sess, err_resp)) return err_resp;

        HealthStatus hs;
        bool ok = false;
        if (use_tsv_mode) {
            std::lock_guard<std::mutex> engine_lock(sec.local_engine_mutex());
            ok = check_health_tsv(tsv_log_path, tsv_idx_path, hs);
        } else {
            ok = check_health(hs, pool);
        }
        const std::string body = serialize_health_json(
            hs, ok, sess.username, use_tsv_mode ? "local_tsv" : "postgresql");
        return make_route_resp(ok ? 200 : 503, ok ? "OK" : "Service Unavailable", body);
    }

    if (path == "/api/admin/sources" || path == "/sources") {
        SessionInfo sess;
        HttpResponse err_resp;
        if (!require_admin("GET", "GET, OPTIONS", sess, err_resp)) return err_resp;

        std::vector<std::string> sources;
        std::string error;
        bool ok = false;
        if (use_tsv_mode) {
            std::lock_guard<std::mutex> engine_lock(sec.local_engine_mutex());
            ok = list_sources_tsv(tsv_log_path, tsv_idx_path, sources, error);
        } else {
            ok = list_sources(sources, error, pool);
        }
        if (!ok) {
            return make_json_error(503, "Service Unavailable", error, true, cors_origin, cors_creds);
        }
        return make_route_resp(200, "OK", serialize_sources_json(sources));
    }

    if (path == "/api/admin/search") {
        SessionInfo sess;
        HttpResponse err_resp;
        if (!require_admin("GET", "GET, OPTIONS", sess, err_resp)) return err_resp;

        Query q;
        std::string parse_err;
        if (!parse_search_query_params(query_str, true, q, parse_err)) {
            return make_json_error(400, "Bad Request", parse_err, true, cors_origin, cors_creds);
        }

        QueryResult res;
        std::string error;
        const bool ok = use_tsv_mode
            ? fetch_tsv_page(q, res, error)
            : search_logs(q, res, error, pool);
        if (!ok) {
            if (is_query_validation_error_msg(error)) {
                return make_json_error(400, "Bad Request", error, true, cors_origin, cors_creds);
            }
            return make_json_error(500, "Internal Server Error", error, true, cors_origin, cors_creds);
        }
        return make_route_resp(200, "OK", serialize_search_json(res));
    }

    if (path == "/api/admin/engine/status") {
        SessionInfo sess;
        HttpResponse err_resp;
        if (!require_admin("GET", "GET, OPTIONS", sess, err_resp)) return err_resp;

        HealthStatus hs;
        bool e3_ok = false;
        if (!use_tsv_mode) {
            e3_ok = check_health(hs, pool);
        }

        std::string data_dir;
        bool log_exists = false;
        bool index_exists = false;
        IndexCheckpoint cp;
        {
            std::lock_guard<std::mutex> engine_lock(sec.local_engine_mutex());
            data_dir = sec.local_data_dir();
            const std::filesystem::path log_p(sec.local_log_path());
            const std::filesystem::path idx_p(sec.local_index_path());
            if (use_tsv_mode) {
                e3_ok = check_health_tsv(log_p.string(), idx_p.string(), hs);
            }
            std::error_code ec;
            log_exists = std::filesystem::exists(log_p, ec);
            index_exists = std::filesystem::exists(idx_p, ec);

            std::string cp_err;
            load_checkpoint(get_checkpoint_path(idx_p.string()), cp, cp_err);
        }

        return make_route_resp(
            200,
            "OK",
            serialize_admin_engine_status_json(hs, e3_ok, data_dir, cp, log_exists, index_exists));
    }

    if (path == "/api/admin/e1/produce") {
        SessionInfo sess;
        HttpResponse err_resp;
        if (!require_admin("POST", "POST, OPTIONS", sess, err_resp)) return err_resp;

        if (req.content_type != "application/json") {
            return make_json_error(400, "Bad Request", "Content-Type must be application/json",
                                   true, cors_origin, cors_creds);
        }
        std::unordered_map<std::string, std::string> json_str;
        std::unordered_map<std::string, std::int64_t> json_int;
        std::string parse_err;
        if (!parse_json_flat_object(exact_body, json_str, json_int, parse_err)) {
            return make_json_error(400, "Bad Request", parse_err, true, cors_origin, cors_creds);
        }

        ProducerBatchConfig cfg;
        bool has_records_per_producer = false;
        bool has_legacy_count = false;
        bool has_start_producer_id = false;
        bool has_legacy_producer_id = false;
        std::int64_t producer_count = 1;
        std::int64_t records_per_producer = 100;
        std::int64_t start_producer_id = 1;

        for (const auto& kv : json_int) {
            if (kv.first == "producer_count") {
                producer_count = kv.second;
            } else if (kv.first == "records_per_producer") {
                has_records_per_producer = true;
                records_per_producer = kv.second;
            } else if (kv.first == "count") {
                has_legacy_count = true;
                records_per_producer = kv.second;
            } else if (kv.first == "start_producer_id") {
                has_start_producer_id = true;
                start_producer_id = kv.second;
            } else if (kv.first == "producer_id") {
                has_legacy_producer_id = true;
                start_producer_id = kv.second;
            } else {
                return make_json_error(400, "Bad Request",
                                       "unknown parameter '" + kv.first + "' for E1 produce",
                                       true, cors_origin, cors_creds);
            }
        }
        if (has_records_per_producer && has_legacy_count) {
            return make_json_error(400, "Bad Request",
                                   "conflicting records_per_producer and count parameters",
                                   true, cors_origin, cors_creds);
        }
        if (has_start_producer_id && has_legacy_producer_id) {
            return make_json_error(400, "Bad Request",
                                   "conflicting start_producer_id and producer_id parameters",
                                   true, cors_origin, cors_creds);
        }

        for (const auto& kv : json_str) {
            if (kv.first == "severity") cfg.severity = kv.second;
            else if (kv.first == "source") cfg.source = kv.second;
            else if (kv.first == "message") cfg.message = kv.second;
            else {
                return make_json_error(400, "Bad Request",
                                       "unknown string parameter '" + kv.first + "' for E1 produce",
                                       true, cors_origin, cors_creds);
            }
        }

        if (producer_count < 1 || producer_count > 1000 ||
            records_per_producer < 1 || records_per_producer > 100000 ||
            start_producer_id < 1 || start_producer_id > 1000000) {
            return make_json_error(
                400,
                "Bad Request",
                "producer_count must be 1..1000, records_per_producer 1..100000, and start_producer_id 1..1000000",
                true,
                cors_origin,
                cors_creds);
        }

        cfg.producer_count = static_cast<int>(producer_count);
        cfg.records_per_producer = static_cast<int>(records_per_producer);
        cfg.start_producer_id = static_cast<int>(start_producer_id);

        ProducerBatchResult batch_res;
        bool notified = false;
        {
            std::lock_guard<std::mutex> engine_lock(sec.local_engine_mutex());
            const std::string log_path = sec.local_log_path();
            const std::filesystem::path log_parent = std::filesystem::path(log_path).parent_path();
            if (!log_parent.empty()) {
                std::error_code ec;
                std::filesystem::create_directories(log_parent, ec);
                if (ec) {
                    return make_json_error(500, "Internal Server Error", "failed to prepare local data directory",
                                           true, cors_origin, cors_creds);
                }
            }
            std::string e1_err;
            if (!generate_records_batch(log_path, cfg, batch_res, e1_err)) {
                const bool is_validation_err =
                    e1_err.rfind("invalid ", 0) == 0 ||
                    e1_err.rfind("severity ", 0) == 0 ||
                    e1_err.rfind("source ", 0) == 0 ||
                    e1_err.rfind("message ", 0) == 0 ||
                    e1_err.rfind("producer_count ", 0) == 0 ||
                    e1_err.rfind("records_per_producer ", 0) == 0 ||
                    e1_err.rfind("start_producer_id ", 0) == 0 ||
                    e1_err.rfind("producer_id ", 0) == 0;
                return make_json_error(
                    is_validation_err ? 400 : 500,
                    is_validation_err ? "Bad Request" : "Internal Server Error",
                    e1_err,
                    true,
                    cors_origin,
                    cors_creds);
            }
            std::string notify_err;
            notified = notify_records_available(notify_err);
        }

        std::ostringstream out;
        out << "{\"engine\":\"E1\",\"operation\":\"generate_records_batch\""
            << ",\"producer_count\":" << batch_res.producer_count
            << ",\"records_per_producer\":" << batch_res.records_per_producer
            << ",\"start_producer_id\":" << cfg.start_producer_id
            << ",\"requested_records\":" << batch_res.requested_records
            << ",\"records_written\":" << batch_res.records_written
            << ",\"count\":" << batch_res.records_written
            << ",\"producer_id\":" << cfg.start_producer_id
            << ",\"notified\":" << (notified ? "true" : "false")
            << ",\"producers\":[";
        for (std::size_t i = 0; i < batch_res.producers.size(); ++i) {
            if (i > 0) out << ',';
            const auto& ps = batch_res.producers[i];
            out << "{\"producer_id\":" << ps.producer_id
                << ",\"requested_records\":" << ps.requested_records
                << ",\"records_written\":" << ps.records_written
                << ",\"ok\":" << (ps.ok ? "true" : "false");
            if (!ps.error.empty()) {
                out << ",\"error\":\"" << json_escape(ps.error) << "\"";
            }
            out << "}";
        }
        out << "]}";
        return make_route_resp(200, "OK", out.str());
    }

    if (path == "/api/admin/e2/index") {
        SessionInfo sess;
        HttpResponse err_resp;
        if (!require_admin("POST", "POST, OPTIONS", sess, err_resp)) return err_resp;

        if (req.content_type != "application/json") {
            return make_json_error(400, "Bad Request", "Content-Type must be application/json",
                                   true, cors_origin, cors_creds);
        }
        std::unordered_map<std::string, std::string> json_str;
        std::unordered_map<std::string, std::int64_t> json_int;
        std::string parse_err;
        if (!parse_json_flat_object(exact_body, json_str, json_int, parse_err)) {
            return make_json_error(400, "Bad Request", parse_err, true, cors_origin, cors_creds);
        }
        if (!json_int.empty()) {
            return make_json_error(400, "Bad Request", "unexpected integer parameter in E2 index request",
                                   true, cors_origin, cors_creds);
        }
        std::string mode = "update";
        for (const auto& kv : json_str) {
            if (kv.first == "mode") mode = lower(kv.second);
            else {
                return make_json_error(400, "Bad Request",
                                       "unknown parameter '" + kv.first + "' for E2 index",
                                       true, cors_origin, cors_creds);
            }
        }
        if (mode != "build" && mode != "update") {
            return make_json_error(400, "Bad Request", "mode must be 'build' or 'update'",
                                   true, cors_origin, cors_creds);
        }

        IndexCheckpoint cp;
        {
            std::lock_guard<std::mutex> engine_lock(sec.local_engine_mutex());
            const std::string log_path = sec.local_log_path();
            const std::string idx_path = sec.local_index_path();
            for (const auto& p : {std::filesystem::path(log_path).parent_path(),
                                  std::filesystem::path(idx_path).parent_path()}) {
                if (!p.empty()) {
                    std::error_code ec;
                    std::filesystem::create_directories(p, ec);
                    if (ec) {
                        return make_json_error(500, "Internal Server Error", "failed to prepare local data directory",
                                               true, cors_origin, cors_creds);
                    }
                }
            }
            std::string e2_err;
            const bool ok = (mode == "build")
                ? build_index(log_path, idx_path, e2_err)
                : update_index(log_path, idx_path, e2_err);
            if (!ok) {
                return make_json_error(500, "Internal Server Error", e2_err, true, cors_origin, cors_creds);
            }
            std::string cp_err;
            load_checkpoint(get_checkpoint_path(idx_path), cp, cp_err);
        }
        std::ostringstream out;
        out << "{\"engine\":\"E2\",\"mode\":\"" << mode
            << "\",\"checkpoint_valid\":" << (cp.valid ? "true" : "false")
            << ",\"indexed_records\":" << cp.indexed_records
            << ",\"log_offset\":" << cp.log_offset
            << ",\"index_size\":" << cp.index_size << "}";
        return make_route_resp(200, "OK", out.str());
    }

    if (path == "/api/admin/e5/recover") {
        SessionInfo sess;
        HttpResponse err_resp;
        if (!require_admin("POST", "POST, OPTIONS", sess, err_resp)) return err_resp;

        if (req.content_type != "application/json") {
            return make_json_error(400, "Bad Request", "Content-Type must be application/json",
                                   true, cors_origin, cors_creds);
        }
        RecoveryStats stats;
        std::string report;
        {
            std::lock_guard<std::mutex> engine_lock(sec.local_engine_mutex());
            const std::string log_path = sec.local_log_path();
            const std::string idx_path = sec.local_index_path();
            for (const auto& p : {std::filesystem::path(log_path).parent_path(),
                                  std::filesystem::path(idx_path).parent_path()}) {
                if (!p.empty()) {
                    std::error_code ec;
                    std::filesystem::create_directories(p, ec);
                    if (ec) {
                        return make_json_error(500, "Internal Server Error", "failed to prepare local data directory",
                                               true, cors_origin, cors_creds);
                    }
                }
            }
            if (!recover_dataset(log_path, idx_path, stats, report)) {
                return make_json_error(500, "Internal Server Error", report, true, cors_origin, cors_creds);
            }
        }
        std::ostringstream out;
        out << "{\"engine\":\"E5\""
            << ",\"log_existed\":" << (stats.log_existed ? "true" : "false")
            << ",\"truncated_incomplete_tail\":" << (stats.truncated_incomplete_tail ? "true" : "false")
            << ",\"surviving_records\":" << stats.surviving_records
            << ",\"corrupt_lines_removed\":" << stats.corrupt_lines_removed
            << ",\"duplicate_records_removed\":" << stats.duplicate_records_removed
            << ",\"indexed_records\":" << stats.indexed_records
            << ",\"checkpoint_valid\":" << (stats.checkpoint_valid ? "true" : "false")
            << ",\"report\":\"" << json_escape(report) << "\"}";
        return make_route_resp(200, "OK", out.str());
    }

    if (path == "/api/admin/e5/reset") {
        SessionInfo sess;
        HttpResponse err_resp;
        if (!require_admin("POST", "POST, OPTIONS", sess, err_resp)) return err_resp;

        if (req.content_type != "application/json") {
            return make_json_error(400, "Bad Request", "Content-Type must be application/json",
                                   true, cors_origin, cors_creds);
        }
        std::unordered_map<std::string, std::string> json_str;
        std::unordered_map<std::string, std::int64_t> json_int;
        std::string parse_err;
        if (!parse_json_flat_object(exact_body, json_str, json_int, parse_err)) {
            return make_json_error(400, "Bad Request", parse_err, true, cors_origin, cors_creds);
        }
        if (!json_int.empty() || json_str.size() != 1 || json_str["confirm"] != "RESET") {
            return make_json_error(400, "Bad Request",
                                   "explicit dataset reset confirmation {\"confirm\":\"RESET\"} is required",
                                   true, cors_origin, cors_creds);
        }

        {
            std::lock_guard<std::mutex> engine_lock(sec.local_engine_mutex());
            std::string reset_err;
            if (!reset_dataset(sec.local_log_path(), sec.local_index_path(), reset_err)) {
                return make_json_error(500, "Internal Server Error", reset_err, true, cors_origin, cors_creds);
            }
        }
        return make_route_resp(200, "OK",
                               "{\"engine\":\"E5\",\"operation\":\"reset_dataset\",\"reset\":true}");
    }

    if (req.method != "GET" && req.method != "POST") {
        return make_json_error(405, "Method Not Allowed", "method not allowed; use GET or POST",
                               false, "", false, 0, "GET, POST, OPTIONS");
    }

    return make_json_error(
        404,
        "Not Found",
        "endpoint not found; use GET /api/public/search, GET /api/public/sources, GET /api/public/health, or authenticated /api/admin/* endpoints");
}

namespace {

std::vector<LogRecord> filter_and_redact_records(const std::vector<LogRecord>& records,
                                                 const std::vector<std::string>& query_tokens,
                                                 MatchMode mode,
                                                 std::size_t& out_excluded_count) {
    std::vector<LogRecord> kept;
    kept.reserve(records.size());
    out_excluded_count = 0;

    for (const auto& orig : records) {
        LogRecord red = orig;
        red.message = redact_sensitive_text(orig.message);
        red.source = redact_sensitive_text(orig.source);
        red.source_dataset = redact_sensitive_text(orig.source_dataset);
        red.component = redact_sensitive_text(orig.component);

        bool still_matches = true;
        if (!query_tokens.empty()) {
            const std::vector<std::string> vis_toks = tokenize(
                red.message + " " + red.severity + " " + red.source + " " +
                red.source_dataset + " " + red.component);
            std::unordered_set<std::string> vis_set(vis_toks.begin(), vis_toks.end());

            if (mode == MatchMode::AND) {
                for (const auto& qt : query_tokens) {
                    if (vis_set.find(qt) == vis_set.end()) {
                        still_matches = false;
                        break;
                    }
                }
            } else {
                still_matches = false;
                for (const auto& qt : query_tokens) {
                    if (vis_set.find(qt) != vis_set.end()) {
                        still_matches = true;
                        break;
                    }
                }
            }
        }

        if (still_matches) {
            kept.push_back(std::move(red));
        } else {
            ++out_excluded_count;
        }
    }
    return kept;
}

} // namespace

void filter_public_query_result(QueryResult& res) {
    if (res.records.empty()) return;

    std::size_t excluded_count = 0;
    std::vector<LogRecord> kept = filter_and_redact_records(
        res.records, res.tokens, res.normalized_query.mode, excluded_count);

    const bool unverified_multi_or =
        (res.tokens.size() > 1 &&
         res.normalized_query.mode == MatchMode::OR &&
         res.total_matches > res.records.size());

    if (excluded_count > 0 || unverified_multi_or) {
        const std::size_t lim = res.normalized_query.limit > 0
            ? static_cast<std::size_t>(res.normalized_query.limit)
            : 20;
        if (res.total_matches <= lim && res.normalized_query.offset == 0) {
            res.total_matches = kept.size();
        } else if (kept.empty()) {
            res.total_matches = 0;
        } else {
            res.total_matches = static_cast<std::size_t>(res.normalized_query.offset) + kept.size();
        }
    }

    res.records = std::move(kept);
}

bool execute_public_search(const Query& query,
                           const PublicSearchPageFn& fetch_fn,
                           QueryResult& out_result,
                           std::string& out_error) {
    out_result = QueryResult{};
    out_error.clear();
    const auto t0 = std::chrono::steady_clock::now();

    Query bounded_q = query;
    if (bounded_q.limit <= 0 || bounded_q.limit > 100) {
        bounded_q.limit = 20;
    }
    if (bounded_q.offset < 0) {
        bounded_q.offset = 0;
    }

    // Prevent probing literal secrets/PII directly in the public search query
    if (!bounded_q.term.empty() && redact_sensitive_text(bounded_q.term) != bounded_q.term) {
        Query val_q = bounded_q;
        val_q.term = "!";
        QueryResult val_res;
        if (!fetch_fn(val_q, val_res, out_error)) {
            return false;
        }
        out_result = std::move(val_res);
        out_result.normalized_query.term = bounded_q.term;
        out_result.normalized_query.limit = bounded_q.limit;
        out_result.normalized_query.offset = bounded_q.offset;
        out_result.tokens.clear();
        out_result.records.clear();
        out_result.total_matches = 0;
        return true;
    }

    const std::vector<std::string> query_tokens = tokenize(bounded_q.term);
    if (query_tokens.empty()) {
        if (!fetch_fn(bounded_q, out_result, out_error)) {
            return false;
        }
        std::size_t unused_excl = 0;
        out_result.records = filter_and_redact_records(
            out_result.records, query_tokens, out_result.normalized_query.mode, unused_excl);
        const auto t1 = std::chrono::steady_clock::now();
        out_result.latency_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return true;
    }

    constexpr std::int64_t kScanChunkSize = 1000;
    constexpr std::size_t kMaxPublicScanRows = 5000;

    std::vector<LogRecord> visible_all;
    Query norm_query = bounded_q;
    std::vector<std::string> norm_tokens;
    std::int64_t scan_offset = 0;
    std::size_t total_scanned = 0;
    bool have_meta = false;

    while (total_scanned < kMaxPublicScanRows) {
        const std::size_t remaining_budget = kMaxPublicScanRows - total_scanned;
        const std::int64_t chunk_lim = static_cast<std::int64_t>(
            std::min<std::size_t>(static_cast<std::size_t>(kScanChunkSize), remaining_budget));

        Query chunk_q = bounded_q;
        chunk_q.limit = chunk_lim;
        chunk_q.offset = scan_offset;

        QueryResult chunk_res;
        if (!fetch_fn(chunk_q, chunk_res, out_error)) {
            return false;
        }
        if (!have_meta) {
            norm_query = chunk_res.normalized_query;
            norm_tokens = chunk_res.tokens;
            have_meta = true;
        }

        if (chunk_res.records.empty()) {
            break;
        }

        total_scanned += chunk_res.records.size();
        std::size_t excluded_in_chunk = 0;
        std::vector<LogRecord> kept_chunk = filter_and_redact_records(
            chunk_res.records, norm_tokens, norm_query.mode, excluded_in_chunk);
        visible_all.insert(
            visible_all.end(),
            std::make_move_iterator(kept_chunk.begin()),
            std::make_move_iterator(kept_chunk.end()));

        const std::size_t raw_count = chunk_res.records.size();
        scan_offset += static_cast<std::int64_t>(raw_count);
        if (raw_count < static_cast<std::size_t>(chunk_lim) ||
            total_scanned >= chunk_res.total_matches) {
            break;
        }
    }

    norm_query.limit = bounded_q.limit;
    norm_query.offset = bounded_q.offset;

    out_result.normalized_query = norm_query;
    out_result.tokens = std::move(norm_tokens);
    out_result.total_matches = visible_all.size();

    const std::size_t start_idx = static_cast<std::size_t>(bounded_q.offset);
    const std::size_t max_take = static_cast<std::size_t>(bounded_q.limit);
    if (start_idx < visible_all.size()) {
        const std::size_t take = std::min(max_take, visible_all.size() - start_idx);
        out_result.records.reserve(take);
        for (std::size_t i = start_idx; i < start_idx + take; ++i) {
            out_result.records.push_back(std::move(visible_all[i]));
        }
    }

    const auto t1 = std::chrono::steady_clock::now();
    out_result.latency_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return true;
}

HttpResponse handle_http_request(const std::string& raw_request, PgConnectionPool* pool) {
    return handle_http_request(raw_request, pool, &default_security_manager(), "127.0.0.1");
}

// -----------------------------------------------------------------------------
// Concurrent Worker-Pool HttpServer
// -----------------------------------------------------------------------------

HttpServer::HttpServer(std::size_t worker_count,
                       std::size_t max_pending,
                       int io_timeout_ms,
                       SecurityManager* security)
    : worker_count_(std::max<std::size_t>(1, worker_count)),
      max_pending_(std::max<std::size_t>(1, max_pending)),
      io_timeout_ms_(sanitize_io_timeout_ms(io_timeout_ms)),
      security_(security ? security : &default_security_manager()) {}

HttpServer::~HttpServer() {
    stop();
}

bool HttpServer::start(int port, PgConnectionPool* pool, std::string& error) {
    std::lock_guard<std::mutex> lock(lifecycle_mutex_);
    return start_locked(port, pool, error);
}

bool HttpServer::start_locked(int port, PgConnectionPool* pool, std::string& error) {
    stop_locked();
    error.clear();

    if (port < 0 || port > 65535) {
        error = "invalid port " + std::to_string(port) + " (expected 0..65535)";
        return false;
    }

    pool_ = pool;
    stopping_.store(false);

#ifdef _WIN32
    WSADATA wsa{};
    const int wsa_rc = WSAStartup(MAKEWORD(2, 2), &wsa);
    if (wsa_rc != 0) {
        error = "WSAStartup failed with error " + std::to_string(wsa_rc);
        return false;
    }
    wsa_active_ = true;
#endif

    NativeSocket server = ::socket(AF_INET, SOCK_STREAM, 0);
    if (server == kInvalidNativeSocket) {
        error = "socket creation failed: " + last_socket_error_string();
        stop_locked();
        return false;
    }

    int yes = 1;
#ifdef _WIN32
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));
#else
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(static_cast<unsigned short>(port));

    const std::size_t clamped_backlog = std::clamp<std::size_t>(max_pending_, 64, 1024);
    const int listen_backlog = static_cast<int>(clamped_backlog);

    if (::bind(server, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0 ||
        ::listen(server, listen_backlog) != 0) {
        error = "bind/listen failed on port " + std::to_string(port) + ": " + last_socket_error_string();
        close_native_socket(static_cast<std::intptr_t>(server));
        stop_locked();
        return false;
    }

    sockaddr_in actual{};
#ifdef _WIN32
    int len = sizeof(actual);
#else
    socklen_t len = sizeof(actual);
#endif
    if (::getsockname(server, reinterpret_cast<sockaddr*>(&actual), &len) == 0) {
        bound_port_.store(static_cast<int>(ntohs(actual.sin_port)));
    } else {
        bound_port_.store(port);
    }

    listen_socket_.store(static_cast<std::intptr_t>(server));
    running_.store(true);

    workers_.reserve(worker_count_);
    for (std::size_t i = 0; i < worker_count_; ++i) {
        workers_.emplace_back(&HttpServer::worker_loop, this);
    }

    return true;
}

bool HttpServer::start_async(int port, PgConnectionPool* pool, std::string& error) {
    std::lock_guard<std::mutex> lock(lifecycle_mutex_);
    if (!start_locked(port, pool, error)) return false;
    accept_thread_ = std::thread(&HttpServer::run_accept_loop, this);
    return true;
}

void HttpServer::run_accept_loop() {
    while (!stopping_.load()) {
        NativeSocket lsock = static_cast<NativeSocket>(listen_socket_.load());
        if (lsock == kInvalidNativeSocket) break;

        NativeSocket client = ::accept(lsock, nullptr, nullptr);
        if (client == kInvalidNativeSocket) {
            if (stopping_.load() || listen_socket_.load() == -1) break;
            const AcceptErrorKind kind = classify_accept_error();
            if (kind == AcceptErrorKind::Fatal) {
                break;
            }
            if (kind == AcceptErrorKind::ResourceExhausted) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            continue;
        }

        std::intptr_t raw_client = static_cast<std::intptr_t>(client);
        bool accepted = false;
        {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            if (!stopping_.load() && pending_sockets_.size() < max_pending_) {
                pending_sockets_.push_back(raw_client);
                accepted = true;
            }
        }

        if (accepted) {
            queue_cv_.notify_one();
        } else {
            apply_socket_timeouts(client, std::min(io_timeout_ms_, 250));
            HttpResponse busy = make_json_error(503, "Service Unavailable",
                                                "server busy; pending request queue full",
                                                false, "", false, 1);
            send_all_and_close(raw_client, format_http_response(busy));
        }
    }
    running_.store(false);
}

std::size_t HttpServer::pending_count() const {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    return pending_sockets_.size();
}

void HttpServer::worker_loop() {
    for (;;) {
        std::intptr_t client = -1;
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            queue_cv_.wait(lock, [&]() {
                return stopping_.load() || !pending_sockets_.empty();
            });
            if (stopping_.load() && pending_sockets_.empty()) {
                return;
            }
            client = pending_sockets_.front();
            pending_sockets_.pop_front();
        }
        active_workers_.fetch_add(1);
        handle_client(client);
        active_workers_.fetch_sub(1);
    }
}

void HttpServer::handle_client(std::intptr_t raw_socket) {
    NativeSocket client = static_cast<NativeSocket>(raw_socket);
    apply_socket_timeouts(client, io_timeout_ms_);
    const std::string client_ip = peer_ip_from_socket(client);

    std::string req;
    char buf[4096];
    constexpr std::size_t kMaxHeaderBytes = 16384;
    constexpr std::size_t kMaxBodyBytes = 16384;
    bool headers_complete = false;
    bool timed_out = false;
    std::size_t hdr_end = std::string::npos;
    std::size_t sep_len = 0;

    while (req.size() < kMaxHeaderBytes) {
        const std::size_t to_read = std::min<std::size_t>(sizeof(buf), kMaxHeaderBytes - req.size());
#ifdef _WIN32
        int n = ::recv(client, buf, static_cast<int>(to_read), 0);
        if (n < 0) {
            if (WSAGetLastError() == WSAETIMEDOUT) timed_out = true;
            break;
        }
#else
        ssize_t n = ::recv(client, buf, to_read, 0);
        if (n < 0) {
            if (errno == EINTR && !stopping_.load()) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) timed_out = true;
            break;
        }
#endif
        if (n == 0) break;
        req.append(buf, static_cast<std::size_t>(n));
        const auto crlf = req.find("\r\n\r\n");
        const auto lf = req.find("\n\n");
        if (crlf != std::string::npos && (lf == std::string::npos || crlf < lf)) {
            hdr_end = crlf;
            sep_len = 4;
            headers_complete = true;
            break;
        }
        if (lf != std::string::npos) {
            hdr_end = lf;
            sep_len = 2;
            headers_complete = true;
            break;
        }
    }

    if (req.empty()) {
        // Client disconnected cleanly before sending a request (or timed out idle)
        close_native_socket(raw_socket);
        return;
    }

    if (timed_out && !headers_complete) {
        HttpResponse resp = make_json_error(408, "Request Timeout",
                                            "request timed out before headers completed");
        send_all_and_close(raw_socket, format_http_response(resp));
        return;
    }

    if (!headers_complete && req.size() >= kMaxHeaderBytes) {
        HttpResponse resp = make_json_error(431, "Request Header Fields Too Large",
                                            "request headers exceed maximum allowed size");
        send_all_and_close(raw_socket, format_http_response(resp));
        return;
    }

    if (!headers_complete) {
        HttpResponse resp = make_json_error(400, "Bad Request",
                                            "incomplete HTTP request headers");
        send_all_and_close(raw_socket, format_http_response(resp));
        return;
    }

    const ParsedHttpInput hdr_meta = parse_raw_http_input(req.substr(0, hdr_end + sep_len));
    if (hdr_meta.unsupported_transfer_encoding) {
        HttpResponse resp = make_json_error(501, "Not Implemented", "Transfer-Encoding is not supported");
        send_all_and_close(raw_socket, format_http_response(resp));
        return;
    }
    if (hdr_meta.bad_content_length) {
        HttpResponse resp = make_json_error(400, "Bad Request", "invalid Content-Length header");
        send_all_and_close(raw_socket, format_http_response(resp));
        return;
    }
    if (hdr_meta.has_content_length && hdr_meta.content_length > kMaxBodyBytes) {
        HttpResponse resp = make_json_error(413, "Payload Too Large",
                                            "request body exceeds maximum allowed size");
        send_all_and_close(raw_socket, format_http_response(resp));
        return;
    }

    if (hdr_meta.has_content_length && hdr_meta.content_length > 0) {
        const std::size_t target_total = hdr_end + sep_len + hdr_meta.content_length;
        bool body_timed_out = false;
        while (req.size() < target_total) {
            const std::size_t remaining = target_total - req.size();
            const std::size_t to_read = std::min<std::size_t>(sizeof(buf), remaining);
#ifdef _WIN32
            int n = ::recv(client, buf, static_cast<int>(to_read), 0);
            if (n < 0) {
                if (WSAGetLastError() == WSAETIMEDOUT) body_timed_out = true;
                break;
            }
#else
            ssize_t n = ::recv(client, buf, to_read, 0);
            if (n < 0) {
                if (errno == EINTR && !stopping_.load()) continue;
                if (errno == EAGAIN || errno == EWOULDBLOCK) body_timed_out = true;
                break;
            }
#endif
            if (n == 0) break;
            req.append(buf, static_cast<std::size_t>(n));
        }
        if (body_timed_out && req.size() < target_total) {
            HttpResponse resp = make_json_error(408, "Request Timeout",
                                                "request timed out before body completed");
            send_all_and_close(raw_socket, format_http_response(resp));
            return;
        }
        if (req.size() > target_total) {
            req.resize(target_total);
        }
    }

    HttpResponse resp = handle_http_request(req, pool_, security_, client_ip);
    send_all_and_close(raw_socket, format_http_response(resp));
}

void HttpServer::stop() {
    std::lock_guard<std::mutex> lock(lifecycle_mutex_);
    stop_locked();
}

void HttpServer::stop_locked() {
    stopping_.store(true);

    const std::intptr_t lsock = listen_socket_.exchange(-1);
    if (lsock != -1) {
#ifdef _WIN32
        ::shutdown(static_cast<SOCKET>(lsock), SD_BOTH);
#else
        ::shutdown(static_cast<int>(lsock), SHUT_RDWR);
#endif
        close_native_socket(lsock);
    }

    if (accept_thread_.joinable()) {
        accept_thread_.join();
    }

    queue_cv_.notify_all();
    for (auto& w : workers_) {
        if (w.joinable()) w.join();
    }
    workers_.clear();

    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        while (!pending_sockets_.empty()) {
            close_native_socket(pending_sockets_.front());
            pending_sockets_.pop_front();
        }
    }

    bound_port_.store(0);
    running_.store(false);

#ifdef _WIN32
    if (wsa_active_) {
        WSACleanup();
        wsa_active_ = false;
    }
#endif
}

int serve_http(int port, PgConnectionPool* pool) {
    if (pool == nullptr) {
        default_security_manager().set_producer_tsv_mode(true);
    }
    HttpServer server(8, 64);
    std::string error;
    if (!server.start(port, pool, error)) {
        std::cerr << error << '\n';
        return 1;
    }
    std::cout << "Listening on http://127.0.0.1:" << server.bound_port()
              << "/search?q=database (workers=8, max_pending=64)\n";
    server.run_accept_loop();
    return 0;
}

int serve_http(const std::string& log_path, const std::string& index_path, int port) {
    default_security_manager().set_local_log_and_index_paths(log_path, index_path);
    default_security_manager().set_producer_tsv_mode(true);
    return serve_http(port, nullptr);
}

} // namespace ls
