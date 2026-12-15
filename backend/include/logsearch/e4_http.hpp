#pragma once
#include "logsearch/db.hpp"
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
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
};

/// Escapes a string safely for JSON output (including control characters).
std::string json_escape(const std::string& s);

/// Decodes application/x-www-form-urlencoded / percent-encoded URL components.
bool url_decode(const std::string& in, std::string& out);

/// Evaluates a single raw HTTP/1.x request against E3 (Supabase PostgreSQL)
/// without performing network I/O, making request validation and JSON
/// formatting directly testable.
HttpResponse handle_http_request(const std::string& raw_request,
                                 PgConnectionPool* pool = nullptr);

/// Concurrent, bounded worker-pool HTTP server for E4 (Winsock2 on Windows,
/// POSIX sockets on Unix). Each worker acquires its own PgConnection lease
/// from PgConnectionPool and never shares a PGconn across threads.
class HttpServer {
public:
    HttpServer(std::size_t worker_count = 8,
               std::size_t max_pending = 64,
               int io_timeout_ms = 5000);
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

private:
    bool start_locked(int port, PgConnectionPool* pool, std::string& error);
    void stop_locked();
    void worker_loop();
    void handle_client(std::intptr_t raw_socket);

    std::size_t worker_count_;
    std::size_t max_pending_;
    int io_timeout_ms_;
    PgConnectionPool* pool_ = nullptr;

    std::atomic<std::intptr_t> listen_socket_{-1};
    std::atomic<int> bound_port_{0};
#ifdef _WIN32
    bool wsa_active_ = false;
#endif

    std::atomic<bool> stopping_{false};
    std::atomic<bool> running_{false};

    std::mutex lifecycle_mutex_;
    std::mutex queue_mutex_;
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
