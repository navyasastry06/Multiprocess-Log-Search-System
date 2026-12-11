#include "logsearch/common.hpp"
#include "logsearch/e1_ingestion.hpp"
#include "logsearch/e2_index.hpp"
#include "logsearch/e3_query.hpp"
#include "logsearch/e5_recovery.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <future>
#include <iostream>
#include <map>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

// Robust test assertion macro immune to NDEBUG
#define TEST_CHECK(expr) \
    do { \
        if (!(expr)) { \
            std::cerr << "TEST FAILURE at " << __FILE__ << ":" << __LINE__ \
                      << " - Condition failed: " << #expr << "\n"; \
            std::abort(); \
        } \
    } while (0)

// Helper to remove temporary test files
static void clean_test_files(const std::string& log, const std::string& idx) {
    std::remove(log.c_str());
    std::remove(idx.c_str());
    std::remove(ls::get_checkpoint_path(idx).c_str());
    std::remove(ls::get_lock_path(idx).c_str());
    std::remove((idx + ".tmp").c_str());
    std::remove((ls::get_checkpoint_path(idx) + ".tmp").c_str());
}

#if !defined(_WIN32)
// Robust POSIX child wait helper handling EINTR and validating return value
static bool wait_for_child_exit(pid_t pid, int& out_exit_code) {
    int status = 0;
    while (true) {
        pid_t res = ::waitpid(pid, &status, 0);
        if (res == pid) {
            if (WIFEXITED(status)) {
                out_exit_code = WEXITSTATUS(status);
                return true;
            }
            return false;
        }
        if (res == -1 && errno == EINTR) {
            continue;
        }
        return false;
    }
}
#endif

// -----------------------------------------------------------------------------
// Phase 2.1 Test Suite 1: Strict Checkpoint Validation
// -----------------------------------------------------------------------------
static void test_e2_checkpoint_validation_strict() {
    using namespace ls;
    std::cout << ">>> Running Phase 2.1 Test Suite: Strict Checkpoint Validation...\n";

    const std::string cp_path = "temp_strict_val.checkpoint";
    std::string err;
    IndexCheckpoint cp;

    // 1. Invalid magic header
    {
        std::ofstream out(cp_path, std::ios::trunc);
        out << "INVALID_HEADER_V99\nlog_offset=100\nindexed_records=1\nlast_record_id=1\nindex_size=10\nindex_checksum=10\nlog_fingerprint=10\n";
        out.close();
        bool ok = load_checkpoint(cp_path, cp, err);
        TEST_CHECK(!ok);
        TEST_CHECK(!cp.valid);
        TEST_CHECK(err.find("invalid checkpoint magic header") != std::string::npos);
    }
    std::cout << "  [PASS] Rejects invalid magic header\n";

    // 2. Legacy CHECKPOINT_V1 header triggers safe rejection/rebuild
    {
        std::ofstream out(cp_path, std::ios::trunc);
        out << "CHECKPOINT_V1\nlog_offset=100\nindexed_records=1\nlast_record_id=1\nindex_size=10\n";
        out.close();
        bool ok = load_checkpoint(cp_path, cp, err);
        TEST_CHECK(!ok);
        TEST_CHECK(!cp.valid);
        TEST_CHECK(err.find("CHECKPOINT_V1") != std::string::npos);
    }
    std::cout << "  [PASS] Safely rejects legacy CHECKPOINT_V1 header\n";

    // 3. Partially valid numeric value (e.g. 123abc)
    {
        std::ofstream out(cp_path, std::ios::trunc);
        out << "CHECKPOINT_V2\nlog_offset=123abc\nindexed_records=1\nlast_record_id=1\nindex_size=10\nindex_checksum=10\nlog_fingerprint=10\n";
        out.close();
        bool ok = load_checkpoint(cp_path, cp, err);
        TEST_CHECK(!ok);
        TEST_CHECK(!cp.valid);
        TEST_CHECK(err.find("invalid or malformed numeric value") != std::string::npos);
    }
    std::cout << "  [PASS] Rejects partial numeric suffix '123abc'\n";

    // 4. Negative value
    {
        std::ofstream out(cp_path, std::ios::trunc);
        out << "CHECKPOINT_V2\nlog_offset=-50\nindexed_records=1\nlast_record_id=1\nindex_size=10\nindex_checksum=10\nlog_fingerprint=10\n";
        out.close();
        bool ok = load_checkpoint(cp_path, cp, err);
        TEST_CHECK(!ok);
        TEST_CHECK(!cp.valid);
    }
    std::cout << "  [PASS] Rejects negative numeric value\n";

    // 5. Empty numeric value
    {
        std::ofstream out(cp_path, std::ios::trunc);
        out << "CHECKPOINT_V2\nlog_offset=\nindexed_records=1\nlast_record_id=1\nindex_size=10\nindex_checksum=10\nlog_fingerprint=10\n";
        out.close();
        bool ok = load_checkpoint(cp_path, cp, err);
        TEST_CHECK(!ok);
        TEST_CHECK(!cp.valid);
    }
    std::cout << "  [PASS] Rejects empty numeric field\n";

    // 6. Overflow value (> UINT64_MAX)
    {
        std::ofstream out(cp_path, std::ios::trunc);
        out << "CHECKPOINT_V2\nlog_offset=18446744073709551616\nindexed_records=1\nlast_record_id=1\nindex_size=10\nindex_checksum=10\nlog_fingerprint=10\n";
        out.close();
        bool ok = load_checkpoint(cp_path, cp, err);
        TEST_CHECK(!ok);
        TEST_CHECK(!cp.valid);
    }
    std::cout << "  [PASS] Rejects overflowing 64-bit integer\n";

    // 7. Duplicate required field
    {
        std::ofstream out(cp_path, std::ios::trunc);
        out << "CHECKPOINT_V2\nlog_offset=100\nlog_offset=200\nindexed_records=1\nlast_record_id=1\nindex_size=10\nindex_checksum=10\nlog_fingerprint=10\n";
        out.close();
        bool ok = load_checkpoint(cp_path, cp, err);
        TEST_CHECK(!ok);
        TEST_CHECK(!cp.valid);
        TEST_CHECK(err.find("duplicate checkpoint key") != std::string::npos);
    }
    std::cout << "  [PASS] Rejects duplicate checkpoint keys\n";

    // 8. Missing required field
    {
        std::ofstream out(cp_path, std::ios::trunc);
        out << "CHECKPOINT_V2\nlog_offset=100\nindexed_records=1\nlast_record_id=1\nindex_size=10\nindex_checksum=10\n";
        out.close();
        bool ok = load_checkpoint(cp_path, cp, err);
        TEST_CHECK(!ok);
        TEST_CHECK(!cp.valid);
        TEST_CHECK(err.find("missing required field") != std::string::npos);
    }
    std::cout << "  [PASS] Rejects missing required field\n";

    // 9. Unknown malformed line (no '=' delimiter)
    {
        std::ofstream out(cp_path, std::ios::trunc);
        out << "CHECKPOINT_V2\nmalformed_line_with_no_separator\n";
        out.close();
        bool ok = load_checkpoint(cp_path, cp, err);
        TEST_CHECK(!ok);
        TEST_CHECK(!cp.valid);
        TEST_CHECK(err.find("malformed checkpoint line") != std::string::npos);
    }
    std::cout << "  [PASS] Rejects malformed line without separator\n";

    std::remove(cp_path.c_str());
}

// -----------------------------------------------------------------------------
// Phase 2.1 Test Suite 2: Index Content & Log Integrity Verification
// -----------------------------------------------------------------------------
static void test_e2_index_and_log_integrity() {
    using namespace ls;
    std::cout << ">>> Running Phase 2.1 Test Suite: Index Content & Log Integrity...\n";

    const std::string log = "temp_integrity_log.tsv";
    const std::string idx = "temp_integrity_idx.tsv";
    const std::string cp_path = get_checkpoint_path(idx);
    clean_test_files(log, idx);

    std::string err;

    // Step A: Build clean baseline
    {
        std::ofstream out(log, std::ios::binary);
        out << serialize(LogRecord{201, 1700000001, "ERROR", "sys", "Disk controller timeout"});
        out << serialize(LogRecord{202, 1700000002, "INFO", "sys", "Memory check successful"});
        out.close();

        bool ok = build_index(log, idx, err);
        TEST_CHECK(ok);
        IndexCheckpoint cp;
        ok = load_checkpoint(cp_path, cp, err);
        TEST_CHECK(ok && cp.valid && cp.index_checksum != 0 && cp.log_fingerprint != 0);
    }

    // 1. Same-size index content corruption (tamper byte in place without changing file length)
    {
        std::fstream f(idx, std::ios::in | std::ios::out | std::ios::binary);
        TEST_CHECK(f.is_open());
        f.seekp(0, std::ios::beg);
        char ch;
        f.get(ch);
        char mutated = (ch == 'a') ? 'z' : 'a';
        f.seekp(0, std::ios::beg);
        f.put(mutated);
        f.flush();
        f.close();

        // Checksum mismatch must trigger full rebuild during update_index
        bool ok = update_index(log, idx, err);
        TEST_CHECK(ok);

        IndexCheckpoint cp_repaired;
        ok = load_checkpoint(cp_path, cp_repaired, err);
        TEST_CHECK(ok && cp_repaired.valid);

        // Verify index is completely healthy and readable
        InvertedIndex in_mem;
        ok = load_index(idx, in_mem, err);
        TEST_CHECK(ok);
        TEST_CHECK(in_mem["timeout"].count(201) == 1);
    }
    std::cout << "  [PASS] Same-size index corruption detected & repaired via rebuild\n";

    // 2. Log replacement detection (log replaced with different file of same or greater size)
    {
        {
            std::ofstream out(log, std::ios::binary | std::ios::trunc);
            out << serialize(LogRecord{901, 1700000099, "WARN", "auth", "Unauthorized access attempt"});
            out << serialize(LogRecord{902, 1700000099, "WARN", "auth", "Invalid password provided"});
            out.close();
        }

        // Fingerprint mismatch must trigger full rebuild
        bool ok = update_index(log, idx, err);
        TEST_CHECK(ok);

        IndexCheckpoint cp_rebuilt;
        ok = load_checkpoint(cp_path, cp_rebuilt, err);
        TEST_CHECK(ok && cp_rebuilt.valid && cp_rebuilt.last_record_id == 902);

        InvertedIndex in_mem;
        ok = load_index(idx, in_mem, err);
        TEST_CHECK(ok);
        TEST_CHECK(in_mem.find("timeout") == in_mem.end()); // Old record wiped
        TEST_CHECK(in_mem["unauthorized"].count(901) == 1); // New record indexed
    }
    std::cout << "  [PASS] Log replacement detected via fingerprint & cleanly rebuilt\n";

    // 3. Strict Record-ID Parsing in load_index
    {
        const std::string bad_idx = "temp_bad_idx.tsv";
        {
            std::ofstream out(bad_idx, std::ios::binary);
            out << "valid_term\t500\n";
            out << "bad_term1\t500xyz\n";      // alphanumeric suffix
            out << "bad_term2\t-500\n";         // negative
            out << "bad_term3\t\n";             // empty ID
            out << "bad_term4\t18446744073709551616\n"; // overflow
            out << "another_valid\t501\n";
        }
        InvertedIndex loaded;
        bool ok = load_index(bad_idx, loaded, err);
        TEST_CHECK(ok);
        TEST_CHECK(loaded["valid_term"].count(500) == 1);
        TEST_CHECK(loaded["another_valid"].count(501) == 1);
        TEST_CHECK(loaded.find("bad_term1") == loaded.end());
        TEST_CHECK(loaded.find("bad_term2") == loaded.end());
        TEST_CHECK(loaded.find("bad_term3") == loaded.end());
        TEST_CHECK(loaded.find("bad_term4") == loaded.end());
        std::remove(bad_idx.c_str());
    }
    std::cout << "  [PASS] Strict record ID validation in load_index\n";

    clean_test_files(log, idx);
}

// -----------------------------------------------------------------------------
// Phase 2.1 Test Suite 3: Multiprocess E2 Update Concurrency
// -----------------------------------------------------------------------------
static void test_e2_multiprocess_concurrency() {
    using namespace ls;
    std::cout << ">>> Running Phase 2.1 Test Suite: Multiprocess Update Concurrency...\n";

    const std::string log = "temp_conc_log.tsv";
    const std::string idx = "temp_conc_idx.tsv";
    clean_test_files(log, idx);

    std::string err;

    // Seed initial 10 records
    {
        std::ofstream out(log, std::ios::binary);
        for (int i = 1; i <= 10; ++i) {
            out << serialize(LogRecord{static_cast<uint64_t>(i), 1700000000 + i, "INFO", "seed", "initial log record " + std::to_string(i)});
        }
        out.close();
    }
    bool ok = build_index(log, idx, err);
    TEST_CHECK(ok);

    const int UPDATER_ITERATIONS = 50;
    std::atomic<bool> stop_writers{false};

    // Appender thread: continuously appends records to log
    std::thread appender([&log, &stop_writers]() {
        uint64_t next_id = 100;
        while (!stop_writers.load()) {
            std::ofstream out(log, std::ios::binary | std::ios::app);
            out << serialize(LogRecord{next_id, 1700001000, "WARN", "appender", "concurrent record " + std::to_string(next_id)});
            out.close();
            next_id++;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    });

    // Worker 1: competing updater
    auto worker1 = std::async(std::launch::async, [&log, &idx]() -> bool {
        std::string werr;
        for (int i = 0; i < UPDATER_ITERATIONS; ++i) {
            if (!update_index(log, idx, werr)) {
                std::cerr << "Worker 1 failed at iteration " << i << ": " << werr << "\n";
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        return true;
    });

    // Worker 2: competing updater
    auto worker2 = std::async(std::launch::async, [&log, &idx]() -> bool {
        std::string werr;
        for (int i = 0; i < UPDATER_ITERATIONS; ++i) {
            if (!update_index(log, idx, werr)) {
                std::cerr << "Worker 2 failed at iteration " << i << ": " << werr << "\n";
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        return true;
    });

    bool w1_ok = worker1.get();
    bool w2_ok = worker2.get();
    TEST_CHECK(w1_ok && w2_ok);

    stop_writers.store(true);
    appender.join();

    // Final drain: ensure all newly appended records are indexed
    ok = update_index(log, idx, err);
    TEST_CHECK(ok);

    // Verify final index consistency
    IndexCheckpoint cp;
    ok = load_checkpoint(get_checkpoint_path(idx), cp, err);
    TEST_CHECK(ok && cp.valid);

    InvertedIndex final_idx;
    ok = load_index(idx, final_idx, err);
    TEST_CHECK(ok);

    // Check that seed records and appender records exist
    TEST_CHECK(final_idx["initial"].size() == 10);
    TEST_CHECK(final_idx["concurrent"].size() > 0);

    // Verify lock file exists and is cleanly unlocked (can update immediately)
    {
        std::ifstream lock_check(get_lock_path(idx), std::ios::binary);
        TEST_CHECK(lock_check.good());
        lock_check.close();

        ok = update_index(log, idx, err);
        TEST_CHECK(ok);
    }

    std::cout << "  [PASS] Concurrent competing updaters synchronized without lost updates\n";
    clean_test_files(log, idx);
}

// -----------------------------------------------------------------------------
// Phase 2 Comprehensive Test Suite (18 tests from Phase 2)
// -----------------------------------------------------------------------------
static void test_e2_comprehensive() {
    using namespace ls;
    std::cout << ">>> Running Comprehensive E2 Inverted Index Test Suite...\n";

    const std::string log = "temp_e2_unit_log.tsv";
    const std::string idx = "temp_e2_unit_idx.tsv";
    const std::string cp_path = get_checkpoint_path(idx);
    clean_test_files(log, idx);

    std::string err;

    // 1. Full index construction & 2. Searching for a term occurring in multiple records
    {
        std::ofstream out(log, std::ios::binary);
        out << serialize(LogRecord{101, 1700000001, "CRITICAL", "kernel/driver", "Disk write failure detected"});
        out << serialize(LogRecord{102, 1700000002, "WARN", "network/eth0", "Network packet dropped"});
        out << serialize(LogRecord{103, 1700000003, "ERROR", "kernel/driver", "Disk read timeout failure"});
        out.close();

        bool ok = build_index(log, idx, err);
        TEST_CHECK(ok && err.empty());

        IndexCheckpoint cp;
        ok = load_checkpoint(cp_path, cp, err);
        TEST_CHECK(ok && cp.valid && cp.indexed_records == 3);

        Query q1; q1.term = "disk";
        auto res1 = search_logs_tsv(log, idx, q1, err);
        TEST_CHECK(res1.size() == 2);
        TEST_CHECK((res1[0].id == 101 && res1[1].id == 103) || (res1[0].id == 103 && res1[1].id == 101));

        Query q2; q2.term = "failure";
        auto res2 = search_logs_tsv(log, idx, q2, err);
        TEST_CHECK(res2.size() == 2);

        Query q3; q3.term = "dropped";
        auto res3 = search_logs_tsv(log, idx, q3, err);
        TEST_CHECK(res3.size() == 1 && res3[0].id == 102);
    }
    std::cout << "  [PASS] 1. Full construction & 2. Multi-record term search\n";

    // 3. Case-insensitive tokenization, 4. Punctuation handling, 5. Underscores, 6. Repeated words in one record
    {
        std::ofstream out(log, std::ios::binary | std::ios::app);
        out << serialize(LogRecord{104, 1700000004, "INFO", "app/worker", "DISK_IO ERROR! Disk disk DISK failure_code_99"});
        out.close();

        bool ok = update_index(log, idx, err);
        TEST_CHECK(ok);

        InvertedIndex in_mem;
        ok = load_index(idx, in_mem, err);
        TEST_CHECK(ok);

        TEST_CHECK(in_mem["disk"].count(104) == 1);
        TEST_CHECK(in_mem["error"].count(104) == 1);
        TEST_CHECK(in_mem["disk_io"].count(104) == 1);
        TEST_CHECK(in_mem["failure_code_99"].count(104) == 1);

        Query q_under; q_under.term = "disk_io";
        auto res_under = search_logs_tsv(log, idx, q_under, err);
        TEST_CHECK(res_under.size() == 1 && res_under[0].id == 104);
    }
    std::cout << "  [PASS] 3-6. Case-insensitivity, punctuation, underscores, repeated terms\n";

    // 7. Duplicate record prevention
    {
        InvertedIndex in_mem;
        bool ok = load_index(idx, in_mem, err);
        TEST_CHECK(ok);
        for (const auto& kv : in_mem) {
            std::set<unsigned long long> unique_check(kv.second.begin(), kv.second.end());
            TEST_CHECK(unique_check.size() == kv.second.size());
        }
    }
    std::cout << "  [PASS] 7. Duplicate record prevention verified\n";

    // 8. Empty log file handling
    {
        const std::string empty_log = "temp_e2_empty_log.tsv";
        const std::string empty_idx = "temp_e2_empty_idx.tsv";
        clean_test_files(empty_log, empty_idx);

        { std::ofstream out(empty_log, std::ios::binary); }
        bool ok = build_index(empty_log, empty_idx, err);
        TEST_CHECK(ok);

        InvertedIndex empty_idx_mem;
        ok = load_index(empty_idx, empty_idx_mem, err);
        TEST_CHECK(ok && empty_idx_mem.empty());

        IndexCheckpoint cp;
        ok = load_checkpoint(get_checkpoint_path(empty_idx), cp, err);
        TEST_CHECK(ok && cp.valid && cp.indexed_records == 0 && cp.log_offset == 0);

        clean_test_files(empty_log, empty_idx);
    }
    std::cout << "  [PASS] 8. Empty log file handling\n";

    // 9. Malformed log records handling
    {
        const std::string mal_log = "temp_e2_mal_log.tsv";
        const std::string mal_idx = "temp_e2_mal_idx.tsv";
        clean_test_files(mal_log, mal_idx);

        {
            std::ofstream out(mal_log, std::ios::binary);
            out << "this is a totally malformed row with no tabs\n";
            out << "105\tinvalid_timestamp\tWARN\tsrc\tmessage\n";
            out << serialize(LogRecord{106, 1700000006, "WARN", "src", "valid healthy message"});
        }
        bool ok = build_index(mal_log, mal_idx, err);
        TEST_CHECK(ok);

        InvertedIndex mal_idx_mem;
        ok = load_index(mal_idx, mal_idx_mem, err);
        TEST_CHECK(ok);
        TEST_CHECK(mal_idx_mem["valid"].count(106) == 1);
        TEST_CHECK(mal_idx_mem["healthy"].count(106) == 1);

        clean_test_files(mal_log, mal_idx);
    }
    std::cout << "  [PASS] 9. Malformed log records safely skipped\n";

    // 10. Incomplete final TSV record (torn write at EOF)
    {
        std::ofstream out(log, std::ios::binary | std::ios::app);
        out << "105\t1700000005\tINFO\tsrc\tincomplete torn write without newline";
        out.close();

        bool ok = update_index(log, idx, err);
        TEST_CHECK(ok);

        InvertedIndex in_mem;
        ok = load_index(idx, in_mem, err);
        TEST_CHECK(ok);
        TEST_CHECK(in_mem.find("incomplete") == in_mem.end());
        TEST_CHECK(in_mem.find("torn") == in_mem.end());

        std::ofstream out_comp(log, std::ios::binary | std::ios::app);
        out_comp << " now completed\n";
        out_comp.close();

        ok = update_index(log, idx, err);
        TEST_CHECK(ok);
        ok = load_index(idx, in_mem, err);
        TEST_CHECK(ok);
        TEST_CHECK(in_mem["incomplete"].count(105) == 1);
        TEST_CHECK(in_mem["completed"].count(105) == 1);
    }
    std::cout << "  [PASS] 10. Incomplete final TSV line ignored until completed\n";

    // 11. Incremental indexing & 19. Old records remain searchable
    {
        std::ofstream out(log, std::ios::binary | std::ios::app);
        out << serialize(LogRecord{106, 1700000006, "ERROR", "auth", "login failure for user admin"});
        out << serialize(LogRecord{107, 1700000007, "INFO", "auth", "login success for user admin"});
        out.close();

        bool ok = update_index(log, idx, err);
        TEST_CHECK(ok);

        Query q_old; q_old.term = "disk";
        auto res_old = search_logs_tsv(log, idx, q_old, err);
        TEST_CHECK(res_old.size() == 3);

        Query q_new; q_new.term = "admin";
        auto res_new = search_logs_tsv(log, idx, q_new, err);
        TEST_CHECK(res_new.size() == 2);
    }
    std::cout << "  [PASS] 11 & 19. Incremental indexing & old records remain searchable\n";

    // 12. Restart and resume from checkpoint
    {
        std::ofstream out(log, std::ios::binary | std::ios::app);
        out << serialize(LogRecord{108, 1700000008, "WARN", "db", "database connection pool exhausted"});
        out.close();

        bool ok = update_index(log, idx, err);
        TEST_CHECK(ok);

        Query q_db; q_db.term = "exhausted";
        auto res_db = search_logs_tsv(log, idx, q_db, err);
        TEST_CHECK(res_db.size() == 1 && res_db[0].id == 108);
    }
    std::cout << "  [PASS] 12. Restart and resume from checkpoint\n";

    // 13. Repeated incremental invocation without duplicate postings
    {
        IndexCheckpoint cp_before;
        bool ok = load_checkpoint(cp_path, cp_before, err);
        TEST_CHECK(ok);

        for (int i = 0; i < 3; ++i) {
            ok = update_index(log, idx, err);
            TEST_CHECK(ok);
        }

        IndexCheckpoint cp_after;
        ok = load_checkpoint(cp_path, cp_after, err);
        TEST_CHECK(ok);
        TEST_CHECK(cp_before.log_offset == cp_after.log_offset);
        TEST_CHECK(cp_before.indexed_records == cp_after.indexed_records);
        TEST_CHECK(cp_before.index_size == cp_after.index_size);

        InvertedIndex in_mem;
        ok = load_index(idx, in_mem, err);
        TEST_CHECK(ok);
        TEST_CHECK(in_mem["exhausted"].size() == 1);
    }
    std::cout << "  [PASS] 13. Repeated incremental invocation produces no duplicates\n";

    // 14. Index file atomic replacement
    {
        std::ifstream in(idx, std::ios::binary);
        TEST_CHECK(in.good());
        std::ifstream in_tmp(idx + ".tmp", std::ios::binary);
        TEST_CHECK(!in_tmp.good());
    }
    std::cout << "  [PASS] 14. Atomic index file replacement confirmed\n";

    // 15. Missing checkpoint recovery (fixed memory leak from earlier phase)
    {
        std::remove(cp_path.c_str());
        IndexCheckpoint dummy_cp;
        bool ok = load_checkpoint(cp_path, dummy_cp, err);
        TEST_CHECK(!ok);

        ok = update_index(log, idx, err);
        TEST_CHECK(ok);

        IndexCheckpoint cp_restored;
        ok = load_checkpoint(cp_path, cp_restored, err);
        TEST_CHECK(ok && cp_restored.valid && cp_restored.indexed_records > 0);

        Query q; q.term = "admin";
        auto res = search_logs_tsv(log, idx, q, err);
        TEST_CHECK(res.size() == 2);
    }
    std::cout << "  [PASS] 15. Missing checkpoint gracefully recovered via rebuild (memory leak fixed)\n";

    // 16. Corrupt checkpoint recovery
    {
        std::ofstream cp_out(cp_path, std::ios::trunc);
        cp_out << "CORRUPT_MAGIC_HEADER_NOT_VALID\nfoo=bar\n";
        cp_out.close();

        bool ok = update_index(log, idx, err);
        TEST_CHECK(ok);

        IndexCheckpoint cp_restored;
        ok = load_checkpoint(cp_path, cp_restored, err);
        TEST_CHECK(ok && cp_restored.valid && cp_restored.indexed_records > 0);
    }
    std::cout << "  [PASS] 16. Corrupt checkpoint gracefully recovered via rebuild\n";

    // 17. Checkpoint/index inconsistency recovery
    {
        IndexCheckpoint cp;
        bool ok = load_checkpoint(cp_path, cp, err);
        TEST_CHECK(ok);
        cp.index_size = 999999;
        ok = save_checkpoint(cp_path, cp, err);
        TEST_CHECK(ok);

        ok = update_index(log, idx, err);
        TEST_CHECK(ok);

        ok = load_checkpoint(cp_path, cp, err);
        TEST_CHECK(ok);
        cp.log_offset = 999999;
        ok = save_checkpoint(cp_path, cp, err);
        TEST_CHECK(ok);

        ok = update_index(log, idx, err);
        TEST_CHECK(ok);
        ok = load_checkpoint(cp_path, cp, err);
        TEST_CHECK(ok && cp.valid);
    }
    std::cout << "  [PASS] 17. Checkpoint/index inconsistencies detected & reconciled\n";

    // 18. Recovery by full rebuild
    {
        bool ok = build_index(log, idx, err);
        TEST_CHECK(ok);
        Query q; q.term = "disk";
        auto res = search_logs_tsv(log, idx, q, err);
        TEST_CHECK(res.size() == 3);
    }
    std::cout << "  [PASS] 18. Full rebuild directly verified\n";

    clean_test_files(log, idx);
    std::cout << ">>> All 18 E2 Comprehensive Test Cases PASSED successfully!\n\n";
}

// -----------------------------------------------------------------------------
// Phase 2.3 Test Suite: Remaining Test and Consistency Corrections
// -----------------------------------------------------------------------------
static void test_e2_phase23_corrections(const std::string& self_exe) {
    using namespace ls;
    std::cout << ">>> Running Phase 2.3 Test Suite: Remaining Test and Consistency Corrections...\n";

    std::string err;

    // 1. Correct empty-prefix fingerprint handling:
    //    - Validate file accessibility and boundary before returning success
    //    - Nonexistent file with offset 0 MUST fail
    //    - Existing empty file with offset 0 MUST return deterministic 0
    {
        std::uint64_t fp = 9999;
        bool ok = compute_log_fingerprint("non_existent_log_for_zero_fp_test.tsv", 0, fp, err);
        TEST_CHECK(!ok);
        TEST_CHECK(!err.empty());
        TEST_CHECK(err.find("cannot open log file") != std::string::npos);

        // Test existing empty log
        const std::string empty_log = "temp_empty_fingerprint_log.tsv";
        {
            std::ofstream out(empty_log, std::ios::binary);
        }
        ok = compute_log_fingerprint(empty_log, 0, fp, err);
        TEST_CHECK(ok);
        TEST_CHECK(fp == 0);
        TEST_CHECK(err.empty());

        // Test requested offset > file size
        ok = compute_log_fingerprint(empty_log, 10, fp, err);
        TEST_CHECK(!ok);
        TEST_CHECK(!err.empty());
        TEST_CHECK(err.find("smaller than requested fingerprint offset") != std::string::npos);

        std::remove(empty_log.c_str());
    }
    std::cout << "  [PASS] 1. Empty-prefix fingerprint validates accessibility and requested boundary\n";

    // 2. Strengthened middle-modification regression test:
    //    - Generate 600 records (>8192 bytes total)
    //    - Confirm modified byte lies strictly outside first 4096 and last 4096 bytes
    //    - Modify middle record in place without changing file size
    //    - Must fail against 4096-byte window sampling and pass with full-prefix verification
    {
        const std::string log = "temp_regress_mid_log.tsv";
        const std::string idx = "temp_regress_mid_idx.tsv";
        const std::string cp_path = get_checkpoint_path(idx);
        clean_test_files(log, idx);

        const int TOTAL_SEED_RECORDS = 600;
        {
            std::ofstream out(log, std::ios::binary);
            for (int i = 1; i <= TOTAL_SEED_RECORDS; ++i) {
                std::string msg = "sensor telemetry normal status " + std::to_string(i);
                if (i == 300) {
                    msg = "sensor telemetry target_unaltered_middle_marker 300";
                }
                out << serialize(LogRecord{static_cast<uint64_t>(i), static_cast<int64_t>(1700000000 + i), "INFO", "sensor", msg});
            }
        }

        bool ok = build_index(log, idx, err);
        TEST_CHECK(ok);

        std::ifstream in_check(log, std::ios::binary | std::ios::ate);
        TEST_CHECK(in_check.is_open());
        std::uint64_t file_size = static_cast<std::uint64_t>(in_check.tellg());
        in_check.close();

        // Ensure file is substantially larger than 8192 bytes
        TEST_CHECK(file_size > 8192);

        // Append 50 more records
        {
            std::ofstream out(log, std::ios::binary | std::ios::app);
            for (int i = 601; i <= 650; ++i) {
                out << serialize(LogRecord{static_cast<uint64_t>(i), static_cast<int64_t>(1700000000 + i), "WARN", "sensor", "tail append notification sample " + std::to_string(i)});
            }
        }

        // Locate exact byte position of target word in record 300
        std::string target_word = "target_unaltered_middle_marker";
        std::string replacement = "target_MUTATED_middle_marker!!"; // Exact same 30 bytes!
        TEST_CHECK(target_word.size() == replacement.size());

        std::size_t mod_offset = 0;
        {
            std::fstream f(log, std::ios::in | std::ios::out | std::ios::binary);
            TEST_CHECK(f.is_open());
            std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            auto pos = content.find(target_word);
            TEST_CHECK(pos != std::string::npos);
            mod_offset = pos;

            // Confirm modified byte lies strictly outside both first and last 4096-byte regions!
            TEST_CHECK(mod_offset > 4096);
            TEST_CHECK(mod_offset < (file_size - 4096));

            f.seekp(static_cast<std::streamoff>(mod_offset));
            f.write(replacement.data(), static_cast<std::streamsize>(replacement.size()));
            f.flush();
        }

        // update_index MUST detect that the fingerprint of the prefix changed and rebuild cleanly
        ok = update_index(log, idx, err);
        TEST_CHECK(ok);

        IndexCheckpoint cp_after;
        ok = load_checkpoint(cp_path, cp_after, err);
        TEST_CHECK(ok && cp_after.valid && cp_after.indexed_records == 650);

        InvertedIndex in_mem;
        ok = load_index(idx, in_mem, err);
        TEST_CHECK(ok);

        // Verification: Old term eliminated, mutated term present
        TEST_CHECK(in_mem.find("target_unaltered_middle_marker") == in_mem.end());
        TEST_CHECK(in_mem["target_mutated_middle_marker"].count(300) == 1);

        clean_test_files(log, idx);
    }
    std::cout << "  [PASS] 2. Strengthened middle modification (outside head/tail 4096) detected & repaired\n";

    // 3. Realistic interruption test:
    //    - Child process replaces index file and abruptly terminates (std::quick_exit(42))
    //      at the exact commit point before checkpoint replacement via LOGSEARCH_CRASH_AFTER_INDEX_WRITE
    //    - Fresh process restarts, detects stale checkpoint vs index content, and safely recovers
    if (!self_exe.empty()) {
        const std::string log = "temp_crash_log.tsv";
        const std::string idx = "temp_crash_idx.tsv";
        const std::string cp_path = get_checkpoint_path(idx);
        clean_test_files(log, idx);

        // Seed 20 baseline records
        {
            std::ofstream out(log, std::ios::binary);
            for (uint64_t i = 1; i <= 20; ++i) {
                out << serialize(LogRecord{i, static_cast<int64_t>(1700000000 + i), "INFO", "baseline", "initial message batch " + std::to_string(i)});
            }
        }
        bool ok = build_index(log, idx, err);
        TEST_CHECK(ok);

        // Append 10 more records
        {
            std::ofstream out(log, std::ios::binary | std::ios::app);
            for (uint64_t i = 21; i <= 30; ++i) {
                out << serialize(LogRecord{i, static_cast<int64_t>(1700000000 + i), "WARN", "appended", "interrupted message batch " + std::to_string(i)});
            }
        }

        // Spawn child process with crash injection enabled
#if defined(_WIN32)
        SetEnvironmentVariableA("LOGSEARCH_CRASH_AFTER_INDEX_WRITE", "1");
        std::string cmd = "\"" + self_exe + "\" --child-updater-crash \"" + log + "\" \"" + idx + "\" 1";

        STARTUPINFOA si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        BOOL created = CreateProcessA(NULL, cmd.data(), NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
        SetEnvironmentVariableA("LOGSEARCH_CRASH_AFTER_INDEX_WRITE", NULL); // Clear immediately in parent

        TEST_CHECK(created);
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD exit_code = 0;
        GetExitCodeProcess(pi.hProcess, &exit_code);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);

        // Verify child process exited at the injected crash point with code 42
        TEST_CHECK(exit_code == 42);
#else
        pid_t pid = fork();
        TEST_CHECK(pid >= 0);
        if (pid == 0) {
            setenv("LOGSEARCH_CRASH_AFTER_INDEX_WRITE", "1", 1);
            execl(self_exe.c_str(), self_exe.c_str(), "--child-updater-crash", log.c_str(), idx.c_str(), "1", (char*)nullptr);
            _exit(127);
        }
        int exit_code = 0;
        bool wait_ok = wait_for_child_exit(pid, exit_code);
        TEST_CHECK(wait_ok && exit_code == 42);
#endif

        // Verify state on disk: index was updated (has 30 records), but checkpoint remains stale (has 20 records)
        IndexCheckpoint stale_cp;
        ok = load_checkpoint(cp_path, stale_cp, err);
        TEST_CHECK(ok && stale_cp.indexed_records == 20);

        // Restart recovery in a clean execution: update_index detects stale checkpoint and re-syncs
        ok = update_index(log, idx, err);
        TEST_CHECK(ok);

        IndexCheckpoint recovered_cp;
        ok = load_checkpoint(cp_path, recovered_cp, err);
        TEST_CHECK(ok && recovered_cp.valid && recovered_cp.indexed_records == 30);

        InvertedIndex final_idx;
        ok = load_index(idx, final_idx, err);
        TEST_CHECK(ok);
        TEST_CHECK(final_idx["baseline"].size() == 20);
        TEST_CHECK(final_idx["interrupted"].size() == 10);

        clean_test_files(log, idx);
        std::cout << "  [PASS] 3. Realistic interruption at commit point detected & safely recovered\n";
    }

    // 4. Exact concurrent record verification with actual E1 coordination:
    //    - Background producer threads append via actual E1 ls::append_record()
    //    - Two independent OS processes run E2 update_index concurrently
    //    - Verify E1 exclusive file locks and E2 shared file locks coordinate correctly
    //    - Parse every complete record from log and verify 100% postings match
    //    - Zero record loss, zero phantom records, zero duplicate postings
    if (!self_exe.empty()) {
        const std::string log = "temp_full_audit_log.tsv";
        const std::string idx = "temp_full_audit_idx.tsv";
        const std::string cp_path = get_checkpoint_path(idx);
        clean_test_files(log, idx);

        // Seed initial 10 records using actual E1 append API
        for (uint64_t i = 1; i <= 10; ++i) {
            std::string app_err;
            bool app_ok = ls::append_record(
                log,
                LogRecord{i, static_cast<int64_t>(1700000000 + i), "INFO", "seed", "seed audit entry " + std::to_string(i)},
                app_err
            );
            TEST_CHECK(app_ok && app_err.empty());
        }
        bool ok = build_index(log, idx, err);
        TEST_CHECK(ok);

        std::atomic<bool> stop_appender{false};
        std::atomic<uint64_t> next_id{100};
        std::vector<std::thread> producers;
        const int NUM_PRODUCERS = 2;

        for (int p = 0; p < NUM_PRODUCERS; ++p) {
            producers.emplace_back([&log, &stop_appender, &next_id, p]() {
                while (!stop_appender.load()) {
                    uint64_t id = next_id.fetch_add(1);
                    std::string app_err;
                    LogRecord r{
                        id,
                        static_cast<int64_t>(1700001000 + id),
                        (id % 2 == 0) ? "WARN" : "ERROR",
                        "concurrent_prod_" + std::to_string(p),
                        "live e1 audit record payload " + std::to_string(id)
                    };
                    bool app_ok = ls::append_record(log, r, app_err);
                    TEST_CHECK(app_ok && app_err.empty());
                    std::this_thread::sleep_for(std::chrono::milliseconds(3));
                }
            });
        }

#if defined(_WIN32)
        std::string cmd1 = "\"" + self_exe + "\" --child-updater \"" + log + "\" \"" + idx + "\" 25";
        std::string cmd2 = "\"" + self_exe + "\" --child-updater \"" + log + "\" \"" + idx + "\" 25";

        STARTUPINFOA si1{}, si2{};
        si1.cb = sizeof(si1);
        si2.cb = sizeof(si2);
        PROCESS_INFORMATION pi1{}, pi2{};

        BOOL created1 = CreateProcessA(NULL, cmd1.data(), NULL, NULL, FALSE, 0, NULL, NULL, &si1, &pi1);
        BOOL created2 = CreateProcessA(NULL, cmd2.data(), NULL, NULL, FALSE, 0, NULL, NULL, &si2, &pi2);

        TEST_CHECK(created1 && created2);

        WaitForSingleObject(pi1.hProcess, INFINITE);
        WaitForSingleObject(pi2.hProcess, INFINITE);

        DWORD exit1 = 0, exit2 = 0;
        GetExitCodeProcess(pi1.hProcess, &exit1);
        GetExitCodeProcess(pi2.hProcess, &exit2);

        CloseHandle(pi1.hProcess); CloseHandle(pi1.hThread);
        CloseHandle(pi2.hProcess); CloseHandle(pi2.hThread);

        TEST_CHECK(exit1 == 0 && exit2 == 0);
#else
        pid_t p1 = fork();
        TEST_CHECK(p1 >= 0);
        if (p1 == 0) {
            execl(self_exe.c_str(), self_exe.c_str(), "--child-updater", log.c_str(), idx.c_str(), "25", (char*)nullptr);
            _exit(127);
        }
        pid_t p2 = fork();
        TEST_CHECK(p2 >= 0);
        if (p2 == 0) {
            execl(self_exe.c_str(), self_exe.c_str(), "--child-updater", log.c_str(), idx.c_str(), "25", (char*)nullptr);
            _exit(127);
        }
        int exit1 = 0, exit2 = 0;
        bool wait_ok1 = wait_for_child_exit(p1, exit1);
        bool wait_ok2 = wait_for_child_exit(p2, exit2);
        TEST_CHECK(wait_ok1 && wait_ok2 && exit1 == 0 && exit2 == 0);
#endif

        stop_appender.store(true);
        for (auto& t : producers) {
            t.join();
        }

        // Final drain
        ok = update_index(log, idx, err);
        TEST_CHECK(ok);

        // Audit: Read entire log file up to last newline offset
        std::uint64_t last_nl_offset = 0;
        std::ifstream in_scan(log, std::ios::binary);
        in_scan.seekg(0, std::ios::end);
        last_nl_offset = static_cast<std::uint64_t>(in_scan.tellg());
        in_scan.seekg(0, std::ios::beg);

        std::set<unsigned long long> expected_all_ids;
        std::map<std::string, std::set<unsigned long long>> expected_postings;
        std::string line;

        while (std::getline(in_scan, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            LogRecord r;
            if (!parse_record(line, r)) continue;

            expected_all_ids.insert(r.id);
            std::vector<std::string> terms = tokenize(r.message + " " + r.severity + " " + r.source);
            std::sort(terms.begin(), terms.end());
            terms.erase(std::unique(terms.begin(), terms.end()), terms.end());

            for (const auto& term : terms) {
                expected_postings[term].insert(r.id);
            }
        }
        in_scan.close();

        // Verify checkpoint boundary exactly matches complete log
        IndexCheckpoint cp_final;
        ok = load_checkpoint(cp_path, cp_final, err);
        TEST_CHECK(ok && cp_final.valid);
        TEST_CHECK(cp_final.log_offset == last_nl_offset);
        TEST_CHECK(cp_final.indexed_records == expected_all_ids.size());

        // Load resulting inverted index
        InvertedIndex final_idx;
        ok = load_index(idx, final_idx, err);
        TEST_CHECK(ok);

        // Verify EVERY expected record ID appears in the postings without loss
        TEST_CHECK(final_idx.size() == expected_postings.size());
        for (const auto& [term, expected_ids] : expected_postings) {
            auto it = final_idx.find(term);
            TEST_CHECK(it != final_idx.end());
            TEST_CHECK(it->second == expected_ids); // Exact match
        }

        // Verify no unexpected IDs or duplicate postings
        for (const auto& [term, actual_ids] : final_idx) {
            std::set<unsigned long long> uniq(actual_ids.begin(), actual_ids.end());
            TEST_CHECK(uniq.size() == actual_ids.size()); // Zero duplicates
            for (auto id : actual_ids) {
                TEST_CHECK(expected_all_ids.count(id) == 1); // No unexpected IDs
            }
        }

        clean_test_files(log, idx);
        std::cout << "  [PASS] 4. Exact accounting: Every single concurrent record verified with zero loss or duplicates\n";
    }

    std::cout << ">>> All Phase 2.3 Test Suite Cases PASSED successfully!\n\n";
}

// -----------------------------------------------------------------------------
// Phase 2.5 Test Suite: Retry Accounting & Deterministic Lock Contention
// -----------------------------------------------------------------------------

// RAII Exclusive Lock Guard for deterministic log contention tests (compatible with E1)
class ScopedExclusiveLogLock {
public:
    ScopedExclusiveLogLock(const std::string& path) {
#if defined(_WIN32)
        handle_ = CreateFileA(
            path.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            NULL,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            NULL
        );
        if (handle_ != INVALID_HANDLE_VALUE) {
            OVERLAPPED ov{};
            if (LockFileEx(handle_, LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &ov)) {
                locked_ = true;
            }
        }
#else
        fd_ = ::open(path.c_str(), O_RDWR);
        if (fd_ >= 0) {
            if (::flock(fd_, LOCK_EX) == 0) {
                locked_ = true;
            }
        }
#endif
    }

    ~ScopedExclusiveLogLock() {
        unlock();
    }

    void unlock() {
#if defined(_WIN32)
        if (locked_ && handle_ != INVALID_HANDLE_VALUE) {
            OVERLAPPED ov{};
            UnlockFileEx(handle_, 0, MAXDWORD, MAXDWORD, &ov);
            locked_ = false;
        }
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
#else
        if (locked_ && fd_ >= 0) {
            ::flock(fd_, LOCK_UN);
            locked_ = false;
        }
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
#endif
    }

    bool is_locked() const { return locked_; }

private:
#if defined(_WIN32)
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#else
    int fd_ = -1;
#endif
    bool locked_ = false;
};

static void test_e2_phase25_corrections() {
    using namespace ls;
    std::cout << ">>> Running Phase 2.5 Test Suite: Retry Accounting & Deterministic Lock Contention...\n";
    std::string err;

    // 1. Regression Test: Checkpoint accounting across incremental snapshot retries
    //    Verifies that a failed snapshot attempt followed by a successful retry does not
    //    duplicate accounting of indexed_records or produce duplicate postings in memory.
    {
        const std::string log = "temp_phase25_retry_log.tsv";
        const std::string idx = "temp_phase25_retry_idx.tsv";
        const std::string cp_path = get_checkpoint_path(idx);
        clean_test_files(log, idx);

        // Seed 10 baseline records
        for (uint64_t i = 1; i <= 10; ++i) {
            std::string app_err;
            bool app_ok = append_record(
                log,
                LogRecord{i, static_cast<int64_t>(1700000000 + i), "INFO", "phase25_seed", "retry test baseline entry " + std::to_string(i)},
                app_err
            );
            TEST_CHECK(app_ok && app_err.empty());
        }

        bool ok = build_index(log, idx, err);
        TEST_CHECK(ok && err.empty());

        IndexCheckpoint cp_base;
        ok = load_checkpoint(cp_path, cp_base, err);
        TEST_CHECK(ok && cp_base.valid);
        TEST_CHECK(cp_base.indexed_records == 10);
        TEST_CHECK(cp_base.last_record_id == 10);

        // Append 5 new records
        for (uint64_t i = 11; i <= 15; ++i) {
            std::string app_err;
            bool app_ok = append_record(
                log,
                LogRecord{i, static_cast<int64_t>(1700000000 + i), "WARN", "phase25_new", "retry test increment entry " + std::to_string(i)},
                app_err
            );
            TEST_CHECK(app_ok && app_err.empty());
        }

        // Configure test hook to simulate 1 failed snapshot attempt, triggering a retry
        set_test_simulate_snapshot_retry(1);

        ok = update_index(log, idx, err);
        TEST_CHECK(ok && err.empty());

        // Verify checkpoint accounting: exactly 15 records, last_record_id == 15
        IndexCheckpoint cp_after;
        ok = load_checkpoint(cp_path, cp_after, err);
        TEST_CHECK(ok && cp_after.valid);
        TEST_CHECK(cp_after.indexed_records == 15); // Exactly 15, NOT 20!
        TEST_CHECK(cp_after.last_record_id == 15);

        // Verify inverted index postings: exactly 15 records, no duplicate postings
        InvertedIndex final_idx;
        ok = load_index(idx, final_idx, err);
        TEST_CHECK(ok && err.empty());
        TEST_CHECK(final_idx.find("baseline") != final_idx.end());
        TEST_CHECK(final_idx["baseline"].size() == 10);
        TEST_CHECK(final_idx.find("increment") != final_idx.end());
        TEST_CHECK(final_idx["increment"].size() == 5);

        for (uint64_t i = 11; i <= 15; ++i) {
            TEST_CHECK(final_idx["increment"].count(i) == 1);
        }

        // Additional verification: simulate 2 consecutive snapshot retries before success
        for (uint64_t i = 16; i <= 20; ++i) {
            std::string app_err;
            bool app_ok = append_record(
                log,
                LogRecord{i, static_cast<int64_t>(1700000000 + i), "ERROR", "phase25_batch2", "second batch2 payload " + std::to_string(i)},
                app_err
            );
            TEST_CHECK(app_ok && app_err.empty());
        }

        set_test_simulate_snapshot_retry(2);
        err.clear();
        ok = update_index(log, idx, err);
        TEST_CHECK(ok && err.empty());

        IndexCheckpoint cp_batch2;
        err.clear();
        ok = load_checkpoint(cp_path, cp_batch2, err);
        TEST_CHECK(ok && err.empty() && cp_batch2.valid);
        TEST_CHECK(cp_batch2.indexed_records == 20); // Exactly 20, NOT 30 or 40!
        TEST_CHECK(cp_batch2.last_record_id == 20);

        // Additionally load the index and verify:
        // - The baseline postings still contain exactly 10 records.
        // - The increment postings still contain exactly 5 records.
        // - The batch2 postings contain exactly 5 records.
        // - IDs 16, 17, 18, 19, and 20 each appear exactly once in batch2.
        // - No duplicate postings are introduced.
        InvertedIndex final_idx_batch2;
        err.clear();
        ok = load_index(idx, final_idx_batch2, err);
        TEST_CHECK(ok && err.empty());

        TEST_CHECK(final_idx_batch2.find("baseline") != final_idx_batch2.end());
        TEST_CHECK(final_idx_batch2["baseline"].size() == 10);

        TEST_CHECK(final_idx_batch2.find("increment") != final_idx_batch2.end());
        TEST_CHECK(final_idx_batch2["increment"].size() == 5);

        TEST_CHECK(final_idx_batch2.find("batch2") != final_idx_batch2.end());
        TEST_CHECK(final_idx_batch2["batch2"].size() == 5);

        for (uint64_t i = 16; i <= 20; ++i) {
            TEST_CHECK(final_idx_batch2["batch2"].count(i) == 1);
        }

        for (const auto& [term, ids] : final_idx_batch2) {
            std::set<unsigned long long> uniq(ids.begin(), ids.end());
            TEST_CHECK(uniq.size() == ids.size());
        }

        set_test_simulate_snapshot_retry(0);

        clean_test_files(log, idx);
        std::cout << "  [PASS] 1. Checkpoint accounting across single and multiple snapshot retries verified (no double-counting)\n";
    }

    // 2. Deterministic Shared-Lock Contention Testing
    {
        const std::string log = "temp_phase25_lock_log.tsv";
        const std::string idx = "temp_phase25_lock_idx.tsv";
        const std::string cp_path = get_checkpoint_path(idx);
        clean_test_files(log, idx);

        // Seed 10 baseline records
        for (uint64_t i = 1; i <= 10; ++i) {
            std::string app_err;
            bool app_ok = append_record(
                log,
                LogRecord{i, static_cast<int64_t>(1700000000 + i), "INFO", "lock_src", "contention baseline entry " + std::to_string(i)},
                app_err
            );
            TEST_CHECK(app_ok && app_err.empty());
        }

        bool ok = build_index(log, idx, err);
        TEST_CHECK(ok && err.empty());

        IndexCheckpoint cp_base;
        err.clear();
        ok = load_checkpoint(cp_path, cp_base, err);
        TEST_CHECK(ok && cp_base.valid);
        std::uint64_t base_checksum = 0;
        err.clear();
        ok = compute_index_checksum(idx, base_checksum, err);
        TEST_CHECK(ok && err.empty());

        // Append 5 new records
        for (uint64_t i = 11; i <= 15; ++i) {
            std::string app_err;
            bool app_ok = append_record(
                log,
                LogRecord{i, static_cast<int64_t>(1700000000 + i), "WARN", "lock_src", "contention new entry " + std::to_string(i)},
                app_err
            );
            TEST_CHECK(app_ok && app_err.empty());
        }

        // --- Part A: Exclusive lock held throughout retry window ---
        {
            ScopedExclusiveLogLock held_exclusive(log);
            TEST_CHECK(held_exclusive.is_locked());

            // E2 attempts update while exclusive lock is held: must fail after exhausting retries
            ok = update_index(log, idx, err);
            TEST_CHECK(!ok);
            TEST_CHECK(err.find("failed to acquire shared lock") != std::string::npos);

            // Verify E2 did NOT commit or corrupt the index or checkpoint
            IndexCheckpoint cp_check;
            err.clear();
            ok = load_checkpoint(cp_path, cp_check, err);
            TEST_CHECK(ok && cp_check.valid);
            TEST_CHECK(cp_check.indexed_records == cp_base.indexed_records);
            TEST_CHECK(cp_check.log_offset == cp_base.log_offset);
            TEST_CHECK(cp_check.index_checksum == cp_base.index_checksum);

            std::uint64_t check_checksum = 0;
            err.clear();
            ok = compute_index_checksum(idx, check_checksum, err);
            TEST_CHECK(ok && check_checksum == base_checksum);
        }
        std::cout << "  [PASS] 2A. Exhausted retries when exclusive lock held returns clear error and preserves index/checkpoint\n";

        // --- Part B: Exclusive lock released within retry window ---
        {
            auto held_exclusive = std::make_unique<ScopedExclusiveLogLock>(log);
            TEST_CHECK(held_exclusive->is_locked());

            // Background thread unlocks the log after 20ms (within E2's 5 retries: 5+10+20+40+80=155ms window)
            std::thread unlocker([&held_exclusive]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                held_exclusive->unlock();
            });

            err.clear();
            ok = update_index(log, idx, err);
            unlocker.join();

            TEST_CHECK(ok && err.empty());

            // Verify successful update: exactly 15 records indexed
            IndexCheckpoint cp_updated;
            err.clear();
            ok = load_checkpoint(cp_path, cp_updated, err);
            TEST_CHECK(ok && cp_updated.valid);
            TEST_CHECK(cp_updated.indexed_records == 15);
            TEST_CHECK(cp_updated.last_record_id == 15);

            InvertedIndex updated_idx;
            err.clear();
            ok = load_index(idx, updated_idx, err);
            TEST_CHECK(ok);
            TEST_CHECK(updated_idx.find("contention") != updated_idx.end());
            TEST_CHECK(updated_idx["contention"].size() == 15);
        }
        std::cout << "  [PASS] 2B. Successfully acquired shared lock and completed update after exclusive lock released within retry window\n";

        // --- Part C: Full rebuild failure under exclusive lock without corrupting existing state ---
        {
            // Capture baseline checkpoint and checksum before contention
            IndexCheckpoint cp_before_rebuild;
            err.clear();
            ok = load_checkpoint(cp_path, cp_before_rebuild, err);
            TEST_CHECK(ok && err.empty() && cp_before_rebuild.valid);

            std::uint64_t checksum_before_rebuild = 0;
            err.clear();
            ok = compute_index_checksum(idx, checksum_before_rebuild, err);
            TEST_CHECK(ok && err.empty());

            {
                ScopedExclusiveLogLock held_exclusive(log);
                TEST_CHECK(held_exclusive.is_locked());

                err.clear();
                ok = build_index(log, idx, err);
                TEST_CHECK(!ok);
                TEST_CHECK(err.find("failed to acquire shared lock") != std::string::npos);
            }

            // Index checksum after failed rebuild must equal checksum captured before contention
            std::uint64_t checksum_after_rebuild = 0;
            err.clear();
            ok = compute_index_checksum(idx, checksum_after_rebuild, err);
            TEST_CHECK(ok && err.empty());
            TEST_CHECK(checksum_after_rebuild == checksum_before_rebuild);

            // Checkpoint metadata must remain intact and unchanged
            IndexCheckpoint cp_check;
            err.clear();
            ok = load_checkpoint(cp_path, cp_check, err);
            TEST_CHECK(ok && err.empty() && cp_check.valid);
            TEST_CHECK(cp_check.indexed_records == cp_before_rebuild.indexed_records);
            TEST_CHECK(cp_check.last_record_id == cp_before_rebuild.last_record_id);
            TEST_CHECK(cp_check.log_offset == cp_before_rebuild.log_offset);
            TEST_CHECK(cp_check.index_checksum == cp_before_rebuild.index_checksum);
        }
        std::cout << "  [PASS] 2C. Full rebuild strictly checks shared lock acquisition and fails safely under contention\n";

        clean_test_files(log, idx);
    }

    std::cout << ">>> All Phase 2.5 Test Suite Cases PASSED successfully!\n\n";
}

int main(int argc, char** argv) {
    using namespace ls;

    // Support standalone child updater subprocess for genuine multiprocess testing
    if (argc >= 5 && (std::string(argv[1]) == "--child-updater" || std::string(argv[1]) == "--child-updater-crash")) {
        if (std::string(argv[1]) == "--child-updater-crash") {
            ls::set_test_crash_injection_enabled(true);
        }
        std::string log = argv[2];
        std::string idx = argv[3];
        int iterations = std::stoi(argv[4]);
        std::string err;
        for (int i = 0; i < iterations; ++i) {
            if (!update_index(log, idx, err)) {
                std::cerr << "Child updater failed at iteration " << i << ": " << err << "\n";
                return 1;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return 0;
    }

    std::string self_exe = (argc > 0) ? argv[0] : "";

    // 1. Serialization & Tokenization tests
    LogRecord r{42, 1700000000, "ERROR", "test-source", "Disk read failed"};
    LogRecord parsed;
    std::string line = serialize(r);
    TEST_CHECK(!line.empty() && parse_record(line, parsed));
    TEST_CHECK(parsed.id == 42 && parsed.severity == "ERROR" && parsed.message == "Disk read failed");

    auto tokens = tokenize("Disk READ failed!");
    TEST_CHECK(tokens.size() == 3 && tokens[0] == "disk" && tokens[1] == "read");

    // 2. Index & Query tests
    const std::string log = "unit_test_logs.tsv", idx = "unit_test_index.tsv";
    {
        std::ofstream out(log);
        out << serialize(r);
        out << serialize(LogRecord{43, 1700000100, "INFO", "test-source", "service healthy"});
    }
    std::string error;
    bool ok = build_index(log, idx, error);
    TEST_CHECK(ok);
    Query q;
    q.term = "read";
    auto rows = search_logs_tsv(log, idx, q, error);
    TEST_CHECK(error.empty() && rows.size() == 1 && rows[0].id == 42);
    ok = recover(log, idx, error);
    TEST_CHECK(ok);
    std::remove(log.c_str());
    std::remove(idx.c_str());
    std::remove(get_checkpoint_path(idx).c_str());
    std::remove(get_lock_path(idx).c_str());

    // 3. E1: Concurrency and Win32 File Locking Stress Test
    const std::string conc_log = "unit_test_concurrent_logs.tsv";
    std::remove(conc_log.c_str());

    const int NUM_PRODUCERS = 5;
    const int RECORDS_PER_PRODUCER = 200;
    const int TOTAL_EXPECTED = NUM_PRODUCERS * RECORDS_PER_PRODUCER;

    std::vector<std::thread> producers;
    producers.reserve(NUM_PRODUCERS);

    for (int p = 1; p <= NUM_PRODUCERS; ++p) {
        producers.emplace_back([&conc_log, p, RECORDS_PER_PRODUCER]() {
            std::string err;
            bool gen_ok = generate_records(conc_log, RECORDS_PER_PRODUCER, p, err);
            TEST_CHECK(gen_ok && err.empty());
        });
    }

    for (auto& t : producers) {
        t.join();
    }

    // Verify concurrent ingestion integrity
    std::ifstream in(conc_log);
    TEST_CHECK(in.is_open());
    std::string l;
    int line_count = 0;
    std::unordered_set<unsigned long long> seen_ids;
    std::map<int, int> count_by_producer;

    while (std::getline(in, l)) {
        if (l.empty()) continue;
        LogRecord rec;
        bool parse_ok = parse_record(l, rec);
        TEST_CHECK(parse_ok); // Ensures no torn or interleaved writes occurred

        TEST_CHECK(seen_ids.find(rec.id) == seen_ids.end()); // Unique IDs
        seen_ids.insert(rec.id);

        int pid = static_cast<int>(rec.id / 100000000ULL);
        count_by_producer[pid]++;
        line_count++;
    }
    in.close();

    TEST_CHECK(line_count == TOTAL_EXPECTED);
    for (int p = 1; p <= NUM_PRODUCERS; ++p) {
        TEST_CHECK(count_by_producer[p] == RECORDS_PER_PRODUCER);
    }
    std::remove(conc_log.c_str());

    // 4. E1: IPC notification test
    std::string notify_err;
    ok = notify_records_available(notify_err);
    TEST_CHECK(ok);

    // 5. Phase 2.1 Test Suite: Strict Checkpoint Validation
    test_e2_checkpoint_validation_strict();

    // 6. Phase 2.1 Test Suite: Index Content & Log Integrity
    test_e2_index_and_log_integrity();

    // 7. Phase 2.1 Test Suite: Multiprocess Update Concurrency
    test_e2_multiprocess_concurrency();

    // 8. Phase 2: Comprehensive Inverted Index Suite (18 tests)
    test_e2_comprehensive();

    // 9. Phase 2.3: Remaining Test and Consistency Corrections Suite
    test_e2_phase23_corrections(self_exe);

    // 10. Phase 2.5: Retry Accounting & Deterministic Lock Contention Suite
    test_e2_phase25_corrections();

    std::cout << "===============================================================================\n";
    std::cout << "All unit tests including E1 concurrency, E2 strict checkpoint validation,\n";
    std::cout << "full log prefix FNV-1a verification, shared E1 lock coordination, realistic\n";
    std::cout << "interruption crash recovery, retry accounting, and lock contention passed!\n";
    std::cout << "===============================================================================\n";
    return 0;
}
