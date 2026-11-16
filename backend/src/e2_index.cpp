#include "logsearch/e2_index.hpp"
#include "logsearch/common.hpp"
#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>
#include <unordered_set>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__unix__)
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ls {

namespace {

// Process-wide mutex to serialize threads within the same process
static std::mutex s_e2_process_mutex;

// Test-only crash injection flag (disabled by default; enabled only via set_test_crash_injection_enabled)
static bool s_test_crash_injection_enabled = false;

// Test-only snapshot retry simulation counter (disabled by default; enabled only via set_test_simulate_snapshot_retry)
static int s_test_simulate_snapshot_retry = 0;

// FNV-1a 64-bit non-cryptographic hash constants and helper
constexpr std::uint64_t FNV_OFFSET_BASIS_64 = 14695981039346656037ULL;
constexpr std::uint64_t FNV_PRIME_64 = 1099511628211ULL;

inline std::uint64_t fnv1a_update(std::uint64_t hash, const char* data, std::size_t len) {
    for (std::size_t i = 0; i < len; ++i) {
        hash ^= static_cast<unsigned char>(data[i]);
        hash *= FNV_PRIME_64;
    }
    return hash;
}

#if defined(_WIN32)
// Helper: reliable Windows chunk writing
bool win32_write_all(HANDLE hFile, const char* data, std::size_t len, DWORD& last_err) {
    std::size_t written_total = 0;
    while (written_total < len) {
        DWORD to_write = static_cast<DWORD>(std::min<std::size_t>(len - written_total, 65536));
        DWORD written = 0;
        if (!WriteFile(hFile, data + written_total, to_write, &written, NULL) || written == 0) {
            last_err = GetLastError();
            return false;
        }
        written_total += written;
    }
    return true;
}
#elif defined(__unix__)
// Helper: reliable POSIX chunk writing handling partial writes and EINTR
bool posix_write_all(int fd, const char* data, std::size_t len) {
    std::size_t written = 0;
    while (written < len) {
        ssize_t n = ::write(fd, data + written, len - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        written += static_cast<std::size_t>(n);
    }
    return true;
}
#endif

// Strict unsigned 64-bit integer parser: requires entire string to be valid digits
bool parse_uint64_strict(const std::string& s, std::uint64_t& out) {
    if (s.empty()) return false;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
    }
    auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return (ec == std::errc() && ptr == s.data() + s.size());
}

// Helper: atomic file replacement across Windows and POSIX with retry on transient Windows locks
bool atomic_replace_file(const std::string& src, const std::string& dst, std::string& error) {
#if defined(_WIN32)
    for (int retry = 0; retry < 5; ++retry) {
        if (MoveFileExA(src.c_str(), dst.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }
        DWORD err = GetLastError();
        if (err != ERROR_ACCESS_DENIED && err != ERROR_SHARING_VIOLATION) {
            break;
        }
        Sleep(10);
    }
    error = "MoveFileExA failed (" + src + " -> " + dst + "); Windows error: " +
            std::to_string(GetLastError());
    return false;
#elif defined(__unix__)
    if (std::rename(src.c_str(), dst.c_str()) != 0) {
        error = "rename failed (" + src + " -> " + dst + ")";
        return false;
    }
    return true;
#else
    error = "atomic file replacement is unsupported on this platform";
    return false;
#endif
}

// Helper: check if file exists and is accessible
bool file_exists(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return in.good();
}

// Helper: query exact byte size with explicit boolean success and stream validation
bool get_file_size(const std::string& path, std::uint64_t& out_size) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        out_size = 0;
        return false;
    }
    std::streampos pos = in.tellg();
    if (pos == std::streampos(-1) || pos < 0) {
        out_size = 0;
        return false;
    }
    out_size = static_cast<std::uint64_t>(pos);
    return true;
}

// Helper: locate the byte position immediately following the last complete newline ('\n').
bool find_last_newline_offset(const std::string& path, std::uint64_t& out_offset) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;

    in.seekg(0, std::ios::end);
    std::streampos total_pos = in.tellg();
    if (total_pos == std::streampos(-1) || total_pos < 0) {
        return false;
    }
    std::uint64_t total = static_cast<std::uint64_t>(total_pos);
    if (total == 0) {
        out_offset = 0;
        return true;
    }

    // Check the very last byte first
    in.seekg(static_cast<std::streamoff>(total - 1));
    char last_ch = 0;
    if (in.get(last_ch) && last_ch == '\n') {
        out_offset = total;
        return true;
    }

    // Scan backwards in 4KB chunks
    std::uint64_t scan_pos = total - 1;
    const std::uint64_t CHUNK = 4096;
    std::vector<char> buf(CHUNK);

    while (scan_pos > 0) {
        std::uint64_t to_read = (scan_pos >= CHUNK) ? CHUNK : scan_pos;
        std::uint64_t start = scan_pos - to_read;
        in.seekg(static_cast<std::streamoff>(start));
        in.read(buf.data(), static_cast<std::streamsize>(to_read));
        std::streamsize bytes_read = in.gcount();
        for (std::streamsize i = bytes_read - 1; i >= 0; --i) {
            if (buf[static_cast<std::size_t>(i)] == '\n') {
                out_offset = start + static_cast<std::uint64_t>(i) + 1;
                return true;
            }
        }
        scan_pos = start;
    }

    out_offset = 0;
    return true;
}

// Helper: normalize and deduplicate tokens within a single record
std::vector<std::string> normalize_and_dedup_terms(const LogRecord& r) {
    std::vector<std::string> terms = tokenize(r.message + " " + r.severity + " " + r.source);
    std::sort(terms.begin(), terms.end());
    terms.erase(std::unique(terms.begin(), terms.end()), terms.end());
    return terms;
}

// RAII shared lock on the log file to coordinate with E1 concurrent appends
class LogSharedLockGuard {
public:
    LogSharedLockGuard(const std::string& path) {
#if defined(_WIN32)
        handle_ = CreateFileA(
            path.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            NULL,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            NULL
        );
        if (handle_ != INVALID_HANDLE_VALUE) {
            OVERLAPPED ov{};
            // Shared lock on entire file, non-blocking to enable bounded exponential retry
            if (LockFileEx(handle_, LOCKFILE_FAIL_IMMEDIATELY, 0, MAXDWORD, MAXDWORD, &ov)) {
                locked_ = true;
            }
        }
#elif defined(__unix__)
        fd_ = ::open(path.c_str(), O_RDONLY);
        if (fd_ >= 0) {
            if (::flock(fd_, LOCK_SH | LOCK_NB) == 0) {
                locked_ = true;
            }
        }
#endif
    }

    ~LogSharedLockGuard() {
#if defined(_WIN32)
        if (locked_ && handle_ != INVALID_HANDLE_VALUE) {
            OVERLAPPED ov{};
            UnlockFileEx(handle_, 0, MAXDWORD, MAXDWORD, &ov);
        }
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
#elif defined(__unix__)
        if (locked_ && fd_ >= 0) {
            ::flock(fd_, LOCK_UN);
        }
        if (fd_ >= 0) {
            ::close(fd_);
        }
#endif
    }

    bool is_locked() const { return locked_; }

private:
#if defined(_WIN32)
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#elif defined(__unix__)
    int fd_ = -1;
#endif
    bool locked_ = false;
};

// RAII cross-process and intra-process lock guard covering update/build transactions
class IndexLockGuard {
public:
    IndexLockGuard(const std::string& index_path, std::string& error)
        : proc_lock_(s_e2_process_mutex)
    {
        const std::string lock_path = get_lock_path(index_path);
#if defined(_WIN32)
        handle_ = CreateFileA(
            lock_path.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            NULL,
            OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            NULL
        );
        if (handle_ == INVALID_HANDLE_VALUE) {
            error = "cannot open or create index lock file: " + lock_path + "; Windows error: " + std::to_string(GetLastError());
            return;
        }
        if (!LockFileEx(handle_, LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &ov_)) {
            error = "cannot acquire exclusive lock on index lock file; Windows error: " + std::to_string(GetLastError());
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
            return;
        }
        locked_ = true;
#elif defined(__unix__)
        fd_ = ::open(lock_path.c_str(), O_RDWR | O_CREAT, 0666);
        if (fd_ < 0) {
            error = "cannot open or create index lock file: " + lock_path;
            return;
        }
        if (::flock(fd_, LOCK_EX) != 0) {
            error = "cannot acquire flock on index lock file";
            ::close(fd_);
            fd_ = -1;
            return;
        }
        locked_ = true;
#else
        (void)index_path; (void)error;
        locked_ = true;
#endif
    }

    ~IndexLockGuard() {
#if defined(_WIN32)
        if (locked_ && handle_ != INVALID_HANDLE_VALUE) {
            UnlockFileEx(handle_, 0, MAXDWORD, MAXDWORD, &ov_);
            CloseHandle(handle_);
        }
#elif defined(__unix__)
        if (locked_ && fd_ >= 0) {
            ::flock(fd_, LOCK_UN);
            ::close(fd_);
        }
#endif
    }

    bool is_locked() const { return locked_; }

private:
    std::unique_lock<std::mutex> proc_lock_;
#if defined(_WIN32)
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    OVERLAPPED ov_{};
#elif defined(__unix__)
    int fd_ = -1;
#endif
    bool locked_ = false;
};

// Write InvertedIndex out to temporary file with OS flush and atomic replacement
bool write_index_file(const std::string& path, const InvertedIndex& idx, std::string& error) {
    const std::string tmp = path + ".tmp";
#if defined(_WIN32)
    HANDLE hFile = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        error = "cannot create temporary index file: " + tmp + "; Windows error: " + std::to_string(GetLastError());
        return false;
    }
    std::string chunk;
    chunk.reserve(65536);
    DWORD last_err = 0;
    for (const auto& kv : idx) {
        for (auto id : kv.second) {
            chunk += kv.first;
            chunk += '\t';
            chunk += std::to_string(id);
            chunk += '\n';
            if (chunk.size() >= 65536) {
                if (!win32_write_all(hFile, chunk.data(), chunk.size(), last_err)) {
                    error = "win32_write_all failed for temporary index; Windows error: " + std::to_string(last_err);
                    CloseHandle(hFile);
                    DeleteFileA(tmp.c_str());
                    return false;
                }
                chunk.clear();
            }
        }
    }
    if (!chunk.empty()) {
        if (!win32_write_all(hFile, chunk.data(), chunk.size(), last_err)) {
            error = "win32_write_all failed for final chunk; Windows error: " + std::to_string(last_err);
            CloseHandle(hFile);
            DeleteFileA(tmp.c_str());
            return false;
        }
    }
    if (!FlushFileBuffers(hFile)) {
        error = "FlushFileBuffers failed for temporary index; Windows error: " + std::to_string(GetLastError());
        CloseHandle(hFile);
        DeleteFileA(tmp.c_str());
        return false;
    }
    CloseHandle(hFile);
#elif defined(__unix__)
    int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        error = "cannot open temporary index file: " + tmp;
        return false;
    }
    std::string chunk;
    chunk.reserve(65536);
    for (const auto& kv : idx) {
        for (auto id : kv.second) {
            chunk += kv.first; chunk += '\t'; chunk += std::to_string(id); chunk += '\n';
            if (chunk.size() >= 65536) {
                if (!posix_write_all(fd, chunk.data(), chunk.size())) {
                    error = "posix_write_all failed for temporary index";
                    ::close(fd); ::unlink(tmp.c_str()); return false;
                }
                chunk.clear();
            }
        }
    }
    if (!chunk.empty()) {
        if (!posix_write_all(fd, chunk.data(), chunk.size())) {
            error = "posix_write_all failed for final chunk";
            ::close(fd); ::unlink(tmp.c_str()); return false;
        }
    }
    if (::fsync(fd) != 0) {
        error = "fsync failed"; ::close(fd); ::unlink(tmp.c_str()); return false;
    }
    ::close(fd);
#else
    error = "durable file writing unsupported on this platform";
    return false;
#endif
    return atomic_replace_file(tmp, path, error);
}

/**
 * Consistency Guarantee and Coordination Protocol:
 * 1. Shared OS Lock (LogSharedLockGuard):
 *    Held continuously from the start of the snapshot validation through log reading,
 *    post-read fingerprint re-verification, temporary index file flush, index atomic replacement,
 *    checksum calculation, and final checkpoint commitment.
 *    Because E1's append_record() acquires an exclusive lock (LockFileEx with LOCKFILE_EXCLUSIVE_LOCK
 *    on Windows, flock LOCK_EX on POSIX), holding LogSharedLockGuard prevents concurrent E1 producers
 *    from appending to or truncating the log file during this entire indexing and commit window.
 * 2. Prefix Fingerprint Validation:
 *    The full-prefix FNV-1a fingerprint calculated at last_nl_offset is verified before and after reading,
 *    ensuring that the in-memory inverted index reflects the exact byte-level content of the log up to
 *    last_nl_offset.
 * 3. Commit Durability:
 *    The index file is written to a temporary file, flushed to disk (FlushFileBuffers / fsync), and
 *    atomically replaced. The checkpoint is then written, flushed, and atomically replaced.
 * 4. Limitations:
 *    - The lock guarantees mutual exclusion against cooperative writers that acquire exclusive locks
 *      (such as E1). External, non-cooperative tools or rogue processes writing to the log without
 *      acquiring exclusive locks are not blocked by shared file locks on some platforms. However, any
 *      such tampering alters the log prefix fingerprint and will be detected during the next update_index
 *      or query validation, triggering a safe full rebuild.
 *    - Uncommitted appends occurring after the shared lock is released will simply be indexed in the next
 *      incremental update cycle.
 */

// Internal full rebuild function (assumes lock is already acquired by caller)
bool build_index_locked(const std::string& log_path, const std::string& index_path, std::string& error) {
    if (!file_exists(log_path)) {
        error = "cannot open or inspect log file: " + log_path;
        return false;
    }

    const int MAX_RETRIES = 5;
    int backoff_ms = 5;
    const int MAX_BACKOFF_MS = 80;

    std::uint64_t last_nl_offset = 0;
    std::uint64_t final_log_fp = 0;
    InvertedIndex idx;
    IndexCheckpoint cp;

    std::unique_ptr<LogSharedLockGuard> held_log_lock;
    bool snapshot_established = false;

    for (int attempt = 0; attempt < MAX_RETRIES; ++attempt) {
        idx.clear();
        cp = IndexCheckpoint{};

        // Coordinate shared access with concurrent E1 writers
        auto log_lock = std::make_unique<LogSharedLockGuard>(log_path);
        if (!log_lock->is_locked()) {
            // Failed to acquire shared lock on log (e.g. exclusive write lock held by E1 or OS busy)
            log_lock.reset();
            if (attempt + 1 < MAX_RETRIES) {
                std::this_thread::sleep_for(std::chrono::milliseconds(backoff_ms));
                backoff_ms = std::min(backoff_ms * 2, MAX_BACKOFF_MS);
                continue;
            } else {
                error = "failed to acquire shared lock on log file after retries: " + log_path;
                return false;
            }
        }

        if (!find_last_newline_offset(log_path, last_nl_offset)) {
            error = "cannot open or inspect log file: " + log_path;
            return false;
        }

        std::uint64_t initial_log_fp = 0;
        if (!compute_log_fingerprint(log_path, last_nl_offset, initial_log_fp, error)) {
            return false;
        }

        cp.log_offset = last_nl_offset;

        if (last_nl_offset > 0) {
            std::ifstream in(log_path, std::ios::binary);
            if (!in) {
                error = "cannot open log file for reading: " + log_path;
                return false;
            }

            std::string line;
            while (in && !in.eof()) {
                std::streampos pos = in.tellg();
                if (pos == std::streampos(-1) || pos < 0 || static_cast<std::uint64_t>(pos) >= last_nl_offset) {
                    break;
                }
                if (!std::getline(in, line)) break;
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty()) continue;

                LogRecord r;
                if (!parse_record(line, r)) continue;

                std::vector<std::string> terms = normalize_and_dedup_terms(r);
                for (const auto& term : terms) {
                    idx[term].insert(r.id);
                }
                cp.indexed_records++;
                cp.last_record_id = r.id;
            }
        }

        // Re-verify log boundary consistency
        if (!compute_log_fingerprint(log_path, last_nl_offset, final_log_fp, error)) {
            error = "log integrity check failed after indexing: " + error;
            return false;
        }

        if (final_log_fp == initial_log_fp) {
            // Snapshot consistency confirmed: transfer shared lock ownership to held_log_lock
            // so the shared lock is held continuously across index write, checksum, and checkpoint save.
            held_log_lock = std::move(log_lock);
            snapshot_established = true;
            break;
        }

        // Mutation detected during read: release lock and retry with bounded exponential backoff
        log_lock.reset();
        std::this_thread::sleep_for(std::chrono::milliseconds(backoff_ms));
        backoff_ms = std::min(backoff_ms * 2, MAX_BACKOFF_MS);
    }

    if (!snapshot_established) {
        error = "failed to establish a consistent log snapshot after multiple attempts (boundary consistency failure)";
        return false;
    }

    if (!write_index_file(index_path, idx, error)) {
        return false;
    }

    if (!get_file_size(index_path, cp.index_size)) {
        error = "cannot verify size of newly written index file";
        return false;
    }

    if (!compute_index_checksum(index_path, cp.index_checksum, error)) {
        return false;
    }

    // Test-only crash injection hook: simulate crash immediately after index replacement
    // but before checkpoint replacement (isolated to test mode only)
    if (s_test_crash_injection_enabled) {
        if (const char* crash_env = std::getenv("LOGSEARCH_CRASH_AFTER_INDEX_WRITE")) {
            if (std::string(crash_env) == "1") {
                std::quick_exit(42);
            }
        }
    }

    cp.log_fingerprint = final_log_fp;
    cp.valid = true;

    const std::string cp_path = get_checkpoint_path(index_path);
    if (!save_checkpoint(cp_path, cp, error)) {
        return false;
    }

    return true;
}

} // anonymous namespace

std::string get_checkpoint_path(const std::string& index_path) {
    return index_path + ".checkpoint";
}

std::string get_lock_path(const std::string& index_path) {
    return index_path + ".lock";
}

bool compute_index_checksum(const std::string& index_path, std::uint64_t& out_checksum, std::string& error) {
    error.clear();
    out_checksum = 0;
    std::ifstream in(index_path, std::ios::binary);
    if (!in) {
        error = "cannot open index file for checksum computation: " + index_path;
        return false;
    }

    in.seekg(0, std::ios::end);
    std::streampos end_pos = in.tellg();
    if (end_pos == std::streampos(-1) || end_pos < 0) {
        error = "cannot determine index file size for checksum: " + index_path;
        return false;
    }
    std::uint64_t total_size = static_cast<std::uint64_t>(end_pos);
    in.seekg(0, std::ios::beg);
    if (!in.good()) {
        error = "cannot seek to beginning of index file: " + index_path;
        return false;
    }

    std::uint64_t hash = FNV_OFFSET_BASIS_64;
    const std::size_t CHUNK_SIZE = 65536;
    std::vector<char> buf(CHUNK_SIZE);
    std::uint64_t total_read = 0;

    while (in && total_read < total_size) {
        std::size_t to_read = static_cast<std::size_t>(std::min<std::uint64_t>(total_size - total_read, CHUNK_SIZE));
        in.read(buf.data(), static_cast<std::streamsize>(to_read));
        std::streamsize bytes_read = in.gcount();
        if (bytes_read <= 0) {
            break;
        }
        hash = fnv1a_update(hash, buf.data(), static_cast<std::size_t>(bytes_read));
        total_read += static_cast<std::uint64_t>(bytes_read);
    }

    if (total_read != total_size) {
        error = "incomplete read while computing index checksum: read " +
                std::to_string(total_read) + " of " + std::to_string(total_size) + " bytes";
        return false;
    }

    out_checksum = hash;
    return true;
}

bool compute_log_fingerprint(const std::string& log_path, std::uint64_t offset, std::uint64_t& out_fingerprint, std::string& error) {
    error.clear();
    out_fingerprint = 0;

    std::ifstream in(log_path, std::ios::binary);
    if (!in) {
        error = "cannot open log file for fingerprint computation: " + log_path;
        return false;
    }

    in.seekg(0, std::ios::end);
    std::streampos end_pos = in.tellg();
    if (end_pos == std::streampos(-1) || end_pos < 0) {
        error = "cannot determine log file size for fingerprint: " + log_path;
        return false;
    }
    if (static_cast<std::uint64_t>(end_pos) < offset) {
        error = "log file size (" + std::to_string(static_cast<std::uint64_t>(end_pos)) +
                ") is smaller than requested fingerprint offset (" + std::to_string(offset) + ")";
        return false;
    }

    // Deterministic empty-prefix fingerprint after file validation
    if (offset == 0) {
        out_fingerprint = 0;
        return true;
    }

    in.seekg(0, std::ios::beg);
    if (!in.good()) {
        error = "cannot seek to beginning of log file: " + log_path;
        return false;
    }

    std::uint64_t hash = FNV_OFFSET_BASIS_64;
    hash = fnv1a_update(hash, reinterpret_cast<const char*>(&offset), sizeof(offset));

    const std::size_t CHUNK_SIZE = 65536;
    std::vector<char> buf(CHUNK_SIZE);
    std::uint64_t remaining = offset;

    while (remaining > 0) {
        std::size_t to_read = static_cast<std::size_t>(std::min<std::uint64_t>(remaining, CHUNK_SIZE));
        in.read(buf.data(), static_cast<std::streamsize>(to_read));
        std::streamsize bytes_read = in.gcount();
        if (bytes_read <= 0) {
            error = "unexpected end of file or read error while computing log fingerprint; read " +
                    std::to_string(offset - remaining) + " of " + std::to_string(offset) + " bytes";
            return false;
        }
        hash = fnv1a_update(hash, buf.data(), static_cast<std::size_t>(bytes_read));
        remaining -= static_cast<std::uint64_t>(bytes_read);
    }

    out_fingerprint = hash;
    return true;
}

bool load_checkpoint(const std::string& path, IndexCheckpoint& cp, std::string& error) {
    cp = IndexCheckpoint{};
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "checkpoint file does not exist or cannot be opened: " + path;
        return false;
    }

    std::string line;
    if (!std::getline(in, line)) {
        error = "empty checkpoint file: " + path;
        return false;
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();

    if (line == "CHECKPOINT_V1") {
        error = "legacy CHECKPOINT_V1 header detected; requires full rebuild to upgrade to CHECKPOINT_V2";
        return false;
    }
    if (line != "CHECKPOINT_V2") {
        error = "invalid checkpoint magic header: '" + line + "'";
        return false;
    }

    std::unordered_set<std::string> seen_keys;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;

        auto eq = line.find('=');
        if (eq == std::string::npos || eq == 0 || eq == line.size() - 1) {
            error = "malformed checkpoint line: '" + line + "'";
            cp = IndexCheckpoint{};
            return false;
        }

        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);

        if (seen_keys.find(key) != seen_keys.end()) {
            error = "duplicate checkpoint key detected: '" + key + "'";
            cp = IndexCheckpoint{};
            return false;
        }
        seen_keys.insert(key);

        std::uint64_t parsed_val = 0;
        if (!parse_uint64_strict(val, parsed_val)) {
            error = "invalid or malformed numeric value for key '" + key + "': '" + val + "'";
            cp = IndexCheckpoint{};
            return false;
        }

        if (key == "log_offset") { cp.log_offset = parsed_val; }
        else if (key == "indexed_records") { cp.indexed_records = parsed_val; }
        else if (key == "last_record_id") { cp.last_record_id = parsed_val; }
        else if (key == "index_size") { cp.index_size = parsed_val; }
        else if (key == "index_checksum") { cp.index_checksum = parsed_val; }
        else if (key == "log_fingerprint") { cp.log_fingerprint = parsed_val; }
        else {
            error = "unknown checkpoint key: '" + key + "'";
            cp = IndexCheckpoint{};
            return false;
        }
    }

    // Ensure all 6 required fields are present
    const std::vector<std::string> required_keys = {
        "log_offset", "indexed_records", "last_record_id",
        "index_size", "index_checksum", "log_fingerprint"
    };
    for (const auto& rk : required_keys) {
        if (seen_keys.find(rk) == seen_keys.end()) {
            error = "checkpoint missing required field: '" + rk + "'";
            cp = IndexCheckpoint{};
            return false;
        }
    }

    cp.valid = true;
    return true;
}

bool save_checkpoint(const std::string& path, const IndexCheckpoint& cp, std::string& error) {
    std::string tmp = path + ".tmp";
    std::string data;
    data.reserve(256);
    data += "CHECKPOINT_V2\n";
    data += "log_offset=" + std::to_string(cp.log_offset) + "\n";
    data += "indexed_records=" + std::to_string(cp.indexed_records) + "\n";
    data += "last_record_id=" + std::to_string(cp.last_record_id) + "\n";
    data += "index_size=" + std::to_string(cp.index_size) + "\n";
    data += "index_checksum=" + std::to_string(cp.index_checksum) + "\n";
    data += "log_fingerprint=" + std::to_string(cp.log_fingerprint) + "\n";

#if defined(_WIN32)
    HANDLE hFile = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        error = "cannot create temporary checkpoint file: " + tmp + "; Windows error: " + std::to_string(GetLastError());
        return false;
    }
    DWORD last_err = 0;
    if (!win32_write_all(hFile, data.data(), data.size(), last_err)) {
        error = "win32_write_all failed for temporary checkpoint; Windows error: " + std::to_string(last_err);
        CloseHandle(hFile);
        DeleteFileA(tmp.c_str());
        return false;
    }
    if (!FlushFileBuffers(hFile)) {
        error = "FlushFileBuffers failed for temporary checkpoint; Windows error: " + std::to_string(GetLastError());
        CloseHandle(hFile);
        DeleteFileA(tmp.c_str());
        return false;
    }
    CloseHandle(hFile);
#elif defined(__unix__)
    int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        error = "cannot create temporary checkpoint file: " + tmp;
        return false;
    }
    if (!posix_write_all(fd, data.data(), data.size())) {
        error = "posix_write_all failed for temporary checkpoint";
        ::close(fd); ::unlink(tmp.c_str()); return false;
    }
    if (::fsync(fd) != 0) {
        error = "fsync failed for temporary checkpoint";
        ::close(fd); ::unlink(tmp.c_str()); return false;
    }
    ::close(fd);
#else
    error = "durable checkpoint writing unsupported on this platform";
    return false;
#endif
    return atomic_replace_file(tmp, path, error);
}

bool build_index(const std::string& log_path, const std::string& index_path, std::string& error) {
    IndexLockGuard lock(index_path, error);
    if (!lock.is_locked()) {
        return false;
    }
    return build_index_locked(log_path, index_path, error);
}

bool update_index(const std::string& log_path, const std::string& index_path, std::string& error) {
    IndexLockGuard lock(index_path, error);
    if (!lock.is_locked()) {
        return false;
    }

    const std::string cp_path = get_checkpoint_path(index_path);

    // If index or checkpoint does not exist, fall back to clean full rebuild
    if (!file_exists(index_path) || !file_exists(cp_path)) {
        return build_index_locked(log_path, index_path, error);
    }

    IndexCheckpoint cp;
    std::string cp_err;
    if (!load_checkpoint(cp_path, cp, cp_err) || !cp.valid) {
        return build_index_locked(log_path, index_path, error);
    }

    // Verify index file size consistency
    std::uint64_t actual_index_size = 0;
    if (!get_file_size(index_path, actual_index_size) || actual_index_size != cp.index_size) {
        return build_index_locked(log_path, index_path, error);
    }

    // Verify index content integrity via FNV-1a checksum
    std::uint64_t actual_checksum = 0;
    std::string chk_err;
    if (!compute_index_checksum(index_path, actual_checksum, chk_err) || actual_checksum != cp.index_checksum) {
        return build_index_locked(log_path, index_path, error);
    }

    // Preserve original checkpoint state before entering retry loop
    const IndexCheckpoint original_cp = cp;

    const int MAX_RETRIES = 5;
    int backoff_ms = 5;
    const int MAX_BACKOFF_MS = 80;

    bool snapshot_established = false;
    std::uint64_t last_nl_offset = 0;
    std::uint64_t final_new_fp = 0;
    InvertedIndex idx;
    std::unique_ptr<LogSharedLockGuard> held_log_lock;

    for (int attempt = 0; attempt < MAX_RETRIES; ++attempt) {
        // At the beginning of every retry attempt, restore cp and reset idx
        cp = original_cp;
        idx.clear();

        auto log_lock = std::make_unique<LogSharedLockGuard>(log_path);
        if (!log_lock->is_locked()) {
            // Failed to acquire shared lock (exclusive write lock held or OS busy)
            log_lock.reset();
            if (attempt + 1 < MAX_RETRIES) {
                std::this_thread::sleep_for(std::chrono::milliseconds(backoff_ms));
                backoff_ms = std::min(backoff_ms * 2, MAX_BACKOFF_MS);
                continue;
            } else {
                error = "failed to acquire shared lock on log file after retries: " + log_path;
                return false;
            }
        }

        // Under shared lock: verify log file size against checkpoint offset
        std::uint64_t actual_log_size = 0;
        if (!get_file_size(log_path, actual_log_size) || actual_log_size < cp.log_offset) {
            return build_index_locked(log_path, index_path, error);
        }

        // Under shared lock: verify log content identity via complete log-prefix fingerprint
        std::uint64_t actual_log_fp = 0;
        std::string fp_err;
        if (!compute_log_fingerprint(log_path, cp.log_offset, actual_log_fp, fp_err) || actual_log_fp != cp.log_fingerprint) {
            return build_index_locked(log_path, index_path, error);
        }

        if (!find_last_newline_offset(log_path, last_nl_offset)) {
            error = "cannot inspect log file: " + log_path;
            return false;
        }

        if (last_nl_offset < cp.log_offset) {
            // Log was truncated: fall back to full rebuild
            return build_index_locked(log_path, index_path, error);
        }

        if (last_nl_offset == cp.log_offset) {
            // No newly appended complete records to index
            return true;
        }

        std::uint64_t initial_new_fp = 0;
        if (!compute_log_fingerprint(log_path, last_nl_offset, initial_new_fp, fp_err)) {
            return build_index_locked(log_path, index_path, error);
        }

        if (!load_index(index_path, idx, error)) {
            return build_index_locked(log_path, index_path, error);
        }

        std::ifstream in(log_path, std::ios::binary);
        if (!in) {
            error = "cannot open log file for incremental read: " + log_path;
            return false;
        }

        in.seekg(static_cast<std::streamoff>(cp.log_offset));
        std::string line;

        while (in && !in.eof()) {
            std::streampos pos = in.tellg();
            if (pos == std::streampos(-1) || pos < 0 || static_cast<std::uint64_t>(pos) >= last_nl_offset) {
                break;
            }
            if (!std::getline(in, line)) break;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;

            LogRecord r;
            if (!parse_record(line, r)) continue;

            std::vector<std::string> terms = normalize_and_dedup_terms(r);
            for (const auto& term : terms) {
                idx[term].insert(r.id);
            }
            cp.indexed_records++;
            cp.last_record_id = r.id;
        }

        // Re-verify log boundary consistency
        if (!compute_log_fingerprint(log_path, last_nl_offset, final_new_fp, fp_err)) {
            return build_index_locked(log_path, index_path, error);
        }

        if (s_test_simulate_snapshot_retry > 0) {
            --s_test_simulate_snapshot_retry;
            final_new_fp ^= 0xDEADBEEF; // Inject mismatch to test retry accounting
        }

        if (final_new_fp == initial_new_fp) {
            // Snapshot consistency confirmed: transfer lock ownership to held_log_lock
            // to hold the shared lock across index write, checksum, and checkpoint save.
            held_log_lock = std::move(log_lock);
            snapshot_established = true;
            break;
        }

        // Mutation detected during read: release lock and retry with bounded exponential backoff
        log_lock.reset();
        std::this_thread::sleep_for(std::chrono::milliseconds(backoff_ms));
        backoff_ms = std::min(backoff_ms * 2, MAX_BACKOFF_MS);
    }

    if (!snapshot_established) {
        return build_index_locked(log_path, index_path, error);
    }

    cp.log_offset = last_nl_offset;

    if (!write_index_file(index_path, idx, error)) {
        return false;
    }

    if (!get_file_size(index_path, cp.index_size)) {
        error = "cannot verify size of updated index file";
        return false;
    }

    if (!compute_index_checksum(index_path, cp.index_checksum, error)) {
        return false;
    }

    // Test-only crash injection hook: simulate crash immediately after index replacement
    // but before checkpoint replacement (isolated to test mode only)
    if (s_test_crash_injection_enabled) {
        if (const char* crash_env = std::getenv("LOGSEARCH_CRASH_AFTER_INDEX_WRITE")) {
            if (std::string(crash_env) == "1") {
                std::quick_exit(42);
            }
        }
    }

    cp.log_fingerprint = final_new_fp;
    cp.valid = true;

    if (!save_checkpoint(cp_path, cp, error)) {
        return false;
    }

    return true;
}

bool load_index(const std::string& path, InvertedIndex& index, std::string& error) {
    // Note: Retains merge behavior so callers can optionally pre-populate or merge indices
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot open index file: " + path;
        return false;
    }

    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;

        auto tab_pos = line.find('\t');
        if (tab_pos == std::string::npos || tab_pos == 0) continue;

        std::string term = line.substr(0, tab_pos);
        std::string id_str = line.substr(tab_pos + 1);

        std::uint64_t id = 0;
        if (!parse_uint64_strict(id_str, id)) {
            // Strictly reject malformed, negative, or overflow IDs
            continue;
        }

        index[term].insert(id);
    }

    return true;
}

bool poll_and_update(const std::string& log_path, const std::string& index_path, int timeout_ms, std::string& error) {
    int wait_time = (timeout_ms < 0) ? 500 : timeout_ms;
#if defined(_WIN32)
    HANDLE hEvent = CreateEventA(NULL, FALSE, FALSE, "Local\\LogSearch_NewRecords_Event");
    if (hEvent) {
        WaitForSingleObject(hEvent, static_cast<DWORD>(wait_time));
        CloseHandle(hEvent);
    } else {
        Sleep(static_cast<DWORD>(wait_time));
    }
#elif defined(__unix__)
    ::usleep(static_cast<useconds_t>(wait_time * 1000));
#else
    (void)wait_time;
#endif
    return update_index(log_path, index_path, error);
}

void set_test_crash_injection_enabled(bool enabled) {
    s_test_crash_injection_enabled = enabled;
}

void set_test_simulate_snapshot_retry(int fail_count) {
    s_test_simulate_snapshot_retry = fail_count;
}

} // namespace ls
