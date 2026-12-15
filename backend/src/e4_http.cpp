#include "logsearch/e4_http.hpp"
#include "logsearch/e3_query.hpp"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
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

std::string serialize_error_json(const std::string& message) {
    return "{\"error\":\"" + json_escape(message) + "\"}";
}

HttpResponse make_json_error(int status, const char* status_text, const std::string& message) {
    return HttpResponse{status, status_text, "application/json", serialize_error_json(message)};
}

std::string serialize_health_json(const HealthStatus& hs, bool ok) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(3);
    out << "{"
        << "\"status\":\"" << (ok ? "ok" : "unavailable") << "\","
        << "\"engine\":\"E4\","
        << "\"backend\":\"postgresql\","
        << "\"e3_ready\":" << (ok ? "true" : "false") << ","
        << "\"db_connected\":" << (hs.db_connected ? "true" : "false") << ","
        << "\"index_populated\":" << (hs.index_populated ? "true" : "false") << ","
        << "\"check_ms\":" << finite_or_zero(hs.check_ms);
    if (!hs.error.empty()) {
        out << ",\"error\":\"" << json_escape(hs.error) << "\"";
    }
    out << "}";
    return out.str();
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
    out << "HTTP/1.1 " << resp.status << ' ' << resp.status_text << "\r\n"
        << "Access-Control-Allow-Origin: *\r\n"
        << "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
        << "Access-Control-Allow-Headers: Content-Type, Accept\r\n"
        << "Access-Control-Max-Age: 86400\r\n"
        << "Cache-Control: no-store\r\n"
        << "Connection: close\r\n";
    if (resp.status == 405) {
        out << "Allow: GET, OPTIONS\r\n";
    }
    if (resp.status == 503) {
        out << "Retry-After: 1\r\n";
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

HttpResponse handle_http_request(const std::string& raw_request, PgConnectionPool* pool) {
    const auto line_end = raw_request.find('\n');
    std::string request_line = (line_end == std::string::npos)
        ? raw_request
        : raw_request.substr(0, line_end);
    if (!request_line.empty() && request_line.back() == '\r') {
        request_line.pop_back();
    }

    std::istringstream in(request_line);
    std::string method, target, version, extra;
    if (!(in >> method >> target >> version) || (in >> extra)) {
        return make_json_error(400, "Bad Request", "malformed HTTP request line");
    }

    if (!is_valid_http_version_syntax(version)) {
        return make_json_error(400, "Bad Request", "malformed HTTP version");
    }

    if (version != "HTTP/1.1" && version != "HTTP/1.0") {
        return make_json_error(505, "HTTP Version Not Supported",
                               "HTTP version not supported; use HTTP/1.0 or HTTP/1.1");
    }

    if (method == "OPTIONS") {
        if (target != "*" && !is_valid_origin_target(target)) {
            return make_json_error(400, "Bad Request",
                                   "invalid request target; expected origin-form path starting with '/'");
        }
        return HttpResponse{204, "No Content", "", ""};
    }

    if (method != "GET") {
        return make_json_error(405, "Method Not Allowed", "method not allowed; use GET");
    }

    if (!is_valid_origin_target(target)) {
        return make_json_error(400, "Bad Request",
                               "invalid request target; expected origin-form path starting with '/' without fragments");
    }

    const auto qpos = target.find('?');
    const std::string path = (qpos == std::string::npos) ? target : target.substr(0, qpos);
    const std::string query_str = (qpos == std::string::npos) ? std::string() : target.substr(qpos + 1);

    if (path == "/health") {
        HealthStatus hs;
        const bool ok = check_health(hs, pool);
        const std::string body = serialize_health_json(hs, ok);
        if (!ok) {
            return HttpResponse{503, "Service Unavailable", "application/json", body};
        }
        return HttpResponse{200, "OK", "application/json", body};
    }

    if (path == "/sources") {
        std::vector<std::string> sources;
        std::string error;
        if (!list_sources(sources, error, pool)) {
            return make_json_error(503, "Service Unavailable", error);
        }
        return HttpResponse{200, "OK", "application/json", serialize_sources_json(sources)};
    }

    if (path != "/search") {
        return make_json_error(404, "Not Found",
                               "endpoint not found; use GET /search?q=term, GET /sources, or GET /health");
    }

    Query q;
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
                    return make_json_error(400, "Bad Request",
                                           "invalid percent-encoding in query parameter");
                }
                if (k.empty()) {
                    return make_json_error(400, "Bad Request", "empty query parameter name");
                }
                if (!seen_params.insert(k).second) {
                    return make_json_error(400, "Bad Request",
                                           "duplicate query parameter: '" + k + "'");
                }

                if (k == "q") {
                    q.term = v;
                } else if (k == "severity") {
                    q.severity = v;
                } else if (k == "source") {
                    q.source = v;
                } else if (k == "component") {
                    q.component = v;
                } else if (k == "mode") {
                    const std::string m = lower(v);
                    if (m.empty() || m == "and") q.mode = MatchMode::AND;
                    else if (m == "or") q.mode = MatchMode::OR;
                    else {
                        return make_json_error(400, "Bad Request",
                                               "invalid mode; expected 'and' or 'or'");
                    }
                } else if (k == "from") {
                    if (!v.empty() && !parse_int64_strict(v, q.from_ts)) {
                        return make_json_error(400, "Bad Request", "invalid 'from' timestamp");
                    }
                } else if (k == "to") {
                    if (!v.empty() && !parse_int64_strict(v, q.to_ts)) {
                        return make_json_error(400, "Bad Request", "invalid 'to' timestamp");
                    }
                } else if (k == "limit") {
                    if (!v.empty() && !parse_int64_strict(v, q.limit)) {
                        return make_json_error(400, "Bad Request", "invalid 'limit' parameter");
                    }
                } else if (k == "offset") {
                    if (!v.empty() && !parse_int64_strict(v, q.offset)) {
                        return make_json_error(400, "Bad Request", "invalid 'offset' parameter");
                    }
                } else {
                    return make_json_error(400, "Bad Request",
                                           "unknown query parameter: '" + k + "'");
                }
            }
            if (amp == std::string::npos) break;
            pos = amp + 1;
        }
    }

    QueryResult res;
    std::string error;
    if (!search_logs(q, res, error, pool)) {
        const bool is_query_validation_error =
            error.rfind("invalid timestamp range", 0) == 0 ||
            error.rfind("invalid pagination", 0) == 0 ||
            error.rfind("invalid severity filter", 0) == 0 ||
            error.rfind("invalid source filter", 0) == 0 ||
            error.rfind("conflicting ", 0) == 0;
        if (is_query_validation_error) {
            return make_json_error(400, "Bad Request", error);
        }
        return make_json_error(500, "Internal Server Error", error);
    }

    return HttpResponse{200, "OK", "application/json", serialize_search_json(res)};
}

// -----------------------------------------------------------------------------
// Concurrent Worker-Pool HttpServer
// -----------------------------------------------------------------------------

HttpServer::HttpServer(std::size_t worker_count,
                       std::size_t max_pending,
                       int io_timeout_ms)
    : worker_count_(std::max<std::size_t>(1, worker_count)),
      max_pending_(std::max<std::size_t>(1, max_pending)),
      io_timeout_ms_(sanitize_io_timeout_ms(io_timeout_ms)) {}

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
            apply_socket_timeouts(client, io_timeout_ms_);
            HttpResponse busy = make_json_error(503, "Service Unavailable",
                                                "server busy; pending request queue full");
            send_all_and_close(raw_client, format_http_response(busy));
        }
    }
    running_.store(false);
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
        handle_client(client);
    }
}

void HttpServer::handle_client(std::intptr_t raw_socket) {
    NativeSocket client = static_cast<NativeSocket>(raw_socket);
    apply_socket_timeouts(client, io_timeout_ms_);

    std::string req;
    char buf[4096];
    constexpr std::size_t kMaxHeaderBytes = 16384;
    bool headers_complete = false;
    bool timed_out = false;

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
        if (req.find("\r\n\r\n") != std::string::npos ||
            req.find("\n\n") != std::string::npos) {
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

    HttpResponse resp = handle_http_request(req, pool_);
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
    (void)log_path;
    (void)index_path;
    return serve_http(port, nullptr);
}

} // namespace ls
