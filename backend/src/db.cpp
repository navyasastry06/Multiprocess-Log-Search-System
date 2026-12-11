#include "logsearch/db.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <unordered_map>

namespace ls {

namespace {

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

std::string strip_quotes(std::string s) {
    if (s.size() >= 2) {
        if ((s.front() == '"' && s.back() == '"') ||
            (s.front() == '\'' && s.back() == '\'')) {
            return s.substr(1, s.size() - 2);
        }
    }
    return s;
}

bool parse_positive_int(const std::string& s, int min_val, int max_val) {
    if (s.empty()) return false;
    for (unsigned char c : s) {
        if (!std::isdigit(c)) return false;
    }
    try {
        long long v = std::stoll(s);
        return v >= min_val && v <= max_val;
    } catch (...) {
        return false;
    }
}

void load_dotenv_into_map(std::unordered_map<std::string, std::string>& kv) {
    const std::vector<std::string> candidate_paths = {
        ".env",
        "../.env",
        "../../.env"
    };
    for (const auto& path : candidate_paths) {
        std::ifstream in(path);
        if (!in) continue;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::string trimmed = trim_copy(line);
            if (trimmed.empty() || trimmed[0] == '#') continue;
            if (trimmed.rfind("export ", 0) == 0) {
                trimmed = trim_copy(trimmed.substr(7));
            }
            const auto eq = trimmed.find('=');
            if (eq == std::string::npos || eq == 0) continue;
            std::string key = trim_copy(trimmed.substr(0, eq));
            std::string val = strip_quotes(trim_copy(trimmed.substr(eq + 1)));
            if (kv.find(key) == kv.end()) {
                kv.emplace(std::move(key), std::move(val));
            }
        }
        break; // Use the nearest .env file found
    }
}

std::string resolve_setting(const char* name,
                            const std::unordered_map<std::string, std::string>& dotenv,
                            const std::string& fallback = "") {
    if (const char* env_val = std::getenv(name)) {
        std::string s = trim_copy(env_val);
        if (!s.empty()) return s;
    }
    auto it = dotenv.find(name);
    if (it != dotenv.end() && !it->second.empty()) {
        return it->second;
    }
    return fallback;
}

bool is_valid_sslmode(const std::string& mode) {
    return mode == "disable" || mode == "allow" || mode == "prefer" ||
           mode == "require" || mode == "verify-ca" || mode == "verify-full";
}

} // namespace

bool load_db_config(DbConfig& out, std::string& error) {
    std::unordered_map<std::string, std::string> dotenv;
    load_dotenv_into_map(dotenv);

    DbConfig cfg;
    cfg.host = resolve_setting("DB_HOST", dotenv);
    cfg.port = resolve_setting("DB_PORT", dotenv, "5432");
    cfg.dbname = resolve_setting("DB_NAME", dotenv);
    cfg.user = resolve_setting("DB_USER", dotenv);
    cfg.password = resolve_setting("DB_PASSWORD", dotenv);
    cfg.sslmode = resolve_setting("DB_SSLMODE", dotenv, "require");
    cfg.connect_timeout = resolve_setting("DB_CONNECT_TIMEOUT", dotenv, "10");

    std::vector<std::string> missing;
    if (cfg.host.empty()) missing.push_back("DB_HOST");
    if (cfg.dbname.empty()) missing.push_back("DB_NAME");
    if (cfg.user.empty()) missing.push_back("DB_USER");
    if (cfg.password.empty()) missing.push_back("DB_PASSWORD");

    if (!missing.empty()) {
        error = "missing required database configuration: ";
        for (std::size_t i = 0; i < missing.size(); ++i) {
            if (i > 0) error += ", ";
            error += missing[i];
        }
        return false;
    }

    if (!parse_positive_int(cfg.port, 1, 65535)) {
        error = "invalid DB_PORT value: '" + cfg.port + "'";
        return false;
    }
    if (!parse_positive_int(cfg.connect_timeout, 1, 300)) {
        error = "invalid DB_CONNECT_TIMEOUT value: '" + cfg.connect_timeout + "'";
        return false;
    }
    if (!is_valid_sslmode(cfg.sslmode)) {
        error = "invalid DB_SSLMODE value: '" + cfg.sslmode + "'";
        return false;
    }

    out = std::move(cfg);
    return true;
}

// -----------------------------------------------------------------------------
// PgResult
// -----------------------------------------------------------------------------

PgResult::~PgResult() {
    if (res_) {
        PQclear(res_);
        res_ = nullptr;
    }
}

PgResult::PgResult(PgResult&& other) noexcept : res_(other.res_) {
    other.res_ = nullptr;
}

PgResult& PgResult::operator=(PgResult&& other) noexcept {
    if (this != &other) {
        if (res_) PQclear(res_);
        res_ = other.res_;
        other.res_ = nullptr;
    }
    return *this;
}

ExecStatusType PgResult::status() const {
    return res_ ? PQresultStatus(res_) : PGRES_FATAL_ERROR;
}

bool PgResult::is_tuples_ok() const {
    return status() == PGRES_TUPLES_OK;
}

bool PgResult::is_command_ok() const {
    return status() == PGRES_COMMAND_OK;
}

bool PgResult::is_ok() const {
    const ExecStatusType st = status();
    return st == PGRES_TUPLES_OK || st == PGRES_COMMAND_OK;
}

int PgResult::row_count() const {
    return res_ ? PQntuples(res_) : 0;
}

int PgResult::col_count() const {
    return res_ ? PQnfields(res_) : 0;
}

bool PgResult::is_null(int row, int col) const {
    return !res_ || PQgetisnull(res_, row, col) != 0;
}

std::string PgResult::value(int row, int col) const {
    if (!res_ || PQgetisnull(res_, row, col)) return {};
    const char* v = PQgetvalue(res_, row, col);
    return v ? std::string(v) : std::string();
}

std::string PgResult::error_message() const {
    if (!res_) return "null PGresult";
    const char* msg = PQresultErrorMessage(res_);
    return msg ? trim_copy(msg) : std::string();
}

// -----------------------------------------------------------------------------
// PgConnection
// -----------------------------------------------------------------------------

PgConnection::~PgConnection() {
    close();
}

PgConnection::PgConnection(PgConnection&& other) noexcept
    : conn_(other.conn_), last_connect_ms_(other.last_connect_ms_) {
    other.conn_ = nullptr;
    other.last_connect_ms_ = 0.0;
}

PgConnection& PgConnection::operator=(PgConnection&& other) noexcept {
    if (this != &other) {
        close();
        conn_ = other.conn_;
        last_connect_ms_ = other.last_connect_ms_;
        other.conn_ = nullptr;
        other.last_connect_ms_ = 0.0;
    }
    return *this;
}

void PgConnection::close() {
    if (conn_) {
        PQfinish(conn_);
        conn_ = nullptr;
    }
}

bool PgConnection::connect(const DbConfig& cfg, double& out_connect_ms, std::string& error) {
    close();

    const char* keywords[] = {
        "host",
        "port",
        "dbname",
        "user",
        "password",
        "sslmode",
        "connect_timeout",
        "application_name",
        nullptr
    };
    const char* values[] = {
        cfg.host.c_str(),
        cfg.port.c_str(),
        cfg.dbname.c_str(),
        cfg.user.c_str(),
        cfg.password.c_str(),
        cfg.sslmode.c_str(),
        cfg.connect_timeout.c_str(),
        "logsearch-e3",
        nullptr
    };

    const auto t0 = std::chrono::steady_clock::now();
    PGconn* raw = PQconnectdbParams(keywords, values, 0);
    const auto t1 = std::chrono::steady_clock::now();
    last_connect_ms_ = std::chrono::duration<double, std::milli>(t1 - t0).count();
    out_connect_ms = last_connect_ms_;

    if (!raw) {
        error = "libpq failed to allocate PGconn";
        return false;
    }
    if (PQstatus(raw) != CONNECTION_OK) {
        const char* msg = PQerrorMessage(raw);
        error = "PostgreSQL connection failed: " + (msg ? trim_copy(msg) : std::string("unknown error"));
        PQfinish(raw);
        return false;
    }

    conn_ = raw;
    return true;
}

bool PgConnection::is_alive() const {
    return conn_ != nullptr && PQstatus(conn_) == CONNECTION_OK;
}

PgResult PgConnection::exec_params(const std::string& sql,
                                   const std::vector<std::optional<std::string>>& params,
                                   std::string& error) {
    if (!is_alive()) {
        error = "database connection is not open or lost";
        return PgResult{};
    }

    std::vector<const char*> param_values;
    param_values.reserve(params.size());
    for (const auto& p : params) {
        param_values.push_back(p.has_value() ? p->c_str() : nullptr);
    }

    PGresult* raw = PQexecParams(
        conn_,
        sql.c_str(),
        static_cast<int>(param_values.size()),
        nullptr,
        param_values.empty() ? nullptr : param_values.data(),
        nullptr,
        nullptr,
        0
    );

    if (!raw) {
        const char* msg = PQerrorMessage(conn_);
        error = "SQL execution failed: " + (msg ? trim_copy(msg) : std::string("null PGresult"));
        return PgResult{};
    }

    PgResult res(raw);
    if (!res.is_ok()) {
        error = "SQL query error: " + res.error_message();
    }
    return res;
}

PgResult PgConnection::exec_params(const std::string& sql,
                                   const std::vector<std::string>& params,
                                   std::string& error) {
    std::vector<std::optional<std::string>> opt_params;
    opt_params.reserve(params.size());
    for (const auto& p : params) {
        opt_params.emplace_back(p);
    }
    return exec_params(sql, opt_params, error);
}

// -----------------------------------------------------------------------------
// PooledConnection & PgConnectionPool
// -----------------------------------------------------------------------------

PooledConnection::PooledConnection(PgConnectionPool* pool,
                                   std::unique_ptr<PgConnection> conn,
                                   double acquire_connect_ms,
                                   bool reused)
    : pool_(pool),
      conn_(std::move(conn)),
      acquire_connect_ms_(acquire_connect_ms),
      reused_(reused) {}

PooledConnection::~PooledConnection() {
    if (pool_ && conn_) {
        pool_->release(std::move(conn_), broken_ || !conn_->is_alive());
    }
}

PooledConnection::PooledConnection(PooledConnection&& other) noexcept
    : pool_(other.pool_),
      conn_(std::move(other.conn_)),
      acquire_connect_ms_(other.acquire_connect_ms_),
      reused_(other.reused_),
      broken_(other.broken_) {
    other.pool_ = nullptr;
    other.acquire_connect_ms_ = 0.0;
    other.reused_ = false;
    other.broken_ = false;
}

PooledConnection& PooledConnection::operator=(PooledConnection&& other) noexcept {
    if (this != &other) {
        if (pool_ && conn_) {
            pool_->release(std::move(conn_), broken_ || !conn_->is_alive());
        }
        pool_ = other.pool_;
        conn_ = std::move(other.conn_);
        acquire_connect_ms_ = other.acquire_connect_ms_;
        reused_ = other.reused_;
        broken_ = other.broken_;
        other.pool_ = nullptr;
        other.acquire_connect_ms_ = 0.0;
        other.reused_ = false;
        other.broken_ = false;
    }
    return *this;
}

PgConnectionPool::PgConnectionPool(std::size_t max_connections)
    : max_connections_(std::max<std::size_t>(1, max_connections)) {}

PgConnectionPool::~PgConnectionPool() {
    clear();
}

void PgConnectionPool::configure(const DbConfig& cfg) {
    std::lock_guard<std::mutex> lock(mutex_);
    idle_.clear();
    config_ = cfg;
    configured_ = true;
}

void PgConnectionPool::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    idle_.clear();
}

bool PgConnectionPool::acquire(PooledConnection& out_lease, std::string& error) {
    DbConfig local_cfg;
    std::unique_ptr<PgConnection> candidate;

    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (!configured_) {
            DbConfig loaded;
            if (!load_db_config(loaded, error)) {
                return false;
            }
            config_ = std::move(loaded);
            configured_ = true;
        }
        local_cfg = config_;

        cv_.wait(lock, [&]() {
            return !idle_.empty() || active_count_ < max_connections_;
        });

        while (!idle_.empty()) {
            auto c = std::move(idle_.back());
            idle_.pop_back();
            if (c && c->is_alive()) {
                candidate = std::move(c);
                break;
            }
        }
        ++active_count_;
    }

    if (candidate) {
        // Verify pooled connection is still healthy before handing it out
        std::string ping_err;
        PgResult ping = candidate->exec_params("SELECT 1", std::vector<std::string>{}, ping_err);
        if (ping.is_tuples_ok()) {
            out_lease = PooledConnection(this, std::move(candidate), 0.0, true);
            return true;
        }
        // Stale pooled socket: drop it and open a fresh connection below
        candidate.reset();
    }

    auto fresh = std::make_unique<PgConnection>();
    double connect_ms = 0.0;
    if (!fresh->connect(local_cfg, connect_ms, error)) {
        std::lock_guard<std::mutex> lock(mutex_);
        --active_count_;
        cv_.notify_one();
        return false;
    }

    out_lease = PooledConnection(this, std::move(fresh), connect_ms, false);
    return true;
}

void PgConnectionPool::release(std::unique_ptr<PgConnection> conn, bool broken) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!broken && conn && conn->is_alive() && idle_.size() < max_connections_) {
        idle_.push_back(std::move(conn));
    }
    if (active_count_ > 0) {
        --active_count_;
    }
    cv_.notify_one();
}

PgConnectionPool& default_db_pool() {
    static PgConnectionPool pool(8);
    return pool;
}

} // namespace ls
