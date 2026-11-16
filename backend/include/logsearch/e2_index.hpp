#pragma once
#include <map>
#include <set>
#include <string>
#include <cstdint>

namespace ls {

// Public inverted index type preserving strict E3 and E5 compatibility
using InvertedIndex = std::map<std::string, std::set<unsigned long long>>;

// Checkpoint state tracking persistent incremental indexing progress (Version 2)
struct IndexCheckpoint {
    std::uint64_t log_offset = 0;
    std::uint64_t indexed_records = 0;
    std::uint64_t last_record_id = 0;
    std::uint64_t index_size = 0;
    std::uint64_t index_checksum = 0;
    std::uint64_t log_fingerprint = 0;
    bool valid = false;
};

// Full rebuild: processes log_path from byte 0 to last valid newline, writes index and checkpoint atomically
bool build_index(const std::string& log_path, const std::string& index_path, std::string& error);

// Incremental update: processes only newly appended complete records from checkpoint offset
// Reconciles consistency, avoids duplicate postings, and falls back to build_index on corrupt/missing state
bool update_index(const std::string& log_path, const std::string& index_path, std::string& error);

// Loads the persistent index from index_path into memory (retains merge behavior for callers)
bool load_index(const std::string& index_path, InvertedIndex& index, std::string& error);

// Checkpoint and lock utilities
std::string get_checkpoint_path(const std::string& index_path);
std::string get_lock_path(const std::string& index_path);
bool load_checkpoint(const std::string& checkpoint_path, IndexCheckpoint& cp, std::string& error);
bool save_checkpoint(const std::string& checkpoint_path, const IndexCheckpoint& cp, std::string& error);

// Non-cryptographic checksum / fingerprint functions (FNV-1a 64-bit) with explicit status propagation
bool compute_index_checksum(const std::string& index_path, std::uint64_t& out_checksum, std::string& error);
bool compute_log_fingerprint(const std::string& log_path, std::uint64_t offset, std::uint64_t& out_fingerprint, std::string& error);

// Wait for E1 Named Event or timeout and trigger incremental index update
bool poll_and_update(const std::string& log_path, const std::string& index_path, int timeout_ms, std::string& error);

// Test-only crash injection control (isolated to test execution; disabled by default)
void set_test_crash_injection_enabled(bool enabled);

// Test-only snapshot retry simulation control (isolated to test execution; disabled by default)
void set_test_simulate_snapshot_retry(int fail_count);

} // namespace ls
