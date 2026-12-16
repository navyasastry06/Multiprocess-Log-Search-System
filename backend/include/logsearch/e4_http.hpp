#pragma once
#include "logsearch/db.hpp"
#include "logsearch/e3_query.hpp"
#include "logsearch/e4_security.hpp"
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ls {

struct HttpResponse {
    int status = 200;
    std::string status_text = "OK";
    std::string content_type = "application/json";
    std::string body;
    int retry_after_seconds = 0;
    std::string allow_methods;
    std::string set_cookie;
    std::string cors_origin;
    bool cors_credentials = false;
    bool expose_retry_after = false;
    bool is_auth_or_admin = false;
};

/// Escapes a string safely for JSON output (including control characters).
std::string json_escape(const std::string& s);

/// Decodes application/x-www-form-urlencoded / percent-encoded URL components.
bool url_decode(const std::string& in, std::string& out);

/// Redacts public result fields and suppresses matches whose query tokens exist
/// only inside redacted sensitive spans to prevent secret-existence oracle leaks.
void filter_public_query_result(QueryResult& res);

using PublicSearchPageFn = std::function<bool(const Query& query, QueryResult& result, std::string& error)>;

/// Executes a public search against E3 (or a test page-fetch callback) across
/// pages up to a bounded scan cap, filtering secret-only matches before computing
/// total_matches and slicing the requested page so later-page secrets cannot
/// leak via total_matches, count, or pagination.
bool execute_public_search(const Query& query,
                           const PublicSearchPageFn& fetch_fn,
                           QueryResult& out_result,
                           std::string& out_error);

/// Evaluates a single raw HTTP/1.x request with explicit security context and client IP.
HttpResponse handle_http_request(const std::string& raw_request,
                                 PgConnectionPool* pool,
                                 SecurityManager* security,
                                 const std::string& client_ip = "127.0.0.1");

/// Evaluates a single raw HTTP/1.x request against E3 (Supabase PostgreSQL)
/// without performing network I/O, using default_security_manager().
HttpResponse handle_http_request(const std::string& raw_request,
                                 PgConnectionPool* pool = nullptr);

/// Concurrent, bounded worker-pool HTTP server for E4 (Winsock2 on Windows,
/// POSIX sockets on Unix). Each worker acquires its own PgConnection lease
/// from PgConnectionPool and never shares a PGconn across threads.
class HttpServer {
public:
    HttpServer(std::size_t worker_count = 8,
               std::size_t max_pending = 64,
               int io_timeout_ms = 5000,
               SecurityManager* security = nullptr);
    ~HttpServer();

    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    /// Binds to 127.0.0.1:<port> (port=0 picks an ephemeral port) and starts workers.
    bool start(int port, PgConnectionPool* pool, std::string& error);

    /// Runs the accept loop on the calling thread until stop() is called.
    void run_accept_loop();

    /// Starts the accept loop on a background thread (useful for tests/embedded mode).
    bool start_async(int port, PgConnectionPool* pool, std::string& error);

    /// Signals shutdown, unblocks accept(), joins all workers, and closes sockets.
    void stop();

    int bound_port() const { return bound_port_.load(); }
    bool is_running() const { return running_.load(); }
    std::size_t pending_count() const;
    std::size_t active_worker_count() const { return active_workers_.load(); }

private:
    bool start_locked(int port, PgConnectionPool* pool, std::string& error);
    void stop_locked();
    void worker_loop();
    void handle_client(std::intptr_t raw_socket);

    std::size_t worker_count_;
    std::size_t max_pending_;
    int io_timeout_ms_;
    PgConnectionPool* pool_ = nullptr;
    SecurityManager* security_ = nullptr;

    std::atomic<std::intptr_t> listen_socket_{-1};
    std::atomic<int> bound_port_{0};
#ifdef _WIN32
    bool wsa_active_ = false;
#endif

    std::atomic<bool> stopping_{false};
    std::atomic<bool> running_{false};
    std::atomic<std::size_t> active_workers_{0};

    std::mutex lifecycle_mutex_;
    mutable std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    std::deque<std::intptr_t> pending_sockets_;
    std::vector<std::thread> workers_;
    std::thread accept_thread_;
};

/// Starts the concurrent HTTP query server on 127.0.0.1:<port> (blocking until stopped).
int serve_http(int port, PgConnectionPool* pool = nullptr);

/// Backward-compatible overload preserving existing CLI/E4 signature.
int serve_http(const std::string& log_path, const std::string& index_path, int port);

} // namespace ls
