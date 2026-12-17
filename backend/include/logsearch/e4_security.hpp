#pragma once
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace ls {

/// Configuration for the single environment-provisioned administrator account.
struct AdminAuthConfig {
    bool configured = false;
    std::string username;
    std::string password_hash;
    int session_ttl_seconds = 3600;
    bool secure_cookies = false;
    bool allow_json_token = false;
    std::string config_error;
};

/// Information about an evaluated administrator session token.
struct SessionInfo {
    bool valid = false;
    std::string username;
    std::string csrf_token;
    std::int64_t expires_in_seconds = 0;
};

/// Outcome of an administrator login attempt.
enum class LoginResult {
    Success,
    InvalidCredentials,
    NotConfigured
};

/// Constant-time string comparison (avoids timing side-channels on secrets/tokens).
bool constant_time_equals(const std::string& a, const std::string& b);

/// Hashes a password with a random 16-byte salt using PBKDF2-HMAC-SHA256.
/// Format: pbkdf2_sha256$<iterations>$<salt_hex>$<hash_hex>
bool hash_password_pbkdf2(const std::string& password,
                          std::string& out_hash,
                          std::string& error,
                          int iterations = 210000);

/// Verifies a plaintext password against a stored pbkdf2_sha256 hash in constant time.
bool verify_password_pbkdf2(const std::string& password, const std::string& stored_hash);

/// Loads single-admin configuration from process environment variables or nearest .env.
bool load_admin_auth_config(AdminAuthConfig& out);

/// Redacts passwords, tokens, credentials, secrets, private keys, and PII from log text.
std::string redact_sensitive_text(const std::string& input);

/// Thread-safe fixed-window per-client rate limiter with bounded bucket eviction.
class RateLimiter {
public:
    RateLimiter(int max_requests = 60, int window_seconds = 60);

    void configure(int max_requests, int window_seconds);
    bool allow(const std::string& key, int& retry_after_seconds);
    void clear();

    int max_requests() const;
    int window_seconds() const;

private:
    struct Bucket {
        std::chrono::steady_clock::time_point window_start;
        int count = 0;
    };

    mutable std::mutex mutex_;
    int max_requests_;
    int window_seconds_;
    std::unordered_map<std::string, Bucket> buckets_;
};

/// Thread-safe security state for E4 (single-admin auth, sessions, rate limits, local data dir).
class SecurityManager {
public:
    SecurityManager();

    void set_admin_config(const AdminAuthConfig& cfg);
    void clear_admin_config_override();
    AdminAuthConfig current_admin_config() const;

    void set_public_rate_limit(int max_requests, int window_seconds);
    void set_login_rate_limit(int max_requests, int window_seconds);
    void set_admin_rate_limit(int max_requests, int window_seconds);
    void reset_rate_limits();

    void set_local_data_dir(const std::string& dir);
    std::string local_data_dir() const;

    void set_local_log_and_index_paths(const std::string& log_path, const std::string& index_path);
    std::string local_log_path() const;
    std::string local_index_path() const;

    void set_producer_tsv_mode(bool enabled);
    bool producer_tsv_mode() const;

    void set_allowed_origins(const std::vector<std::string>& origins);
    void clear_allowed_origins_override();
    std::vector<std::string> allowed_origins() const;
    bool is_trusted_origin(const std::string& origin) const;

    bool secure_cookies_enabled() const;
    bool allow_json_token_enabled() const;

    std::mutex& local_engine_mutex() { return local_engine_mutex_; }

    bool check_public_rate_limit(const std::string& client_ip, int& retry_after_seconds);
    bool check_login_rate_limit(const std::string& client_ip, int& retry_after_seconds);
    bool check_admin_rate_limit(const std::string& client_ip, int& retry_after_seconds);

    LoginResult login(const std::string& username,
                      const std::string& password,
                      std::string& out_token,
                      std::string& out_csrf_token,
                      int& out_ttl_seconds,
                      std::string& out_error);
    LoginResult login(const std::string& username,
                      const std::string& password,
                      std::string& out_token,
                      int& out_ttl_seconds,
                      std::string& out_error);
    void logout(const std::string& token);
    SessionInfo validate_session(const std::string& token);
    void clear_sessions();

private:
    struct SessionEntry {
        std::string username;
        std::string csrf_token;
        std::chrono::steady_clock::time_point created_at;
        std::chrono::steady_clock::time_point expires_at;
    };

    void prune_expired_sessions_locked(std::chrono::steady_clock::time_point now);

    mutable std::mutex config_mutex_;
    bool has_override_config_ = false;
    AdminAuthConfig override_config_;
    bool has_override_origins_ = false;
    std::vector<std::string> override_origins_;
    std::string local_data_dir_ = "data";
    std::string local_log_path_ = "data/logs.tsv";
    std::string local_index_path_ = "data/index.tsv";
    bool producer_tsv_mode_ = false;
    mutable std::mutex local_engine_mutex_;

    std::mutex session_mutex_;
    std::unordered_map<std::string, SessionEntry> sessions_;

    RateLimiter public_limiter_;
    RateLimiter login_limiter_;
    RateLimiter admin_limiter_;
};

/// Returns the process-wide default SecurityManager instance.
SecurityManager& default_security_manager();

} // namespace ls
