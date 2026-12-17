#pragma once
#include <condition_variable>
#include <cstddef>
#include <libpq-fe.h>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace ls {

/// Configuration required to connect to PostgreSQL / Supabase over TLS.
struct DbConfig {
    std::string host;
    std::string port = "5432";
    std::string dbname;
    std::string user;
    std::string password;
    std::string sslmode = "require";
    std::string connect_timeout = "10";
};

/// Loads database configuration from environment variables, falling back to
/// `.env` files in the current or parent directories for unset keys.
bool load_db_config(DbConfig& out, std::string& error);

/// RAII wrapper around libpq's PGresult*. Move-only.
class PgResult {
public:
    PgResult() = default;
    explicit PgResult(PGresult* res) : res_(res) {}
    ~PgResult();

    PgResult(const PgResult&) = delete;
    PgResult& operator=(const PgResult&) = delete;
    PgResult(PgResult&& other) noexcept;
    PgResult& operator=(PgResult&& other) noexcept;

    PGresult* raw() const { return res_; }
    explicit operator bool() const { return res_ != nullptr; }

    ExecStatusType status() const;
    bool is_tuples_ok() const;
    bool is_command_ok() const;
    bool is_ok() const;

    int row_count() const;
    int col_count() const;
    bool is_null(int row, int col) const;
    std::string value(int row, int col) const;
    std::string error_message() const;

private:
    PGresult* res_ = nullptr;
};

/// RAII wrapper around a single libpq PGconn* (never shared across threads).
class PgConnection {
public:
    PgConnection() = default;
    ~PgConnection();

    PgConnection(const PgConnection&) = delete;
    PgConnection& operator=(const PgConnection&) = delete;
    PgConnection(PgConnection&& other) noexcept;
    PgConnection& operator=(PgConnection&& other) noexcept;

    bool connect(const DbConfig& cfg, double& out_connect_ms, std::string& error);
    bool is_alive() const;
    void close();

    /// Executes a parameterized SQL query using PQexecParams.
    /// Null std::optional entries bind as SQL NULL.
    PgResult exec_params(const std::string& sql,
                         const std::vector<std::optional<std::string>>& params,
                         std::string& error);

    /// Convenience overload where all parameters are non-null strings.
    PgResult exec_params(const std::string& sql,
                         const std::vector<std::string>& params,
                         std::string& error);

    double last_connect_ms() const { return last_connect_ms_; }

private:
    PGconn* conn_ = nullptr;
    double last_connect_ms_ = 0.0;
};

class PgConnectionPool;

/// Exclusive RAII lease of a single PgConnection from a PgConnectionPool.
class PooledConnection {
public:
    PooledConnection() = default;
    ~PooledConnection();

    PooledConnection(const PooledConnection&) = delete;
    PooledConnection& operator=(const PooledConnection&) = delete;
    PooledConnection(PooledConnection&& other) noexcept;
    PooledConnection& operator=(PooledConnection&& other) noexcept;

    PgConnection* get() const { return conn_.get(); }
    PgConnection* operator->() const { return conn_.get(); }
    explicit operator bool() const { return conn_ != nullptr; }

    double acquire_connect_ms() const { return acquire_connect_ms_; }
    bool reused() const { return reused_; }
    void mark_broken() { broken_ = true; }

private:
    friend class PgConnectionPool;
    PooledConnection(PgConnectionPool* pool,
                     std::unique_ptr<PgConnection> conn,
                     double acquire_connect_ms,
                     bool reused);

    PgConnectionPool* pool_ = nullptr;
    std::unique_ptr<PgConnection> conn_;
    double acquire_connect_ms_ = 0.0;
    bool reused_ = false;
    bool broken_ = false;
};

/// Thread-safe connection pool ensuring each caller gets its own PGconn.
class PgConnectionPool {
public:
    explicit PgConnectionPool(std::size_t max_connections = 8);
    ~PgConnectionPool();

    PgConnectionPool(const PgConnectionPool&) = delete;
    PgConnectionPool& operator=(const PgConnectionPool&) = delete;

    /// Configures the pool explicitly (clears any idle connections from a prior config).
    void configure(const DbConfig& cfg);

    /// Acquires an exclusive connection for the calling thread.
    /// If not yet configured, loads DbConfig via load_db_config().
    bool acquire(PooledConnection& out_lease, std::string& error);

    /// Drops all idle connections (useful for cleanup or credential rotation).
    void clear();

private:
    friend class PooledConnection;
    void release(std::unique_ptr<PgConnection> conn, bool broken);

    std::size_t max_connections_ = 8;
    std::mutex mutex_;
    std::condition_variable cv_;
    bool configured_ = false;
    DbConfig config_;
    std::size_t active_count_ = 0;
    std::vector<std::unique_ptr<PgConnection>> idle_;
};

/// Process-wide shared connection pool for default E3 searches.
PgConnectionPool& default_db_pool();

} // namespace ls
