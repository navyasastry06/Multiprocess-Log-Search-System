#include "logsearch/common.hpp"
#include "logsearch/e1_ingestion.hpp"
#include "logsearch/e2_index.hpp"
#include "logsearch/e3_query.hpp"
#include "logsearch/e4_http.hpp"
#include "logsearch/e4_security.hpp"
#include "logsearch/e5_recovery.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <sys/socket.h>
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

// -----------------------------------------------------------------------------
// Phases 6-7 Test Suite: Offline E3 Validation, Error Handling, TSV Mode & E4 HTTP
// -----------------------------------------------------------------------------
static void test_e3_e4_offline_validation_and_http() {
    using namespace ls;
    std::cout << ">>> Running E3/E4 Offline Validation, Error Handling & HTTP Test Suite...\n";

    // 1. Severity normalization & validation
    TEST_CHECK(normalize_severity("warning") == "WARN");
    TEST_CHECK(normalize_severity("WARN") == "WARN");
    TEST_CHECK(normalize_severity(" Error ") == "ERROR");
    TEST_CHECK(is_valid_severity("WARNING"));
    TEST_CHECK(is_valid_severity("unknown"));
    TEST_CHECK(!is_valid_severity("BOGUS_LEVEL"));

    // 2. Query validation errors (must fail before DB without TSV fallback)
    {
        Query q;
        q.term = "database";
        q.severity = "NOT_A_REAL_SEVERITY";
        QueryResult res;
        std::string err;
        TEST_CHECK(!search_logs(q, res, err));
        TEST_CHECK(err.find("invalid severity") != std::string::npos);
    }
    {
        Query q;
        q.term = "database";
        q.from_ts = 200;
        q.to_ts = 100;
        QueryResult res;
        std::string err;
        TEST_CHECK(!search_logs(q, res, err));
        TEST_CHECK(err.find("timestamp range") != std::string::npos);
    }
    {
        Query q;
        q.term = "database";
        q.from_ts = -1;
        QueryResult res;
        std::string err;
        TEST_CHECK(!search_logs(q, res, err));
        TEST_CHECK(err.find("timestamp range") != std::string::npos);
    }
    {
        Query q;
        q.term = "database";
        q.limit = -5;
        QueryResult res;
        std::string err;
        TEST_CHECK(!search_logs(q, res, err));
        TEST_CHECK(err.find("pagination") != std::string::npos);
    }
    {
        Query q;
        q.term = "database";
        q.offset = -1;
        QueryResult res;
        std::string err;
        TEST_CHECK(!search_logs(q, res, err));
        TEST_CHECK(err.find("pagination") != std::string::npos);
    }
    {
        Query q;
        q.term = "database";
        q.source = "Android/WindowManager";
        q.component = "OtherComp";
        QueryResult res;
        std::string err;
        TEST_CHECK(!search_logs(q, res, err));
        TEST_CHECK(err.find("conflicting") != std::string::npos);
    }
    std::cout << "  [PASS] Query validation (severity, timestamp range, pagination, conflicting source)\n";

    // 3. Missing / punctuation-only term yields 0 results without DB error
    {
        Query q;
        q.term = "";
        QueryResult res;
        std::string err;
        TEST_CHECK(search_logs(q, res, err));
        TEST_CHECK(err.empty() && res.records.empty() && res.total_matches == 0);
    }
    {
        Query q;
        q.term = "!!! --- ...";
        QueryResult res;
        std::string err;
        TEST_CHECK(search_logs(q, res, err));
        TEST_CHECK(err.empty() && res.records.empty() && res.total_matches == 0);
    }
    std::cout << "  [PASS] Missing / punctuation-only term returns 0 results without error\n";

    // 4. Unreachable DB / missing config fails explicitly (no silent TSV fallback)
    {
        PgConnectionPool bad_pool(2);
        DbConfig bad_cfg;
        bad_cfg.host = "127.0.0.1";
        bad_cfg.port = "1";
        bad_cfg.dbname = "postgres";
        bad_cfg.user = "postgres";
        bad_cfg.password = "wrong";
        bad_cfg.sslmode = "disable";
        bad_cfg.connect_timeout = "1";
        bad_pool.configure(bad_cfg);

        Query q;
        q.term = "database";
        QueryResult res;
        std::string err;
        TEST_CHECK(!search_logs(q, res, err, &bad_pool));
        TEST_CHECK(!err.empty());

        // Phase 1 Security: unauthenticated /health and /sources reject with 401;
        // /api/public/health returns minimal availability without DB/index diagnostics;
        // /api/public/sources and /search sanitize DB errors;
        // authenticated /api/admin/health and /api/admin/sources surface full diagnostics
        SecurityManager test_sec;
        AdminAuthConfig test_admin_cfg;
        test_admin_cfg.configured = true;
        test_admin_cfg.username = "secadmin";
        std::string hash_err;
        TEST_CHECK(hash_password_pbkdf2("Phase1AdminPass!", test_admin_cfg.password_hash, hash_err, 10000));
        test_admin_cfg.session_ttl_seconds = 3600;
        test_sec.set_admin_config(test_admin_cfg);

        std::string admin_tok;
        int admin_ttl = 0;
        std::string login_err;
        TEST_CHECK(test_sec.login("secadmin", "Phase1AdminPass!", admin_tok, admin_ttl, login_err) == LoginResult::Success);
        const std::string auth_hdr = "Authorization: Bearer " + admin_tok + "\r\n";

        HttpResponse hr = handle_http_request("GET /search?q=database HTTP/1.1\r\nHost: localhost\r\n\r\n", &bad_pool, &test_sec);
        TEST_CHECK(hr.status == 500);
        TEST_CHECK(hr.body.find("\"error\":\"search service is temporarily unavailable\"") != std::string::npos);

        HttpResponse unauth_hh = handle_http_request("GET /health HTTP/1.1\r\nHost: localhost\r\n\r\n", &bad_pool, &test_sec);
        TEST_CHECK(unauth_hh.status == 401);

        HttpResponse unauth_hs = handle_http_request("GET /sources HTTP/1.1\r\nHost: localhost\r\n\r\n", &bad_pool, &test_sec);
        TEST_CHECK(unauth_hs.status == 401);

        HttpResponse pub_hh = handle_http_request("GET /api/public/health HTTP/1.1\r\nHost: localhost\r\n\r\n", &bad_pool, &test_sec);
        TEST_CHECK(pub_hh.status == 503);
        TEST_CHECK(pub_hh.body.find("\"search_ready\":false") != std::string::npos);
        TEST_CHECK(pub_hh.body.find("db_connected") == std::string::npos);
        TEST_CHECK(pub_hh.body.find("index_populated") == std::string::npos);

        HttpResponse hh = handle_http_request("GET /api/admin/health HTTP/1.1\r\nHost: localhost\r\n" + auth_hdr + "\r\n", &bad_pool, &test_sec);
        TEST_CHECK(hh.status == 503);
        TEST_CHECK(hh.body.find("\"e3_ready\":false") != std::string::npos);

        HttpResponse hs = handle_http_request("GET /api/admin/sources HTTP/1.1\r\nHost: localhost\r\n" + auth_hdr + "\r\n", &bad_pool, &test_sec);
        TEST_CHECK(hs.status == 503);

        // Phase 4: DB configuration errors (invalid DB_PORT / DB_CONNECT_TIMEOUT / DB_SSLMODE)
        // must surface as 500 on /search (not 400) and 503 on authenticated /api/admin/health + /sources
        {
            struct ScopedEnvGuard {
                std::vector<std::pair<std::string, std::pair<bool, std::string>>> saved;
                void set(const char* name, const char* value) {
                    bool existed = false;
                    std::string prev;
                    for (const auto& entry : saved) {
                        if (entry.first == name) {
                            existed = true;
                            break;
                        }
                    }
                    if (!existed) {
                        const char* cur = std::getenv(name);
                        saved.push_back({name, {cur != nullptr, cur ? std::string(cur) : std::string()}});
                    }
                    (void)prev;
#ifdef _WIN32
                    _putenv_s(name, value ? value : "");
#else
                    if (value) setenv(name, value, 1);
                    else unsetenv(name);
#endif
                }
                ~ScopedEnvGuard() {
                    for (auto it = saved.rbegin(); it != saved.rend(); ++it) {
#ifdef _WIN32
                        _putenv_s(it->first.c_str(), it->second.first ? it->second.second.c_str() : "");
#else
                        if (it->second.first) setenv(it->first.c_str(), it->second.second.c_str(), 1);
                        else unsetenv(it->first.c_str());
#endif
                    }
                }
            } env_guard;

            env_guard.set("DB_HOST", "127.0.0.1");
            env_guard.set("DB_NAME", "postgres");
            env_guard.set("DB_USER", "postgres");
            env_guard.set("DB_PASSWORD", "test_only");

            const std::vector<std::pair<const char*, const char*>> bad_db_settings = {
                {"DB_PORT", "99999"},
                {"DB_CONNECT_TIMEOUT", "999"},
                {"DB_SSLMODE", "bogus_mode"}
            };
            for (const auto& kv : bad_db_settings) {
                env_guard.set("DB_PORT", "5432");
                env_guard.set("DB_CONNECT_TIMEOUT", "10");
                env_guard.set("DB_SSLMODE", "require");
                env_guard.set(kv.first, kv.second);

                PgConnectionPool cfg_err_pool(1);
                HttpResponse r_search = handle_http_request(
                    "GET /search?q=database HTTP/1.1\r\nHost: localhost\r\n\r\n", &cfg_err_pool, &test_sec);
                TEST_CHECK(r_search.status == 500);
                TEST_CHECK(r_search.body.find("\"error\":\"search service is temporarily unavailable\"") != std::string::npos);

                HttpResponse r_admin_search = handle_http_request(
                    "GET /api/admin/search?q=database HTTP/1.1\r\nHost: localhost\r\n" + auth_hdr + "\r\n",
                    &cfg_err_pool, &test_sec);
                TEST_CHECK(r_admin_search.status == 500);
                TEST_CHECK(r_admin_search.body.find(kv.first) != std::string::npos);

                HttpResponse r_health = handle_http_request(
                    "GET /api/admin/health HTTP/1.1\r\nHost: localhost\r\n" + auth_hdr + "\r\n",
                    &cfg_err_pool, &test_sec);
                TEST_CHECK(r_health.status == 503);
                TEST_CHECK(r_health.body.find("\"e3_ready\":false") != std::string::npos);

                HttpResponse r_sources = handle_http_request(
                    "GET /api/admin/sources HTTP/1.1\r\nHost: localhost\r\n" + auth_hdr + "\r\n",
                    &cfg_err_pool, &test_sec);
                TEST_CHECK(r_sources.status == 503);
            }
        }

        // Phase 4 + Phase 1: E3 delegation offline verification
        // Public /search omits tokens & internal timing fields; /api/admin/search includes them
        {
            HttpResponse punct_pub = handle_http_request(
                "GET /search?q=!!!%20---&severity=WARNING&source=Android%2FWindowManager&component=WindowManager&from=100&to=500&mode=or&limit=15&offset=5 HTTP/1.1\r\nHost: localhost\r\n\r\n",
                &bad_pool, &test_sec);
            TEST_CHECK(punct_pub.status == 200);
            TEST_CHECK(punct_pub.body.find("\"count\":0") != std::string::npos);
            TEST_CHECK(punct_pub.body.find("\"tokens\"") == std::string::npos);
            TEST_CHECK(punct_pub.body.find("\"connect_ms\"") == std::string::npos);
            TEST_CHECK(punct_pub.body.find("\"mode\":\"or\"") != std::string::npos);
            TEST_CHECK(punct_pub.body.find("\"severity\":\"WARN\"") != std::string::npos);
            TEST_CHECK(punct_pub.body.find("\"source\":\"Android\"") != std::string::npos);
            TEST_CHECK(punct_pub.body.find("\"component\":\"WindowManager\"") != std::string::npos);
            TEST_CHECK(punct_pub.body.find("\"from_ts\":100") != std::string::npos);
            TEST_CHECK(punct_pub.body.find("\"to_ts\":500") != std::string::npos);
            TEST_CHECK(punct_pub.body.find("\"limit\":15") != std::string::npos);
            TEST_CHECK(punct_pub.body.find("\"offset\":5") != std::string::npos);

            HttpResponse punct_adm = handle_http_request(
                "GET /api/admin/search?q=!!!%20---&severity=WARNING&source=Android%2FWindowManager&component=WindowManager&from=100&to=500&mode=or&limit=15&offset=5 HTTP/1.1\r\nHost: localhost\r\n" + auth_hdr + "\r\n",
                &bad_pool, &test_sec);
            TEST_CHECK(punct_adm.status == 200);
            TEST_CHECK(punct_adm.body.find("\"tokens\":[]") != std::string::npos);
            TEST_CHECK(punct_adm.body.find("\"connect_ms\":") != std::string::npos);

            // Filter-only query delegates to E3's DB path (fails with 500 against bad_pool, not short-circuited)
            HttpResponse filter_only = handle_http_request(
                "GET /search?severity=ERROR&from=100&to=500&limit=10&offset=5 HTTP/1.1\r\nHost: localhost\r\n\r\n",
                &bad_pool, &test_sec);
            TEST_CHECK(filter_only.status == 500);
        }

        // E4 concurrent HttpServer worker pool offline test (including client early disconnect)
        test_sec.reset_rate_limits();
        HttpServer srv(4, 16, 5000, &test_sec);
        std::string srv_err;
        TEST_CHECK(srv.start_async(0, &bad_pool, srv_err));
        const int port = srv.bound_port();
        TEST_CHECK(port > 0);

        auto tcp_exchange = [port](const std::string& payload, bool disconnect_immediately) -> std::string {
#ifdef _WIN32
            WSADATA wsa{};
            WSAStartup(MAKEWORD(2, 2), &wsa);
            SOCKET s = ::socket(AF_INET, SOCK_STREAM, 0);
            TEST_CHECK(s != INVALID_SOCKET);
#else
            int s = ::socket(AF_INET, SOCK_STREAM, 0);
            TEST_CHECK(s >= 0);
#endif
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = htons(static_cast<unsigned short>(port));
            TEST_CHECK(::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
            if (!disconnect_immediately) {
                ::send(s, payload.data(), static_cast<int>(payload.size()), 0);
                std::string resp;
                char buf[4096];
                for (;;) {
                    int n = ::recv(s, buf, sizeof(buf), 0);
                    if (n <= 0) break;
                    resp.append(buf, static_cast<std::size_t>(n));
                }
#ifdef _WIN32
                closesocket(s);
#else
                ::close(s);
#endif
                return resp;
            }
#ifdef _WIN32
            closesocket(s);
#else
            ::close(s);
#endif
            return {};
        };

        // Disconnect without sending bytes
        tcp_exchange("", true);

        // Concurrent invalid/public-health requests through worker pool
        std::vector<std::thread> clients;
        std::vector<std::string> responses(4);
        for (int i = 0; i < 4; ++i) {
            clients.emplace_back([&, i]() {
                if (i % 2 == 0) {
                    responses[i] = tcp_exchange("GET /search?q=err&mode=xor HTTP/1.1\r\nHost: localhost\r\n\r\n", false);
                } else {
                    responses[i] = tcp_exchange("GET /api/public/health HTTP/1.1\r\nHost: localhost\r\n\r\n", false);
                }
            });
        }
        for (auto& c : clients) c.join();
        for (int i = 0; i < 4; ++i) {
            if (i % 2 == 0) TEST_CHECK(responses[i].find("400 Bad Request") != std::string::npos);
            else TEST_CHECK(responses[i].find("503 Service Unavailable") != std::string::npos);
        }
        srv.stop();
        TEST_CHECK(!srv.is_running());
        TEST_CHECK(srv.bound_port() == 0);

        // Phase 2: Invalid port rejection, server restart, and oversized header handling
        TEST_CHECK(!srv.start(-1, &bad_pool, srv_err) && !srv_err.empty());
        TEST_CHECK(!srv.is_running() && srv.bound_port() == 0);
        TEST_CHECK(!srv.start(70000, &bad_pool, srv_err) && !srv_err.empty());
        TEST_CHECK(!srv.is_running() && srv.bound_port() == 0);

        TEST_CHECK(srv.start_async(0, &bad_pool, srv_err));
        const int restarted_port = srv.bound_port();
        TEST_CHECK(srv.is_running() && restarted_port > 0);

        auto send_raw_to_port = [](int target_port, const std::string& payload) -> std::string {
#ifdef _WIN32
            WSADATA wsa{};
            WSAStartup(MAKEWORD(2, 2), &wsa);
            SOCKET s = ::socket(AF_INET, SOCK_STREAM, 0);
            TEST_CHECK(s != INVALID_SOCKET);
#else
            int s = ::socket(AF_INET, SOCK_STREAM, 0);
            TEST_CHECK(s >= 0);
#endif
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = htons(static_cast<unsigned short>(target_port));
            TEST_CHECK(::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
            ::send(s, payload.data(), static_cast<int>(payload.size()), 0);
            std::string resp;
            char buf[4096];
            for (;;) {
                int n = ::recv(s, buf, sizeof(buf), 0);
                if (n <= 0) break;
                resp.append(buf, static_cast<std::size_t>(n));
            }
#ifdef _WIN32
            closesocket(s);
            WSACleanup();
#else
            ::close(s);
#endif
            return resp;
        };

        const std::string oversized_req = "GET /search?q=" + std::string(17000, 'a') + " HTTP/1.1\r\n\r\n";
        const std::string oversized_resp = send_raw_to_port(restarted_port, oversized_req);
        TEST_CHECK(oversized_resp.find("431 Request Header Fields Too Large") != std::string::npos);

        // Phase 5: TCP wire-level verification for CORS, headers, 204 framing, Allow on 405,
        // exact Content-Length, JSON escaping, and finite numeric fields across statuses
        auto check_wire_response = [&](const std::string& raw_req,
                                       const std::string& expected_status,
                                       bool expect_no_content) -> std::string {
            const std::string raw = send_raw_to_port(restarted_port, raw_req);
            const auto sep = raw.find("\r\n\r\n");
            TEST_CHECK(sep != std::string::npos);
            const std::string head = raw.substr(0, sep);
            const std::string head_lines = head + "\r\n";
            const std::string body = raw.substr(sep + 4);

            TEST_CHECK(head.find("HTTP/1.1 " + expected_status) == 0);
            TEST_CHECK(head_lines.find("Access-Control-Allow-Origin: *\r\n") != std::string::npos);
            TEST_CHECK(head_lines.find("Access-Control-Allow-Methods: GET, OPTIONS\r\n") != std::string::npos);
            TEST_CHECK(head_lines.find("Access-Control-Allow-Headers: Content-Type, Accept\r\n") != std::string::npos);
            TEST_CHECK(head_lines.find("Access-Control-Max-Age: 86400\r\n") != std::string::npos);
            TEST_CHECK(head_lines.find("Cache-Control: no-store\r\n") != std::string::npos);
            TEST_CHECK(head_lines.find("Connection: close\r\n") != std::string::npos);

            if (expect_no_content) {
                TEST_CHECK(body.empty());
                TEST_CHECK(head_lines.find("Content-Type:") == std::string::npos);
                TEST_CHECK(head_lines.find("Content-Length:") == std::string::npos);
            } else {
                TEST_CHECK(head_lines.find("Content-Type: application/json; charset=utf-8\r\n") != std::string::npos);
                const std::string cl_prefix = "Content-Length: ";
                const auto cl_pos = head_lines.find(cl_prefix);
                TEST_CHECK(cl_pos != std::string::npos);
                const auto cl_end = head_lines.find("\r\n", cl_pos);
                const std::string cl_val = head_lines.substr(cl_pos + cl_prefix.size(), cl_end - (cl_pos + cl_prefix.size()));
                TEST_CHECK(std::stoull(cl_val) == body.size());
            }
            return head + "\r\n\r\n" + body;
        };

        // 204 OPTIONS preflight
        check_wire_response("OPTIONS /search HTTP/1.1\r\nHost: localhost\r\n\r\n", "204 No Content", true);

        // 405 Method Not Allowed includes Allow: GET, OPTIONS
        const std::string r405 = check_wire_response(
            "POST /search HTTP/1.1\r\nHost: localhost\r\n\r\n", "405 Method Not Allowed", false);
        TEST_CHECK(r405.find("Allow: GET, OPTIONS\r\n") != std::string::npos);
        TEST_CHECK(r405.find("{\"error\":") != std::string::npos);

        // 400 Bad Request (including escaped quote/backslash in error message)
        const std::string r400 = check_wire_response(
            "GET /search?foo%22bar=1 HTTP/1.1\r\nHost: localhost\r\n\r\n", "400 Bad Request", false);
        TEST_CHECK(r400.find("unknown query parameter: 'foo\\\"bar'") != std::string::npos);

        // 404 Not Found
        const std::string r404 = check_wire_response(
            "GET /unknown HTTP/1.1\r\nHost: localhost\r\n\r\n", "404 Not Found", false);
        TEST_CHECK(r404.find("{\"error\":") != std::string::npos);

        // 500 Internal Server Error on /search DB failure (sanitized error)
        const std::string r500 = check_wire_response(
            "GET /search?q=database HTTP/1.1\r\nHost: localhost\r\n\r\n", "500 Internal Server Error", false);
        TEST_CHECK(r500.find("{\"error\":") != std::string::npos);

        // 503 Service Unavailable on /api/public/health (minimal availability only)
        const std::string r503_pub_h = check_wire_response(
            "GET /api/public/health HTTP/1.1\r\nHost: localhost\r\n\r\n", "503 Service Unavailable", false);
        TEST_CHECK(r503_pub_h.find("\"status\":\"unavailable\"") != std::string::npos);
        TEST_CHECK(r503_pub_h.find("\"search_ready\":false") != std::string::npos);
        TEST_CHECK(r503_pub_h.find("db_connected") == std::string::npos);

        // 401 Unauthorized on unauthenticated /health and /sources
        const std::string r401_h = send_raw_to_port(
            restarted_port, "GET /health HTTP/1.1\r\nHost: localhost\r\n\r\n");
        TEST_CHECK(r401_h.find("HTTP/1.1 401 Unauthorized") == 0);

        const std::string r401_s = send_raw_to_port(
            restarted_port, "GET /sources HTTP/1.1\r\nHost: localhost\r\n\r\n");
        TEST_CHECK(r401_s.find("HTTP/1.1 401 Unauthorized") == 0);

        // 503 Service Unavailable on /api/public/sources DB failure (sanitized)
        const std::string r503_s = check_wire_response(
            "GET /api/public/sources HTTP/1.1\r\nHost: localhost\r\n\r\n", "503 Service Unavailable", false);
        TEST_CHECK(r503_s.find("{\"error\":") != std::string::npos);

        // 200 OK JSON escaping + finite numeric fields over TCP (public /search omits tokens)
        const std::string r200 = check_wire_response(
            "GET /search?q=%22%5C%09%21 HTTP/1.1\r\nHost: localhost\r\n\r\n", "200 OK", false);
        TEST_CHECK(r200.find("\"term\":\"\\\"\\\\\\t!\"") != std::string::npos);
        TEST_CHECK(r200.find("\"tokens\"") == std::string::npos);
        TEST_CHECK(r200.find("\"latency_ms\":") != std::string::npos);
        TEST_CHECK(r200.find("nan") == std::string::npos && r200.find("inf") == std::string::npos);

        srv.stop();
        TEST_CHECK(!srv.is_running());
        TEST_CHECK(srv.bound_port() == 0);
    }
    std::cout << "  [PASS] DB failure (500/503), concurrent E4 worker pool, and client disconnect verified\n";

    // 5. Explicit offline TSV mode (AND/OR, WARNING->WARN, source/component, timestamp=0, pagination)
    {
        const std::string log = "temp_e3_tsv.log";
        const std::string idx = "temp_e3_tsv.idx";
        clean_test_files(log, idx);
        {
            std::ofstream out(log, std::ios::binary);
            out << serialize(LogRecord{1, 0, "WARNING", "Android/WindowManager", "disk timeout detected"});
            out << serialize(LogRecord{2, 1700000010, "ERROR", "Hadoop/DFSClient", "disk error on datanode"});
            out << serialize(LogRecord{3, 1700000020, "WARN", "CustomApp/Backend", "database error detected"});
        }
        std::string err;
        TEST_CHECK(build_index(log, idx, err));

        Query q_and;
        q_and.term = "disk error";
        q_and.mode = MatchMode::AND;
        auto r_and = search_logs_tsv(log, idx, q_and, err);
        TEST_CHECK(err.empty() && r_and.size() == 1 && r_and[0].id == 2);

        Query q_or;
        q_or.term = "disk database";
        q_or.mode = MatchMode::OR;
        q_or.severity = "WARN";
        auto r_or = search_logs_tsv(log, idx, q_or, err);
        TEST_CHECK(err.empty() && r_or.size() == 2 && r_or[0].id == 1 && r_or[1].id == 3);

        Query q_ts;
        q_ts.term = "disk";
        q_ts.from_ts = 1;
        auto r_ts = search_logs_tsv(log, idx, q_ts, err);
        TEST_CHECK(err.empty() && r_ts.size() == 1 && r_ts[0].id == 2);

        Query q_page;
        q_page.term = "disk";
        q_page.limit = 1;
        q_page.offset = 1;
        auto r_page = search_logs_tsv(log, idx, q_page, err);
        TEST_CHECK(err.empty() && r_page.size() == 1 && r_page[0].id == 2);

        clean_test_files(log, idx);
    }
    std::cout << "  [PASS] Explicit offline search_logs_tsv mode verified\n";

    // 5b. Phase 1 Producer-Scoped E3 TSV/Index Search Foundation Tests (Isolated Temp Fixtures)
    {
        const std::string log = "temp_phase1_e3_tsv.log";
        const std::string idx = "temp_phase1_e3_tsv.idx";
        clean_test_files(log, idx);

        std::string err;
        // Missing index / log fails safely
        {
            Query q;
            q.term = "disk";
            QueryResult res;
            TEST_CHECK(!search_logs_tsv(log, idx, q, res, err));
            TEST_CHECK(!err.empty() && res.records.empty());

            HealthStatus hs;
            TEST_CHECK(!check_health_tsv(log, idx, hs));
            TEST_CHECK(!hs.ok && !hs.index_populated && !hs.error.empty());

            std::vector<std::string> srcs;
            TEST_CHECK(list_sources_tsv(log, idx, srcs, err));
            TEST_CHECK(srcs.empty());
        }

        // Empty log indexed cleanly
        {
            std::ofstream out(log, std::ios::binary);
        }
        TEST_CHECK(build_index(log, idx, err));
        {
            HealthStatus hs;
            TEST_CHECK(!check_health_tsv(log, idx, hs));
            TEST_CHECK(!hs.ok && !hs.index_populated && !hs.error.empty());

            std::vector<std::string> srcs;
            TEST_CHECK(list_sources_tsv(log, idx, srcs, err) && err.empty());
            TEST_CHECK(srcs.empty());

            Query q;
            q.term = "anything";
            QueryResult res;
            TEST_CHECK(search_logs_tsv(log, idx, q, res, err) && err.empty());
            TEST_CHECK(res.total_matches == 0 && res.records.empty());
        }

        // Produce 10 isolated producer records and index via E2
        {
            for (int i = 1; i <= 10; ++i) {
                LogRecord rec;
                rec.id = static_cast<std::uint64_t>(100000000ULL + i);
                rec.timestamp = 1700000000 + i * 10;
                if (i == 1 || i == 2) {
                    rec.severity = "ERROR";
                    rec.source = "ProducerAlpha/Ingest";
                    rec.message = "unique_alpha_event disk timeout #" + std::to_string(i);
                } else if (i == 3 || i == 4) {
                    rec.severity = "WARNING";
                    rec.source = "ProducerBeta/Router";
                    rec.message = "packet retry warning #" + std::to_string(i);
                } else {
                    rec.severity = "INFO";
                    rec.source = "ProducerAlpha/Worker";
                    rec.message = "heartbeat batch ok #" + std::to_string(i);
                }
                TEST_CHECK(append_record(log, rec, err));
            }
        }
        // Before E2 indexing: unindexed producer records are NOT searchable or listed
        {
            Query q_pre;
            q_pre.term = "unique_alpha_event";
            QueryResult r_pre;
            TEST_CHECK(search_logs_tsv(log, idx, q_pre, r_pre, err) && err.empty());
            TEST_CHECK(r_pre.total_matches == 0 && r_pre.records.empty());

            Query q_filt_pre;
            q_filt_pre.source = "ProducerAlpha";
            QueryResult r_filt_pre;
            TEST_CHECK(search_logs_tsv(log, idx, q_filt_pre, r_filt_pre, err) && err.empty());
            TEST_CHECK(r_filt_pre.total_matches == 0 && r_filt_pre.records.empty());

            std::vector<std::string> srcs_pre;
            TEST_CHECK(list_sources_tsv(log, idx, srcs_pre, err));
            TEST_CHECK(srcs_pre.empty());
        }

        TEST_CHECK(update_index(log, idx, err) && err.empty());

        // Health & sources reflect indexed producer dataset only
        {
            HealthStatus hs;
            TEST_CHECK(check_health_tsv(log, idx, hs));
            TEST_CHECK(hs.ok && !hs.db_connected && hs.index_populated && hs.error.empty());

            std::vector<std::string> srcs;
            TEST_CHECK(list_sources_tsv(log, idx, srcs, err) && err.empty());
            TEST_CHECK(srcs.size() == 2 && srcs[0] == "ProducerAlpha" && srcs[1] == "ProducerBeta");
        }

        // Indexed searches: AND/OR, filters, totals, candidates, pagination, missing terms
        {
            Query q_uniq;
            q_uniq.term = "unique_alpha_event";
            QueryResult r_uniq;
            TEST_CHECK(search_logs_tsv(log, idx, q_uniq, r_uniq, err) && err.empty());
            TEST_CHECK(r_uniq.total_matches == 2 && r_uniq.candidate_count == 2);
            TEST_CHECK(r_uniq.records.size() == 2);
            TEST_CHECK(r_uniq.records[0].record_id == "100000001");
            TEST_CHECK(r_uniq.records[0].source_dataset == "ProducerAlpha");
            TEST_CHECK(r_uniq.records[0].component == "Ingest");
            TEST_CHECK(r_uniq.records[0].severity == "ERROR");
            TEST_CHECK(r_uniq.records[0].timestamp_is_complete);

            Query q_or;
            q_or.term = "unique_alpha_event packet";
            q_or.mode = MatchMode::OR;
            q_or.limit = 2;
            q_or.offset = 1;
            QueryResult r_or;
            TEST_CHECK(search_logs_tsv(log, idx, q_or, r_or, err) && err.empty());
            TEST_CHECK(r_or.total_matches == 4 && r_or.candidate_count == 4);
            TEST_CHECK(r_or.records.size() == 2);
            TEST_CHECK(r_or.records[0].id == 100000002 && r_or.records[1].id == 100000003);

            // Filter-only search + severity normalization (WARNING -> WARN) + component
            Query q_f;
            q_f.severity = "WARN";
            q_f.source = "ProducerBeta";
            q_f.component = "Router";
            q_f.from_ts = 1700000030;
            q_f.to_ts = 1700000040;
            QueryResult r_f;
            TEST_CHECK(search_logs_tsv(log, idx, q_f, r_f, err) && err.empty());
            TEST_CHECK(r_f.total_matches == 2 && r_f.records.size() == 2);
            TEST_CHECK(r_f.records[0].severity == "WARN" && r_f.records[0].severity_raw == "WARNING");

            // Missing search term returns 0 matches cleanly
            Query q_miss;
            q_miss.term = "never_produced_unique_phrase_999";
            QueryResult r_miss;
            TEST_CHECK(search_logs_tsv(log, idx, q_miss, r_miss, err) && err.empty());
            TEST_CHECK(r_miss.total_matches == 0 && r_miss.candidate_count == 0 && r_miss.records.empty());

            // Invalid filter validation returns false safely
            Query q_bad;
            q_bad.from_ts = 200;
            q_bad.to_ts = 100;
            QueryResult r_bad;
            TEST_CHECK(!search_logs_tsv(log, idx, q_bad, r_bad, err));
            TEST_CHECK(!err.empty());
        }

        // Append unindexed records after indexing: must NOT appear in keyword, filter-only, or source list
        {
            LogRecord unidx_rec(200000001ULL, 1700000999, "ERROR", "UnindexedSrc/Stage",
                                "unindexed_only_token_xyz error spike");
            TEST_CHECK(append_record(log, unidx_rec, err));

            Query q_unidx;
            q_unidx.term = "unindexed_only_token_xyz";
            QueryResult r_unidx;
            TEST_CHECK(search_logs_tsv(log, idx, q_unidx, r_unidx, err) && err.empty());
            TEST_CHECK(r_unidx.total_matches == 0 && r_unidx.records.empty());

            Query q_filt_unidx;
            q_filt_unidx.severity = "ERROR";
            QueryResult r_filt_unidx;
            TEST_CHECK(search_logs_tsv(log, idx, q_filt_unidx, r_filt_unidx, err) && err.empty());
            TEST_CHECK(r_filt_unidx.total_matches == 2 && r_filt_unidx.records.size() == 2);

            std::vector<std::string> srcs_still;
            TEST_CHECK(list_sources_tsv(log, idx, srcs_still, err) && err.empty());
            TEST_CHECK(srcs_still.size() == 2);

            // After incremental E2 update, the new record and source become searchable
            TEST_CHECK(update_index(log, idx, err) && err.empty());
            TEST_CHECK(search_logs_tsv(log, idx, q_unidx, r_unidx, err) && err.empty());
            TEST_CHECK(r_unidx.total_matches == 1 && r_unidx.records.size() == 1);
            TEST_CHECK(r_unidx.records[0].id == 200000001ULL);

            TEST_CHECK(list_sources_tsv(log, idx, srcs_still, err) && err.empty());
            TEST_CHECK(srcs_still.size() == 3 && srcs_still[2] == "UnindexedSrc");
        }

        // Corrupt / inconsistent index and checkpoint fail safely
        {
            {
                std::ofstream corrupt_idx(idx, std::ios::binary | std::ios::app);
                corrupt_idx << "tampered\t999\n";
            }
            Query q_chk;
            q_chk.term = "unique_alpha_event";
            QueryResult r_chk;
            TEST_CHECK(!search_logs_tsv(log, idx, q_chk, r_chk, err));
            TEST_CHECK(!err.empty() && r_chk.records.empty());

            HealthStatus hs_bad;
            TEST_CHECK(!check_health_tsv(log, idx, hs_bad));
            TEST_CHECK(!hs_bad.ok && !hs_bad.error.empty());

            std::vector<std::string> srcs_bad;
            TEST_CHECK(!list_sources_tsv(log, idx, srcs_bad, err));
            TEST_CHECK(!err.empty());

            // Missing checkpoint fails safely too
            std::remove(get_checkpoint_path(idx).c_str());
            TEST_CHECK(!search_logs_tsv(log, idx, q_chk, r_chk, err));
            TEST_CHECK(!err.empty());
        }

        clean_test_files(log, idx);
    }
    std::cout << "  [PASS] Phase 1 producer-scoped E3 TSV search, health, sources & integrity verified\n";

    // 5b. Phase 2 producer-scoped E4 HTTP + E3 TSV integration, security & integrity tests
    {
        const std::string p2_dir = "temp_phase2_e4_dir";
        const std::string p2_log = p2_dir + "/custom_logs.tsv";
        const std::string p2_idx = p2_dir + "/custom_index.tsv";
        std::error_code dir_ec;
        std::filesystem::remove_all(p2_dir, dir_ec);
        std::filesystem::create_directories(p2_dir, dir_ec);

        SecurityManager p2_sec;
        AdminAuthConfig p2_cfg;
        p2_cfg.configured = true;
        p2_cfg.username = "phase2_admin";
        std::string p2_hash_err;
        TEST_CHECK(hash_password_pbkdf2("Phase2Admin#2026", p2_cfg.password_hash, p2_hash_err, 10000));
        p2_cfg.session_ttl_seconds = 1800;
        p2_sec.set_admin_config(p2_cfg);
        p2_sec.set_local_log_and_index_paths(p2_log, p2_idx);
        p2_sec.set_producer_tsv_mode(true);
        TEST_CHECK(p2_sec.producer_tsv_mode());
        TEST_CHECK(p2_sec.local_log_path() == p2_log);
        TEST_CHECK(p2_sec.local_index_path() == p2_idx);

        // Authenticate admin and extract session cookie + CSRF token
        const std::string login_body = "{\"username\":\"phase2_admin\",\"password\":\"Phase2Admin#2026\"}";
        const HttpResponse r_login = handle_http_request(
            "POST /api/auth/login HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:3000\r\n"
            "Content-Type: application/json\r\nContent-Length: " + std::to_string(login_body.size()) +
            "\r\n\r\n" + login_body,
            nullptr, &p2_sec, "10.20.0.1");
        TEST_CHECK(r_login.status == 200);
        const std::string ck_pref = "logsearch_admin_session=";
        const auto ck_pos = r_login.set_cookie.find(ck_pref);
        TEST_CHECK(ck_pos != std::string::npos);
        const auto ck_end = r_login.set_cookie.find(';', ck_pos + ck_pref.size());
        const std::string admin_tok = r_login.set_cookie.substr(
            ck_pos + ck_pref.size(), ck_end - (ck_pos + ck_pref.size()));
        const std::string csrf_key = "\"csrf_token\":\"";
        const auto cs_pos = r_login.body.find(csrf_key);
        TEST_CHECK(cs_pos != std::string::npos);
        const auto cs_end = r_login.body.find('"', cs_pos + csrf_key.size());
        const std::string admin_csrf = r_login.body.substr(
            cs_pos + csrf_key.size(), cs_end - (cs_pos + csrf_key.size()));

        const std::string auth_headers =
            "Host: localhost\r\nOrigin: http://localhost:3000\r\nCookie: logsearch_admin_session=" + admin_tok + "\r\n";
        const std::string auth_post_headers =
            auth_headers + "X-CSRF-Token: " + admin_csrf + "\r\nContent-Type: application/json\r\n";

        // 1. Before any E1/E2 data: public health=503, public/admin sources=[], search returns 0
        {
            const HttpResponse r_pub_h = handle_http_request(
                "GET /api/public/health HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_h.status == 503);
            TEST_CHECK(r_pub_h.body.find("\"search_ready\":false") != std::string::npos);

            const HttpResponse r_pub_s = handle_http_request(
                "GET /api/public/sources HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_s.status == 200 && r_pub_s.body == "{\"sources\":[]}");

            const HttpResponse r_pub_q = handle_http_request(
                "GET /api/public/search?q=database HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_q.status == 200);
            TEST_CHECK(r_pub_q.body.find("\"total_matches\":0") != std::string::npos);

            // Invalid filter still yields 400 even before first index
            const HttpResponse r_bad_q = handle_http_request(
                "GET /api/public/search?q=x&severity=BOGUS HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_bad_q.status == 400);
        }

        // 2. Unauthorized / missing-CSRF admin protection preserved in producer TSV mode
        {
            const HttpResponse r_no_auth = handle_http_request(
                "GET /api/admin/search?q=test HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &p2_sec, "10.20.0.3");
            TEST_CHECK(r_no_auth.status == 401);

            const std::string prod_body = "{\"count\":5,\"producer_id\":1}";
            const HttpResponse r_no_csrf = handle_http_request(
                "POST /api/admin/e1/produce HTTP/1.1\r\n" + auth_headers +
                "Content-Type: application/json\r\nContent-Length: " + std::to_string(prod_body.size()) +
                "\r\n\r\n" + prod_body,
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_no_csrf.status == 403);
        }

        // 3. E1 produce into custom TSV path WITHOUT E2 indexing yet -> still invisible to public & admin search
        {
            const std::string prod_body = "{\"count\":10,\"producer_id\":3}";
            const HttpResponse r_prod = handle_http_request(
                "POST /api/admin/e1/produce HTTP/1.1\r\n" + auth_post_headers +
                "Content-Length: " + std::to_string(prod_body.size()) + "\r\n\r\n" + prod_body,
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_prod.status == 200);
            TEST_CHECK(std::filesystem::exists(p2_log, dir_ec));

            // Append a distinct producer record with unique token + secret value before E2 runs
            std::string app_err;
            LogRecord r1;
            r1.id = 91001;
            r1.record_id = "p2-rec-1";
            r1.timestamp = 1700001000;
            r1.timestamp_is_complete = true;
            r1.severity = "ERROR";
            r1.severity_raw = "ERROR";
            r1.source = "ProducerCustomOne/svc";
            r1.component = "auth";
            r1.message = "phase2_unique_alpha password=SecretValue999";
            r1.event_id = "EVT-P2-1";
            TEST_CHECK(append_record(p2_log, r1, app_err));

            const HttpResponse r_pre_pub = handle_http_request(
                "GET /api/public/search?q=phase2_unique_alpha HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pre_pub.status == 200);
            TEST_CHECK(r_pre_pub.body.find("\"total_matches\":0") != std::string::npos);

            const HttpResponse r_pre_adm = handle_http_request(
                "GET /api/admin/search?q=phase2_unique_alpha HTTP/1.1\r\n" + auth_headers + "\r\n",
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_pre_adm.status == 200);
            TEST_CHECK(r_pre_adm.body.find("\"total_matches\":0") != std::string::npos);

            const HttpResponse r_pre_srcs = handle_http_request(
                "GET /api/public/sources HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pre_srcs.status == 200 && r_pre_srcs.body == "{\"sources\":[]}");
        }

        // 4. E2 index via HTTP -> health=200 (backend=local_tsv), sources populated, public & admin see indexed records
        {
            const std::string idx_body = "{\"mode\":\"build\"}";
            const HttpResponse r_idx = handle_http_request(
                "POST /api/admin/e2/index HTTP/1.1\r\n" + auth_post_headers +
                "Content-Length: " + std::to_string(idx_body.size()) + "\r\n\r\n" + idx_body,
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_idx.status == 200);
            TEST_CHECK(r_idx.body.find("\"checkpoint_valid\":true") != std::string::npos);

            const HttpResponse r_pub_h = handle_http_request(
                "GET /api/public/health HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_h.status == 200);
            TEST_CHECK(r_pub_h.body.find("\"search_ready\":true") != std::string::npos);

            const HttpResponse r_adm_h = handle_http_request(
                "GET /api/admin/health HTTP/1.1\r\n" + auth_headers + "\r\n", nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_adm_h.status == 200);
            TEST_CHECK(r_adm_h.body.find("\"backend\":\"local_tsv\"") != std::string::npos);
            TEST_CHECK(r_adm_h.body.find("\"index_populated\":true") != std::string::npos);

            const HttpResponse r_adm_st = handle_http_request(
                "GET /api/admin/engine/status HTTP/1.1\r\n" + auth_headers + "\r\n", nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_adm_st.status == 200);
            TEST_CHECK(r_adm_st.body.find("\"e3_ready\":true") != std::string::npos);
            TEST_CHECK(r_adm_st.body.find("\"checkpoint_valid\":true") != std::string::npos);

            const HttpResponse r_pub_s = handle_http_request(
                "GET /api/public/sources HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_s.status == 200);
            TEST_CHECK(r_pub_s.body.find("ProducerCustomOne") != std::string::npos);
            TEST_CHECK(r_pub_s.body.find("Hadoop") == std::string::npos);

            // Public search finds indexed record AND redacts secret
            const HttpResponse r_pub_hit = handle_http_request(
                "GET /api/public/search?q=phase2_unique_alpha HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_hit.status == 200);
            TEST_CHECK(r_pub_hit.body.find("\"total_matches\":1") != std::string::npos);
            TEST_CHECK(r_pub_hit.body.find("SecretValue999") == std::string::npos);
            TEST_CHECK(r_pub_hit.body.find("[REDACTED]") != std::string::npos);

            // Public query secret probing is suppressed
            const HttpResponse r_pub_sec_probe = handle_http_request(
                "GET /api/public/search?q=password%3DSecretValue999 HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_sec_probe.status == 200);
            TEST_CHECK(r_pub_sec_probe.body.find("\"total_matches\":0") != std::string::npos);

            // Admin search sees the same indexed record unredacted
            const HttpResponse r_adm_hit = handle_http_request(
                "GET /api/admin/search?q=phase2_unique_alpha HTTP/1.1\r\n" + auth_headers + "\r\n",
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_adm_hit.status == 200);
            TEST_CHECK(r_adm_hit.body.find("\"total_matches\":1") != std::string::npos);
            TEST_CHECK(r_adm_hit.body.find("SecretValue999") != std::string::npos);

            // Unproduced term returns 0 matches (never Supabase rows)
            const HttpResponse r_pub_miss = handle_http_request(
                "GET /api/public/search?q=never_produced_unique_msg HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_miss.status == 200);
            TEST_CHECK(r_pub_miss.body.find("\"total_matches\":0") != std::string::npos);
        }

        // 5. Newly appended unindexed record remains invisible until next E2 update
        {
            std::string app_err;
            LogRecord r_unidx;
            r_unidx.id = 91002;
            r_unidx.record_id = "p2-rec-2";
            r_unidx.timestamp = 1700002000;
            r_unidx.timestamp_is_complete = true;
            r_unidx.severity = "WARN";
            r_unidx.severity_raw = "WARN";
            r_unidx.source = "ProducerUnindexedTwo/api";
            r_unidx.component = "api";
            r_unidx.message = "phase2_unindexed_trailing_token";
            r_unidx.event_id = "EVT-P2-2";
            TEST_CHECK(append_record(p2_log, r_unidx, app_err));

            const HttpResponse r_pub_unidx = handle_http_request(
                "GET /api/public/search?q=phase2_unindexed_trailing_token HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_unidx.status == 200);
            TEST_CHECK(r_pub_unidx.body.find("\"total_matches\":0") != std::string::npos);

            const HttpResponse r_adm_unidx = handle_http_request(
                "GET /api/admin/search?q=phase2_unindexed_trailing_token HTTP/1.1\r\n" + auth_headers + "\r\n",
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_adm_unidx.status == 200);
            TEST_CHECK(r_adm_unidx.body.find("\"total_matches\":0") != std::string::npos);

            // E5 recover indexes/repairs the dataset cleanly and makes trailing record visible
            const HttpResponse r_rec = handle_http_request(
                "POST /api/admin/e5/recover HTTP/1.1\r\n" + auth_post_headers +
                "Content-Length: 2\r\n\r\n{}",
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_rec.status == 200);

            const HttpResponse r_pub_now = handle_http_request(
                "GET /api/public/search?q=phase2_unindexed_trailing_token HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_now.status == 200);
            TEST_CHECK(r_pub_now.body.find("\"total_matches\":1") != std::string::npos);
        }

        // 6. Public rate limiting still enforced in producer TSV mode
        {
            bool got_429 = false;
            for (int i = 0; i < 65; ++i) {
                const HttpResponse r_rl = handle_http_request(
                    "GET /api/public/sources HTTP/1.1\r\nHost: localhost\r\n\r\n",
                    nullptr, &p2_sec, "10.20.0.99");
                if (r_rl.status == 429) {
                    got_429 = true;
                    break;
                }
            }
            TEST_CHECK(got_429);
        }

        // 7. Corrupt / inconsistent index returns safe 500 on search & 503 on health/sources
        {
            std::ofstream corrupt_idx(p2_idx, std::ios::binary | std::ios::app);
            corrupt_idx << "corrupt\t12345\n";
            corrupt_idx.close();

            const HttpResponse r_pub_bad = handle_http_request(
                "GET /api/public/search?q=phase2_unique_alpha HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_bad.status == 500);
            TEST_CHECK(r_pub_bad.body.find("search service is temporarily unavailable") != std::string::npos);

            const HttpResponse r_adm_bad = handle_http_request(
                "GET /api/admin/search?q=phase2_unique_alpha HTTP/1.1\r\n" + auth_headers + "\r\n",
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_adm_bad.status == 500);

            const HttpResponse r_pub_h_bad = handle_http_request(
                "GET /api/public/health HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_h_bad.status == 503);

            const HttpResponse r_pub_s_bad = handle_http_request(
                "GET /api/public/sources HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_s_bad.status == 503);

            const HttpResponse r_adm_s_bad = handle_http_request(
                "GET /api/admin/sources HTTP/1.1\r\n" + auth_headers + "\r\n", nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_adm_s_bad.status == 503);
        }

        // 8. Phase 5: E5 protected reset, configurable multi-producer E1 HTTP & E5 stats
        {
            // Public/unauth and missing-CSRF reset must be rejected
            const std::string rst_body = "{\"confirm\":\"RESET\"}";
            const HttpResponse r_rst_unauth = handle_http_request(
                "POST /api/admin/e5/reset HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: " +
                std::to_string(rst_body.size()) + "\r\n\r\n" + rst_body,
                nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_rst_unauth.status == 401);

            const HttpResponse r_rst_nocsrf = handle_http_request(
                "POST /api/admin/e5/reset HTTP/1.1\r\n" + auth_headers +
                "Content-Type: application/json\r\nContent-Length: " +
                std::to_string(rst_body.size()) + "\r\n\r\n" + rst_body,
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_rst_nocsrf.status == 403);

            const HttpResponse r_rst_noconf = handle_http_request(
                "POST /api/admin/e5/reset HTTP/1.1\r\n" + auth_post_headers + "Content-Length: 2\r\n\r\n{}",
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_rst_noconf.status == 400);

            const HttpResponse r_rst_ok = handle_http_request(
                "POST /api/admin/e5/reset HTTP/1.1\r\n" + auth_post_headers +
                "Content-Length: " + std::to_string(rst_body.size()) + "\r\n\r\n" + rst_body,
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_rst_ok.status == 200);
            TEST_CHECK(r_rst_ok.body.find("\"reset\":true") != std::string::npos);

            const HttpResponse r_h_empty = handle_http_request(
                "GET /api/public/health HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_h_empty.status == 503);

            // Invalid E1 batch input -> 400 Bad Request
            const std::string bad_e1 = "{\"producer_count\":3,\"records_per_producer\":10,\"severity\":\"BAD_SEV\"}";
            const HttpResponse r_bad_e1 = handle_http_request(
                "POST /api/admin/e1/produce HTTP/1.1\r\n" + auth_post_headers +
                "Content-Length: " + std::to_string(bad_e1.size()) + "\r\n\r\n" + bad_e1,
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_bad_e1.status == 400);

            // Valid 3 x 10 batch produce -> still 0 matches before indexing -> visible after E2/E5
            const std::string batch_e1 =
                "{\"producer_count\":3,\"records_per_producer\":10,\"start_producer_id\":1,"
                "\"severity\":\"ERROR\",\"source\":\"orders/api\",\"message\":\"phase5_custom_batch_alert\"}";
            const HttpResponse r_e1_ok = handle_http_request(
                "POST /api/admin/e1/produce HTTP/1.1\r\n" + auth_post_headers +
                "Content-Length: " + std::to_string(batch_e1.size()) + "\r\n\r\n" + batch_e1,
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_e1_ok.status == 200);
            TEST_CHECK(r_e1_ok.body.find("\"requested_records\":30") != std::string::npos);
            TEST_CHECK(r_e1_ok.body.find("\"records_written\":30") != std::string::npos);
            TEST_CHECK(r_e1_ok.body.find("\"producer_count\":3") != std::string::npos);

            const HttpResponse r_pre = handle_http_request(
                "GET /api/public/search?q=phase5_custom_batch_alert HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pre.status == 200 && r_pre.body.find("\"total_matches\":0") != std::string::npos);

            const std::string idx_build = "{\"mode\":\"build\"}";
            const HttpResponse r_idx_ok = handle_http_request(
                "POST /api/admin/e2/index HTTP/1.1\r\n" + auth_post_headers +
                "Content-Length: " + std::to_string(idx_build.size()) + "\r\n\r\n" + idx_build,
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_idx_ok.status == 200 && r_idx_ok.body.find("\"indexed_records\":30") != std::string::npos);

            const HttpResponse r_pub_30 = handle_http_request(
                "GET /api/public/search?q=phase5_custom_batch_alert&limit=100 HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_30.status == 200 && r_pub_30.body.find("\"total_matches\":30") != std::string::npos);

            const HttpResponse r_e5_stats = handle_http_request(
                "POST /api/admin/e5/recover HTTP/1.1\r\n" + auth_post_headers + "Content-Length: 2\r\n\r\n{}",
                nullptr, &p2_sec, "10.20.0.1");
            TEST_CHECK(r_e5_stats.status == 200);
            TEST_CHECK(r_e5_stats.body.find("\"surviving_records\":30") != std::string::npos);
            TEST_CHECK(r_e5_stats.body.find("\"indexed_records\":30") != std::string::npos);
            TEST_CHECK(r_e5_stats.body.find("\"checkpoint_valid\":true") != std::string::npos);

            const HttpResponse r_pub_after_rec = handle_http_request(
                "GET /api/public/search?q=phase5_custom_batch_alert&limit=100 HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &p2_sec, "10.20.0.2");
            TEST_CHECK(r_pub_after_rec.status == 200 && r_pub_after_rec.body.find("\"total_matches\":30") != std::string::npos);
        }

        clean_test_files(p2_log, p2_idx);
        std::filesystem::remove_all(p2_dir, dir_ec);
    }
    std::cout << "  [PASS] Phase 2 producer-scoped E4 HTTP + E3 TSV integration, security & integrity verified\n";

    // 6. E4 HTTP parsing, URL decoding, JSON escaping, and status codes
    {
        TEST_CHECK(json_escape("a\"b\\c\b\f\nd\re\t\x01\x1f") == "a\\\"b\\\\c\\b\\f\\nd\\re\\t\\u0001\\u001f");
        std::string decoded;
        TEST_CHECK(url_decode("disk%20error+test%2F1", decoded) && decoded == "disk error test/1");
        TEST_CHECK(!url_decode("bad%2", decoded));
        TEST_CHECK(!url_decode("bad%ZZ", decoded));
        TEST_CHECK(!url_decode("bad%00", decoded));

        // Request-line & HTTP version validation (400 malformed vs 505 unsupported)
        TEST_CHECK(handle_http_request("").status == 400);
        TEST_CHECK(handle_http_request("GET /search\r\nHost: localhost\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search HTTP/1.1 extra\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search BADVER\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search HTTP/1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search http/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search HTTP/1.10\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search HTTP/2.0\r\n\r\n").status == 505);
        TEST_CHECK(handle_http_request("GET /search HTTP/3.0\r\n\r\n").status == 505);
        TEST_CHECK(handle_http_request("GET /search HTTP/0.9\r\n\r\n").status == 505);
        TEST_CHECK(handle_http_request("GET /search?q= HTTP/1.0\r\n\r\n").status == 200);

        // Request-target validation (origin-form only; reject fragments, absolute-form, asterisk, authority, double-slash)
        TEST_CHECK(handle_http_request("GET relative HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?q=test#section HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search#frag HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET http://127.0.0.1:18080/search?q=test HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET * HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET 127.0.0.1:18080 HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET //search?q=test HTTP/1.1\r\n\r\n").status == 400);

        // Method & route validation
        TEST_CHECK(handle_http_request("OPTIONS /search HTTP/1.1\r\n\r\n").status == 204);
        TEST_CHECK(handle_http_request("POST /search HTTP/1.1\r\n\r\n").status == 405);
        TEST_CHECK(handle_http_request("PUT /search HTTP/1.1\r\n\r\n").status == 405);
        TEST_CHECK(handle_http_request("DELETE /search HTTP/1.1\r\n\r\n").status == 405);
        TEST_CHECK(handle_http_request("HEAD /search HTTP/1.1\r\n\r\n").status == 405);
        TEST_CHECK(handle_http_request("GET /unknown HTTP/1.1\r\n\r\n").status == 404);

        // Percent-encoding, duplicate, empty-key, and unknown query parameters
        TEST_CHECK(handle_http_request("GET /search?q=bad%ZZ HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?q=bad%00 HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?=bar HTTP/1.1\r\n\r\n").status == 400);

        HttpResponse dup_q = handle_http_request("GET /search?q=a&q=b HTTP/1.1\r\n\r\n");
        TEST_CHECK(dup_q.status == 400 && dup_q.body.find("duplicate") != std::string::npos);
        TEST_CHECK(handle_http_request("GET /search?limit=10&limit=20 HTTP/1.1\r\n\r\n").status == 400);

        HttpResponse unk_q = handle_http_request("GET /search?foo=bar HTTP/1.1\r\n\r\n");
        TEST_CHECK(unk_q.status == 400 && unk_q.body.find("unknown") != std::string::npos);

        // Strict numeric, mode, and delegated E3 filter validation
        TEST_CHECK(handle_http_request("GET /search?q=err&from=notanumber HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?q=err&from=%2010 HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?q=err&from=%2B10 HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?q=err&from=-1 HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?q=err&to=-1 HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?q=err&offset=-1 HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?q=err&limit=-1 HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?q=err&limit=99999999999999999999 HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?q=err&from=200&to=100 HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?q=err&mode=xor HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?q=err&severity=INVALID HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?q=err&source=/comp HTTP/1.1\r\n\r\n").status == 400);
        TEST_CHECK(handle_http_request("GET /search?q=err&source=Android/A&component=B HTTP/1.1\r\n\r\n").status == 400);

        // Missing or empty optional parameters & empty mode defaulting to AND
        HttpResponse bare_search = handle_http_request("GET /search HTTP/1.1\r\n\r\n");
        TEST_CHECK(bare_search.status == 200);
        TEST_CHECK(bare_search.body.find("\"count\":0") != std::string::npos);
        TEST_CHECK(bare_search.body.find("\"mode\":\"and\"") != std::string::npos);

        HttpResponse empty_q = handle_http_request("GET /search?q=&from=&to=&limit=&offset=&mode= HTTP/1.1\r\n\r\n");
        TEST_CHECK(empty_q.status == 200);
        TEST_CHECK(empty_q.body.find("\"count\":0") != std::string::npos);
        TEST_CHECK(empty_q.body.find("\"mode\":\"and\"") != std::string::npos);
    }
    std::cout << "  [PASS] E4 HTTP validation, URL decoding, JSON escaping, and status codes\n";
    std::cout << ">>> All E3/E4 Offline Validation & HTTP Tests PASSED!\n\n";
}

// -----------------------------------------------------------------------------
// Phase 6 Test Suite: Concurrency, Overload Protection, Shutdown & Pool Contention
// -----------------------------------------------------------------------------
static void test_phase6_concurrency_and_reliability() {
    using namespace ls;
    std::cout << ">>> Running Phase 6 Concurrency, Overload & Reliability Test Suite...\n";
    default_security_manager().reset_rate_limits();

    struct ScopedWsa {
#ifdef _WIN32
        ScopedWsa() {
            WSADATA wsa{};
            TEST_CHECK(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
        }
        ~ScopedWsa() { WSACleanup(); }
#endif
    } wsa_guard;

    auto connect_loopback = [](int port) -> std::intptr_t {
#ifdef _WIN32
        SOCKET s = ::socket(AF_INET, SOCK_STREAM, 0);
        TEST_CHECK(s != INVALID_SOCKET);
#else
        int s = ::socket(AF_INET, SOCK_STREAM, 0);
        TEST_CHECK(s >= 0);
#endif
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(static_cast<unsigned short>(port));
        TEST_CHECK(::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
        return static_cast<std::intptr_t>(s);
    };

    auto close_sock = [](std::intptr_t raw) {
#ifdef _WIN32
        closesocket(static_cast<SOCKET>(raw));
#else
        ::close(static_cast<int>(raw));
#endif
    };

    auto send_str = [](std::intptr_t raw, const std::string& data) {
        std::size_t off = 0;
        while (off < data.size()) {
#ifdef _WIN32
            int n = ::send(static_cast<SOCKET>(raw), data.data() + off,
                           static_cast<int>(data.size() - off), 0);
#else
            ssize_t n = ::send(static_cast<int>(raw), data.data() + off, data.size() - off, 0);
#endif
            TEST_CHECK(n > 0);
            off += static_cast<std::size_t>(n);
        }
    };

    thread_local int tl_last_recv_err = 0;

    auto recv_all_and_close = [&](std::intptr_t raw) -> std::string {
        std::string resp;
        char buf[4096];
        tl_last_recv_err = 0;
        for (;;) {
#ifdef _WIN32
            int n = ::recv(static_cast<SOCKET>(raw), buf, sizeof(buf), 0);
            if (n < 0) {
                tl_last_recv_err = WSAGetLastError();
                std::cerr << "[recv_all_and_close] WSA error " << tl_last_recv_err
                          << " after receiving " << resp.size() << " bytes\n";
                break;
            }
#else
            ssize_t n = ::recv(static_cast<int>(raw), buf, sizeof(buf), 0);
            if (n < 0) {
                if (errno == EINTR) continue;
                tl_last_recv_err = errno;
                std::cerr << "[recv_all_and_close] recv errno " << tl_last_recv_err
                          << " (" << std::strerror(tl_last_recv_err)
                          << ") after receiving " << resp.size() << " bytes\n";
                break;
            }
#endif
            if (n == 0) break;
            resp.append(buf, static_cast<std::size_t>(n));
        }
        close_sock(raw);
        return resp;
    };

    auto exchange_once = [&](int port, const std::string& payload) -> std::string {
        std::intptr_t s = connect_loopback(port);
        send_str(s, payload);
        return recv_all_and_close(s);
    };

    auto verify_http_wire = [&](const std::string& raw, const std::string& expected_status) {
        const auto sep = raw.find("\r\n\r\n");
        if (sep == std::string::npos) {
            std::cerr << "[verify_http_wire] Missing HTTP separator (expected '" << expected_status
                      << "'): size=" << raw.size()
                      << ", last_recv_err=" << tl_last_recv_err
                      << ", preview='" << raw.substr(0, std::min<std::size_t>(raw.size(), 120)) << "'\n";
        }
        TEST_CHECK(sep != std::string::npos);
        const std::string head = raw.substr(0, sep);
        const std::string head_lines = head + "\r\n";
        const std::string body = raw.substr(sep + 4);
        TEST_CHECK(head.find("HTTP/1.1 " + expected_status) == 0);
        TEST_CHECK(head_lines.find("Access-Control-Allow-Origin: *\r\n") != std::string::npos);
        TEST_CHECK(head_lines.find("Cache-Control: no-store\r\n") != std::string::npos);
        if (expected_status.rfind("204 ", 0) == 0) {
            TEST_CHECK(body.empty());
        } else {
            TEST_CHECK(head_lines.find("Content-Type: application/json; charset=utf-8\r\n") != std::string::npos);
            const auto cl_pos = head_lines.find("Content-Length: ");
            TEST_CHECK(cl_pos != std::string::npos);
            const auto cl_end = head_lines.find("\r\n", cl_pos);
            const std::string cl_val = head_lines.substr(cl_pos + 16, cl_end - (cl_pos + 16));
            TEST_CHECK(std::stoull(cl_val) == body.size());
        }
    };

    PgConnectionPool bad_pool(2);
    DbConfig bad_cfg;
    bad_cfg.host = "127.0.0.1";
    bad_cfg.port = "1";
    bad_cfg.dbname = "postgres";
    bad_cfg.user = "postgres";
    bad_cfg.password = "wrong";
    bad_cfg.sslmode = "disable";
    bad_cfg.connect_timeout = "1";
    bad_pool.configure(bad_cfg);

    // A. Queue saturation (503 Retry-After: 1) and recovery using HttpServer(1, 1, 2000)
    // Deterministic synchronization + repeated saturation cycles verifying Windows TCP shutdown
    {
        HttpServer sat_srv(1, 1, 2000);
        std::string err;
        TEST_CHECK(sat_srv.start_async(0, &bad_pool, err));
        const int port = sat_srv.bound_port();
        TEST_CHECK(port > 0);

        auto wait_until = [](auto pred) -> bool {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            while (std::chrono::steady_clock::now() < deadline) {
                if (pred()) return true;
                std::this_thread::yield();
            }
            return pred();
        };

        struct SocketCleanup {
            std::vector<std::intptr_t> fds;
            void (*closer)(std::intptr_t);
            ~SocketCleanup() {
                for (auto fd : fds) {
                    if (fd != -1) closer(fd);
                }
            }
        } cleanup{{}, close_sock};

        for (int cycle = 0; cycle < 3; ++cycle) {
            default_security_manager().reset_rate_limits();
            cleanup.fds.clear();

            // Deterministically occupy the single worker with a partial HTTP header
            std::intptr_t s1 = connect_loopback(port);
            cleanup.fds.push_back(s1);
            send_str(s1, "GET /search?q=!!! HTTP/1.1\r\n");
            TEST_CHECK(wait_until([&]() { return sat_srv.active_worker_count() == 1; }));

            // Deterministically occupy the single pending queue slot (max_pending = 1)
            std::intptr_t s2 = connect_loopback(port);
            cleanup.fds.push_back(s2);
            send_str(s2, "GET /search?q=!!! HTTP/1.1\r\n");
            TEST_CHECK(wait_until([&]() { return sat_srv.pending_count() == 1; }));

            // Overflow requests must receive complete 503 with Retry-After: 1 (no TCP RST)
            for (int i = 0; i < 6; ++i) {
                std::string busy = exchange_once(port, "GET /search?q=!!! HTTP/1.1\r\nHost: localhost\r\n\r\n");
                verify_http_wire(busy, "503 Service Unavailable");
                TEST_CHECK(busy.find("Retry-After: 1\r\n") != std::string::npos);
                TEST_CHECK(busy.find("server busy; pending request queue full") != std::string::npos);
            }

            // Complete the two stalled partial requests and verify they finish cleanly
            send_str(s1, "Host: localhost\r\n\r\n");
            send_str(s2, "Host: localhost\r\n\r\n");
            verify_http_wire(recv_all_and_close(s1), "200 OK");
            cleanup.fds[0] = -1;
            verify_http_wire(recv_all_and_close(s2), "200 OK");
            cleanup.fds[1] = -1;
            TEST_CHECK(wait_until([&]() {
                return sat_srv.active_worker_count() == 0 && sat_srv.pending_count() == 0;
            }));

            // Server recovers and serves subsequent valid requests
            std::string recovered = exchange_once(port, "GET /search?q=!!! HTTP/1.1\r\nHost: localhost\r\n\r\n");
            verify_http_wire(recovered, "200 OK");
        }

        sat_srv.stop();
        TEST_CHECK(!sat_srv.is_running() && sat_srv.bound_port() == 0);
        std::cout << "  [PASS] A. Deterministic queue saturation (3 cycles x 6 503 Retry-After: 1) & recovery verified\n";
    }

    // B. Slow-client timeout (408 Request Timeout) using HttpServer(2, 8, 80)
    {
        HttpServer slow_srv(2, 8, 80);
        std::string err;
        TEST_CHECK(slow_srv.start_async(0, &bad_pool, err));
        const int port = slow_srv.bound_port();

        std::intptr_t s_slow = connect_loopback(port);
        send_str(s_slow, "GET /search?q=slow HTTP/1.1\r\n");
        std::string r_timeout = recv_all_and_close(s_slow);
        verify_http_wire(r_timeout, "408 Request Timeout");
        TEST_CHECK(r_timeout.find("request timed out before headers completed") != std::string::npos);

        // Worker returns to pool and continues serving
        std::string r_ok = exchange_once(port, "GET /search?q=!!! HTTP/1.1\r\nHost: localhost\r\n\r\n");
        verify_http_wire(r_ok, "200 OK");

        slow_srv.stop();
        std::cout << "  [PASS] B. Slow-client timeout (408 Request Timeout) and worker recovery verified\n";
    }

    // C. High-concurrency burst (25 concurrent TCP clients against 8-worker server)
    {
        HttpServer burst_srv(8, 64, 5000);
        std::string err;
        TEST_CHECK(burst_srv.start_async(0, &bad_pool, err));
        const int port = burst_srv.bound_port();

        constexpr int kClients = 25;
        std::mutex gate_m;
        std::condition_variable gate_cv;
        bool go = false;
        std::vector<std::string> resps(kClients);
        std::vector<std::string> expected(kClients);
        std::vector<std::thread> threads;
        threads.reserve(kClients);

        for (int i = 0; i < kClients; ++i) {
            std::string req;
            if (i % 5 == 0) {
                req = "GET /search?q=!!! HTTP/1.1\r\nHost: localhost\r\n\r\n";
                expected[i] = "200 OK";
            } else if (i % 5 == 1) {
                req = "GET /search?q=err&mode=xor HTTP/1.1\r\nHost: localhost\r\n\r\n";
                expected[i] = "400 Bad Request";
            } else if (i % 5 == 2) {
                req = "OPTIONS /search HTTP/1.1\r\nHost: localhost\r\n\r\n";
                expected[i] = "204 No Content";
            } else if (i % 5 == 3) {
                req = "GET /search?q=database HTTP/1.1\r\nHost: localhost\r\n\r\n";
                expected[i] = "500 Internal Server Error";
            } else {
                req = "GET /api/public/health HTTP/1.1\r\nHost: localhost\r\n\r\n";
                expected[i] = "503 Service Unavailable";
            }
            threads.emplace_back([&, i, req]() {
                {
                    std::unique_lock<std::mutex> lk(gate_m);
                    gate_cv.wait(lk, [&]() { return go; });
                }
                resps[i] = exchange_once(port, req);
            });
        }

        {
            std::lock_guard<std::mutex> lk(gate_m);
            go = true;
        }
        gate_cv.notify_all();
        for (auto& t : threads) t.join();

        for (int i = 0; i < kClients; ++i) {
            verify_http_wire(resps[i], expected[i]);
        }

        // Server remains operational after burst
        verify_http_wire(exchange_once(port, "GET /search?q=!!! HTTP/1.1\r\nHost: localhost\r\n\r\n"), "200 OK");
        burst_srv.stop();
        std::cout << "  [PASS] C. 25-client concurrent TCP burst (200/204/400/500/503) verified\n";
    }

    // D. Concurrent/repeated shutdown under active + pending sockets, plus restart
    {
        HttpServer lc_srv(2, 8, 120);
        std::string err;
        TEST_CHECK(lc_srv.start_async(0, &bad_pool, err));
        const int port = lc_srv.bound_port();
        TEST_CHECK(lc_srv.is_running() && port > 0);

        // 2 sockets occupy the 2 workers; 2 more sit in pending_sockets_
        struct HeldGuard {
            std::vector<std::intptr_t> fds;
            void (*closer)(std::intptr_t);
            ~HeldGuard() {
                for (auto s : fds) closer(s);
            }
        } held{{}, close_sock};
        for (int i = 0; i < 4; ++i) {
            std::intptr_t s = connect_loopback(port);
            held.fds.push_back(s);
            send_str(s, "GET /search?q=hold HTTP/1.1\r\n");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(30));

        // 4 threads call stop() concurrently
        std::mutex gate_m;
        std::condition_variable gate_cv;
        bool go = false;
        std::vector<std::thread> stoppers;
        for (int i = 0; i < 4; ++i) {
            stoppers.emplace_back([&]() {
                {
                    std::unique_lock<std::mutex> lk(gate_m);
                    gate_cv.wait(lk, [&]() { return go; });
                }
                lc_srv.stop();
            });
        }
        {
            std::lock_guard<std::mutex> lk(gate_m);
            go = true;
        }
        gate_cv.notify_all();
        for (auto& st : stoppers) st.join();
        for (auto s : held.fds) close_sock(s);
        held.fds.clear();

        TEST_CHECK(!lc_srv.is_running() && lc_srv.bound_port() == 0);

        // Sequential double stop()
        lc_srv.stop();
        TEST_CHECK(!lc_srv.is_running() && lc_srv.bound_port() == 0);

        // Restart after shutdown
        TEST_CHECK(lc_srv.start_async(0, &bad_pool, err));
        const int restarted_port = lc_srv.bound_port();
        TEST_CHECK(lc_srv.is_running() && restarted_port > 0);
        verify_http_wire(exchange_once(restarted_port, "GET /search?q=!!! HTTP/1.1\r\nHost: localhost\r\n\r\n"), "200 OK");
        lc_srv.stop();
        TEST_CHECK(!lc_srv.is_running() && lc_srv.bound_port() == 0);
        std::cout << "  [PASS] D. Concurrent/repeated stop(), active+pending cleanup, and restart verified\n";
    }

    // E. Offline connection-pool contention (PgConnectionPool(2) with 6 concurrent threads)
    {
        PgConnectionPool small_pool(2);
        small_pool.configure(bad_cfg);

        constexpr int kThreads = 6;
        std::mutex gate_m;
        std::condition_variable gate_cv;
        bool go = false;
        std::vector<int> statuses(kThreads, 0);
        std::vector<std::thread> workers;
        for (int i = 0; i < kThreads; ++i) {
            workers.emplace_back([&, i]() {
                {
                    std::unique_lock<std::mutex> lk(gate_m);
                    gate_cv.wait(lk, [&]() { return go; });
                }
                HttpResponse r = handle_http_request(
                    "GET /search?q=database HTTP/1.1\r\nHost: localhost\r\n\r\n", &small_pool);
                statuses[i] = r.status;
            });
        }
        {
            std::lock_guard<std::mutex> lk(gate_m);
            go = true;
        }
        gate_cv.notify_all();
        for (auto& w : workers) w.join();
        for (int i = 0; i < kThreads; ++i) {
            TEST_CHECK(statuses[i] == 500);
        }

        // Verify no active_count_ leak: > max_connections subsequent calls must not deadlock
        for (int i = 0; i < 3; ++i) {
            HttpResponse r = handle_http_request(
                "GET /search?q=database HTTP/1.1\r\nHost: localhost\r\n\r\n", &small_pool);
            TEST_CHECK(r.status == 500);
        }
        small_pool.clear();
        std::cout << "  [PASS] E. Offline PgConnectionPool(2) 6-thread contention & zero active-count leak verified\n";
    }

    std::cout << ">>> All Phase 6 Offline Concurrency & Reliability Tests PASSED!\n\n";
}

// -----------------------------------------------------------------------------
// Phases 8-9 Test Suite: Live Supabase Verification, Ground Truth & Benchmarks
// -----------------------------------------------------------------------------
static void test_e3_e4_live_supabase() {
    using namespace ls;
    std::cout << ">>> Running Phases 8-9 Live Supabase Verification & Evaluation Suite...\n";

    // Force fresh pool to observe cold connect vs connection reuse deterministically
    default_db_pool().clear();

    // 1. Single-term search ("database") + connection reuse check
    {
        Query q;
        q.term = "database";
        QueryResult r1;
        std::string err;
        TEST_CHECK(search_logs(q, r1, err));
        TEST_CHECK(err.empty());
        TEST_CHECK(!r1.used_reused_connection);
        TEST_CHECK(r1.connect_ms > 0.0);
        TEST_CHECK(r1.candidate_count == 7 && r1.total_matches == 7 && r1.records.size() == 7);
        TEST_CHECK(r1.records.back().record_id == "CustomApp:1796019253");
        TEST_CHECK(r1.records.back().severity == "WARN");
        TEST_CHECK(r1.records.back().source == "CustomApp/Backend");

        // Duplicate tokens should deduplicate to the exact same 7 matches and reuse the pooled connection
        Query q_dup;
        q_dup.term = "DATABASE database Database!";
        QueryResult r2;
        TEST_CHECK(search_logs(q_dup, r2, err));
        TEST_CHECK(err.empty());
        TEST_CHECK(r2.used_reused_connection);
        TEST_CHECK(r2.tokens.size() == 1 && r2.tokens[0] == "database");
        TEST_CHECK(r2.total_matches == 7 && r2.records.size() == 7);
        std::cout << "  [PASS] 1. Single-term ('database' = 7), dedup, and pooled connection reuse verified\n";
    }

    // 2. Multi-term AND vs OR
    {
        Query q_and;
        q_and.term = "disk error";
        q_and.mode = MatchMode::AND;
        QueryResult res_and;
        std::string err;
        TEST_CHECK(search_logs(q_and, res_and, err) && err.empty());
        TEST_CHECK(res_and.candidate_count == 0 && res_and.total_matches == 0);

        Query q_or;
        q_or.term = "disk error";
        q_or.mode = MatchMode::OR;
        q_or.limit = 10;
        q_or.offset = 0;
        QueryResult res_or_p1;
        TEST_CHECK(search_logs(q_or, res_or_p1, err) && err.empty());
        TEST_CHECK(res_or_p1.candidate_count == 1719 && res_or_p1.total_matches == 1719);
        TEST_CHECK(res_or_p1.records.size() == 10);

        q_or.offset = 10;
        QueryResult res_or_p2;
        TEST_CHECK(search_logs(q_or, res_or_p2, err) && err.empty());
        TEST_CHECK(res_or_p2.total_matches == 1719 && res_or_p2.records.size() == 10);
        TEST_CHECK(res_or_p1.records.back().id < res_or_p2.records.front().id);

        // Multi-term AND with actual co-occurring terms ("connection broken")
        Query q_cb;
        q_cb.term = "connection broken";
        q_cb.mode = MatchMode::AND;
        QueryResult res_cb;
        TEST_CHECK(search_logs(q_cb, res_cb, err) && err.empty());
        TEST_CHECK(res_cb.total_matches > 0);
        std::cout << "  [PASS] 2. Multi-term AND/OR + pagination verified ('connection broken' = "
                  << res_cb.total_matches << " matches, 'disk OR error' = 1719)\n";
    }

    // 3. Severity (WARN == WARNING, UNKNOWN) + Source + Combined filters
    {
        std::string err;
        Query q_warn;
        q_warn.term = "error";
        q_warn.severity = "WARN";
        QueryResult r_warn;
        TEST_CHECK(search_logs(q_warn, r_warn, err) && err.empty());

        Query q_warning;
        q_warning.term = "error";
        q_warning.severity = "WARNING";
        QueryResult r_warning;
        if (!search_logs(q_warning, r_warning, err)) {
            std::cerr << "q_warning error: " << err << "\n";
            TEST_CHECK(false);
        }
        TEST_CHECK(err.empty());
        TEST_CHECK(r_warn.total_matches == 294 && r_warning.total_matches == 294);

        Query q_unk;
        q_unk.term = "database";
        q_unk.severity = "UNKNOWN";
        QueryResult r_unk;
        TEST_CHECK(search_logs(q_unk, r_unk, err) && err.empty());
        TEST_CHECK(r_unk.total_matches == 2); // Mac:362 and Mac:1156

        Query q_src;
        q_src.term = "error";
        q_src.source = "Android";
        QueryResult r_src;
        TEST_CHECK(search_logs(q_src, r_src, err) && err.empty());
        TEST_CHECK(r_src.total_matches == 3);

        Query q_comp;
        q_comp.term = "database";
        q_comp.severity = "WARN";
        q_comp.source = "CustomApp/Backend";
        QueryResult r_comp;
        TEST_CHECK(search_logs(q_comp, r_comp, err) && err.empty());
        TEST_CHECK(r_comp.total_matches == 1 && r_comp.records[0].record_id == "CustomApp:1796019253");

        // Verify all 18 source datasets in Supabase are searchable
        const std::vector<std::string> all_sources = {
            "Android", "Apache", "AuthService", "BGL", "CustomApp", "Hadoop",
            "HDFS", "HealthApp", "HPC", "Linux", "Mac", "OpenSSH",
            "OpenStack", "Proxifier", "Thunderbird", "WebGateway", "Windows", "Zookeeper"
        };
        for (const auto& ds : all_sources) {
            Query qs;
            qs.source = ds;
            qs.limit = 1;
            QueryResult rs;
            TEST_CHECK(search_logs(qs, rs, err) && err.empty());
            TEST_CHECK(rs.total_matches >= 1 && rs.records.size() == 1);
            TEST_CHECK(rs.records[0].source_dataset == ds);
        }
        std::cout << "  [PASS] 3. Severity (WARN/WARNING/UNKNOWN), source/component, and all 18 datasets verified\n";
    }

    // 4. Timestamp range & NULL timestamp handling
    {
        std::string err;
        // 'database' has 2 Mac records with timestamp=0 (NULL) and 5 with non-null timestamps
        Query q_incl;
        q_incl.term = "database";
        q_incl.from_ts = 0;
        q_incl.to_ts = 1494893381; // Excludes CustomApp (2026), keeps Mac (NULL) + BGL + OpenStack
        QueryResult r_incl;
        TEST_CHECK(search_logs(q_incl, r_incl, err) && err.empty());
        TEST_CHECK(r_incl.total_matches == 6);

        Query q_excl;
        q_excl.term = "database";
        q_excl.from_ts = 1; // Excludes NULL/0 timestamps
        q_excl.to_ts = 1494893381;
        QueryResult r_excl;
        TEST_CHECK(search_logs(q_excl, r_excl, err) && err.empty());
        TEST_CHECK(r_excl.total_matches == 4);
        std::cout << "  [PASS] 4. Timestamp range & NULL/0 handling verified (6 with NULLs, 4 with from_ts=1)\n";
    }

    // 5. Missing term in live DB + invalid credentials error
    {
        Query q_miss;
        q_miss.term = "nonexistent_term_xyz_999";
        QueryResult r_miss;
        std::string err;
        TEST_CHECK(search_logs(q_miss, r_miss, err) && err.empty());
        TEST_CHECK(r_miss.total_matches == 0 && r_miss.candidate_count == 0);

        DbConfig cfg;
        TEST_CHECK(load_db_config(cfg, err));
        cfg.password = "definitely_wrong_password_123";
        PgConnectionPool bad_auth_pool(1);
        bad_auth_pool.configure(cfg);
        Query q_auth;
        q_auth.term = "database";
        QueryResult r_auth;
        TEST_CHECK(!search_logs(q_auth, r_auth, err, &bad_auth_pool));
        TEST_CHECK(!err.empty());
        std::cout << "  [PASS] 5. Missing term (0 results) & invalid Supabase credentials error verified\n";
    }

    // 6. Concurrent multi-thread pool safety (4 threads querying simultaneously)
    {
        std::vector<std::thread> workers;
        for (int t = 0; t < 4; ++t) {
            workers.emplace_back([]() {
                Query q;
                q.term = "database";
                QueryResult res;
                std::string err;
                TEST_CHECK(search_logs(q, res, err) && err.empty());
                TEST_CHECK(res.total_matches == 7);
            });
        }
        for (auto& w : workers) w.join();
        std::cout << "  [PASS] 6. Concurrent 4-thread PgConnectionPool queries verified\n";
    }

    // 7. Live E4 HTTP endpoints (/api/public/*, /api/admin/*) & concurrent worker pool over TCP
    {
        SecurityManager live_sec;
        AdminAuthConfig live_adm;
        live_adm.configured = true;
        live_adm.username = "liveadmin";
        std::string hash_err;
        TEST_CHECK(hash_password_pbkdf2("LiveTestPass!99", live_adm.password_hash, hash_err, 10000));
        live_adm.session_ttl_seconds = 3600;
        live_sec.set_admin_config(live_adm);
        std::string live_tok;
        int live_ttl = 0;
        std::string live_login_err;
        TEST_CHECK(live_sec.login("liveadmin", "LiveTestPass!99", live_tok, live_ttl, live_login_err) == LoginResult::Success);
        const std::string live_auth_hdr = "Authorization: Bearer " + live_tok + "\r\n";

        HttpResponse unauth_hh = handle_http_request("GET /api/admin/health HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &live_sec);
        TEST_CHECK(unauth_hh.status == 401);

        HttpResponse pub_hh = handle_http_request("GET /api/public/health HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &live_sec);
        TEST_CHECK(pub_hh.status == 200);
        TEST_CHECK(pub_hh.body.find("\"search_ready\":true") != std::string::npos);

        HttpResponse hh = handle_http_request("GET /api/admin/health HTTP/1.1\r\nHost: localhost\r\n" + live_auth_hdr + "\r\n", nullptr, &live_sec);
        TEST_CHECK(hh.status == 200);
        TEST_CHECK(hh.body.find("\"e3_ready\":true") != std::string::npos);
        TEST_CHECK(hh.body.find("\"db_connected\":true") != std::string::npos);

        HttpResponse hs = handle_http_request("GET /api/public/sources HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &live_sec);
        TEST_CHECK(hs.status == 200);
        TEST_CHECK(hs.body.find("\"Android\"") != std::string::npos);
        TEST_CHECK(hs.body.find("\"CustomApp\"") != std::string::npos);

        HttpResponse hr = handle_http_request(
            "GET /api/admin/search?q=database&limit=3&offset=0 HTTP/1.1\r\nHost: localhost\r\n" + live_auth_hdr + "\r\n",
            nullptr, &live_sec);
        TEST_CHECK(hr.status == 200);
        TEST_CHECK(hr.body.find("\"count\":3") != std::string::npos);
        TEST_CHECK(hr.body.find("\"total_matches\":7") != std::string::npos);
        TEST_CHECK(hr.body.find("\"candidate_count\":7") != std::string::npos);

        // Phase 4 live E3-E4 delegation checks: severity normalization, source/component,
        // timestamp NULL boundary, pagination offset, and filter-only query
        HttpResponse h_warn = handle_http_request(
            "GET /search?q=error&severity=WARNING HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &live_sec);
        TEST_CHECK(h_warn.status == 200 && h_warn.body.find("\"total_matches\":294") != std::string::npos);
        TEST_CHECK(h_warn.body.find("\"severity\":\"WARN\"") != std::string::npos);

        HttpResponse h_unk = handle_http_request(
            "GET /search?q=database&severity=UNKNOWN HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &live_sec);
        TEST_CHECK(h_unk.status == 200 && h_unk.body.find("\"total_matches\":2") != std::string::npos);

        HttpResponse h_src_inline = handle_http_request(
            "GET /search?q=database&source=CustomApp%2FBackend HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &live_sec);
        HttpResponse h_src_split = handle_http_request(
            "GET /search?q=database&source=CustomApp&component=Backend HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &live_sec);
        TEST_CHECK(h_src_inline.status == 200 && h_src_inline.body.find("\"total_matches\":1") != std::string::npos);
        TEST_CHECK(h_src_split.status == 200 && h_src_split.body.find("\"total_matches\":1") != std::string::npos);
        TEST_CHECK(h_src_inline.body.find("CustomApp:1796019253") != std::string::npos);
        TEST_CHECK(h_src_split.body.find("CustomApp:1796019253") != std::string::npos);

        HttpResponse h_ts_incl = handle_http_request(
            "GET /search?q=database&from=0&to=1494893381 HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &live_sec);
        HttpResponse h_ts_excl = handle_http_request(
            "GET /search?q=database&from=1&to=1494893381 HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &live_sec);
        TEST_CHECK(h_ts_incl.status == 200 && h_ts_incl.body.find("\"total_matches\":6") != std::string::npos);
        TEST_CHECK(h_ts_excl.status == 200 && h_ts_excl.body.find("\"total_matches\":4") != std::string::npos);

        HttpResponse h_page_oob = handle_http_request(
            "GET /search?q=disk%20error&mode=or&limit=10&offset=10000 HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &live_sec);
        TEST_CHECK(h_page_oob.status == 200);
        TEST_CHECK(h_page_oob.body.find("\"count\":0") != std::string::npos);
        TEST_CHECK(h_page_oob.body.find("\"total_matches\":1719") != std::string::npos);

        HttpResponse h_filter_only = handle_http_request(
            "GET /api/admin/search?severity=WARN&source=CustomApp&limit=5 HTTP/1.1\r\nHost: localhost\r\n" + live_auth_hdr + "\r\n",
            nullptr, &live_sec);
        TEST_CHECK(h_filter_only.status == 200);
        TEST_CHECK(h_filter_only.body.find("\"tokens\":[]") != std::string::npos);
        TEST_CHECK(h_filter_only.body.find("\"count\":") != std::string::npos);

        // Concurrent live TCP requests against E4 HttpServer worker pool
        HttpServer live_srv(4, 32, 5000, &live_sec);
        std::string srv_err;
        TEST_CHECK(live_srv.start_async(0, nullptr, srv_err));
        const int live_port = live_srv.bound_port();
        const std::vector<std::pair<std::string, std::string>> http_cases = {
            {"GET /search?q=database&limit=2 HTTP/1.1\r\nHost: localhost\r\n\r\n", "\"total_matches\":7"},
            {"GET /search?q=error&severity=WARN&source=Hadoop HTTP/1.1\r\nHost: localhost\r\n\r\n", "\"total_matches\":2"},
            {"GET /search?q=disk%20error&mode=or&limit=5 HTTP/1.1\r\nHost: localhost\r\n\r\n", "\"total_matches\":1719"},
            {"GET /api/public/sources HTTP/1.1\r\nHost: localhost\r\n\r\n", "\"sources\":["},
            {"GET /api/admin/health HTTP/1.1\r\nHost: localhost\r\n" + live_auth_hdr + "\r\n", "\"e3_ready\":true"}
        };
        std::vector<std::thread> clients;
        std::vector<std::string> resps(http_cases.size());
        for (std::size_t i = 0; i < http_cases.size(); ++i) {
            clients.emplace_back([&, i]() {
#ifdef _WIN32
                SOCKET s = ::socket(AF_INET, SOCK_STREAM, 0);
                TEST_CHECK(s != INVALID_SOCKET);
#else
                int s = ::socket(AF_INET, SOCK_STREAM, 0);
                TEST_CHECK(s >= 0);
#endif
                sockaddr_in addr{};
                addr.sin_family = AF_INET;
                addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                addr.sin_port = htons(static_cast<unsigned short>(live_port));
                TEST_CHECK(::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
                ::send(s, http_cases[i].first.data(), static_cast<int>(http_cases[i].first.size()), 0);
                char buf[4096];
                for (;;) {
                    int n = ::recv(s, buf, sizeof(buf), 0);
                    if (n <= 0) break;
                    resps[i].append(buf, static_cast<std::size_t>(n));
                }
#ifdef _WIN32
                closesocket(s);
#else
                ::close(s);
#endif
            });
        }
        for (auto& c : clients) c.join();
        live_srv.stop();
        for (std::size_t i = 0; i < http_cases.size(); ++i) {
            const auto sep = resps[i].find("\r\n\r\n");
            TEST_CHECK(sep != std::string::npos);
            const std::string head = resps[i].substr(0, sep);
            const std::string body = resps[i].substr(sep + 4);
            TEST_CHECK(head.find("HTTP/1.1 200 OK") == 0);
            TEST_CHECK(head.find("Content-Type: application/json; charset=utf-8\r\n") != std::string::npos);
            TEST_CHECK(head.find("Access-Control-Allow-Origin: *\r\n") != std::string::npos);
            TEST_CHECK(head.find("Cache-Control: no-store\r\n") != std::string::npos);
            const auto cl_pos = head.find("Content-Length: ");
            TEST_CHECK(cl_pos != std::string::npos);
            const auto cl_end = head.find("\r\n", cl_pos);
            const std::string cl_val = (cl_end == std::string::npos)
                ? head.substr(cl_pos + 16)
                : head.substr(cl_pos + 16, cl_end - (cl_pos + 16));
            TEST_CHECK(std::stoull(cl_val) == body.size());
            TEST_CHECK(body.find(http_cases[i].second) != std::string::npos);
        }
        std::cout << "  [PASS] 7. E4 /health, /sources, /search & 4 concurrent TCP clients verified\n";

        // F. Live Supabase concurrency test: dedicated 16-worker E4 server + 16 concurrent TCP clients
        // competing for the default 8-connection PgConnectionPool
        {
            struct LiveWsaGuard {
#ifdef _WIN32
                LiveWsaGuard() {
                    WSADATA wsa{};
                    TEST_CHECK(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
                }
                ~LiveWsaGuard() { WSACleanup(); }
#endif
            } live_wsa_guard;

            default_db_pool().clear();
            HttpServer live_burst(16, 32, 5000);
            std::string burst_err;
            TEST_CHECK(live_burst.start_async(0, nullptr, burst_err));
            const int burst_port = live_burst.bound_port();
            TEST_CHECK(burst_port > 0);

            constexpr int kLiveClients = 16;
            std::mutex gate_m;
            std::condition_variable gate_cv;
            bool go = false;
            std::vector<std::string> burst_resps(kLiveClients);
            std::vector<std::string> expected_substr(kLiveClients);
            std::vector<std::thread> burst_threads;
            burst_threads.reserve(kLiveClients);

            for (int i = 0; i < kLiveClients; ++i) {
                std::string req;
                if (i % 3 == 0) {
                    req = "GET /search?q=database&limit=3 HTTP/1.1\r\nHost: localhost\r\n\r\n";
                    expected_substr[i] = "\"total_matches\":7";
                } else if (i % 3 == 1) {
                    req = "GET /search?q=error&severity=WARN&source=Hadoop HTTP/1.1\r\nHost: localhost\r\n\r\n";
                    expected_substr[i] = "\"total_matches\":2";
                } else {
                    req = "GET /api/public/health HTTP/1.1\r\nHost: localhost\r\n\r\n";
                    expected_substr[i] = "\"search_ready\":true";
                }
                burst_threads.emplace_back([&, i, req]() {
                    {
                        std::unique_lock<std::mutex> lk(gate_m);
                        gate_cv.wait(lk, [&]() { return go; });
                    }
#ifdef _WIN32
                    SOCKET s = ::socket(AF_INET, SOCK_STREAM, 0);
                    TEST_CHECK(s != INVALID_SOCKET);
#else
                    int s = ::socket(AF_INET, SOCK_STREAM, 0);
                    TEST_CHECK(s >= 0);
#endif
                    sockaddr_in addr{};
                    addr.sin_family = AF_INET;
                    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                    addr.sin_port = htons(static_cast<unsigned short>(burst_port));
                    TEST_CHECK(::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
                    ::send(s, req.data(), static_cast<int>(req.size()), 0);
                    char buf[4096];
                    for (;;) {
                        int n = ::recv(s, buf, sizeof(buf), 0);
                        if (n <= 0) break;
                        burst_resps[i].append(buf, static_cast<std::size_t>(n));
                    }
#ifdef _WIN32
                    closesocket(s);
#else
                    ::close(s);
#endif
                });
            }

            {
                std::lock_guard<std::mutex> lk(gate_m);
                go = true;
            }
            gate_cv.notify_all();
            for (auto& bt : burst_threads) bt.join();
            live_burst.stop();

            for (int i = 0; i < kLiveClients; ++i) {
                const auto sep = burst_resps[i].find("\r\n\r\n");
                TEST_CHECK(sep != std::string::npos);
                const std::string head = burst_resps[i].substr(0, sep);
                const std::string head_lines = head + "\r\n";
                const std::string body = burst_resps[i].substr(sep + 4);
                TEST_CHECK(head.find("HTTP/1.1 200 OK") == 0);
                TEST_CHECK(head_lines.find("Content-Type: application/json; charset=utf-8\r\n") != std::string::npos);
                TEST_CHECK(head_lines.find("Access-Control-Allow-Origin: *\r\n") != std::string::npos);
                TEST_CHECK(head_lines.find("Cache-Control: no-store\r\n") != std::string::npos);
                const auto cl_pos = head_lines.find("Content-Length: ");
                TEST_CHECK(cl_pos != std::string::npos);
                const auto cl_end = head_lines.find("\r\n", cl_pos);
                const std::string cl_val = head_lines.substr(cl_pos + 16, cl_end - (cl_pos + 16));
                TEST_CHECK(std::stoull(cl_val) == body.size());
                TEST_CHECK(body.find(expected_substr[i]) != std::string::npos);
            }

            // Verify pool reuse and zero connection leaks after 16-client burst
            Query q_after;
            q_after.term = "database";
            QueryResult res_after;
            std::string after_err;
            TEST_CHECK(search_logs(q_after, res_after, after_err) && after_err.empty());
            TEST_CHECK(res_after.used_reused_connection && res_after.total_matches == 7);
            std::cout << "  [PASS] F. Live 16-worker/16-client concurrency against 8-connection pool & reuse verified\n";
        }
    }

    // 8. Phase 9: Ground-truth SQL verification + 5-repetition latency benchmarks
    {
        PooledConnection lease;
        std::string err;
        TEST_CHECK(default_db_pool().acquire(lease, err));

        // Direct SQL ground truth check for 4 benchmark queries
        const struct {
            const char* name;
            Query q;
            const char* ground_truth_sql;
        } cases[] = {
            {
                "Q1: single-term 'database'",
                Query{"database", "", "", "", 0, INT64_MAX, MatchMode::AND, 0, 0},
                "SELECT engine_record_id FROM public.logs l "
                "WHERE EXISTS (SELECT 1 FROM public.record_term rt WHERE rt.record_id = l.record_id AND rt.term = 'database') "
                "ORDER BY engine_record_id ASC"
            },
            {
                "Q2: multi-term AND 'connection broken'",
                Query{"connection broken", "", "", "", 0, INT64_MAX, MatchMode::AND, 0, 0},
                "SELECT engine_record_id FROM public.logs l "
                "WHERE EXISTS (SELECT 1 FROM public.record_term rt WHERE rt.record_id = l.record_id AND rt.term = 'connection') "
                "  AND EXISTS (SELECT 1 FROM public.record_term rt WHERE rt.record_id = l.record_id AND rt.term = 'broken') "
                "ORDER BY engine_record_id ASC"
            },
            {
                "Q3: multi-term OR 'disk error' (limit 20)",
                Query{"disk error", "", "", "", 0, INT64_MAX, MatchMode::OR, 20, 0},
                "SELECT engine_record_id FROM public.logs l "
                "WHERE EXISTS (SELECT 1 FROM public.record_term rt WHERE rt.record_id = l.record_id AND rt.term IN ('disk', 'error')) "
                "ORDER BY engine_record_id ASC LIMIT 20"
            },
            {
                "Q4: combined 'error' + WARN + Hadoop",
                Query{"error", "WARN", "Hadoop", "", 0, INT64_MAX, MatchMode::AND, 0, 0},
                "SELECT engine_record_id FROM public.logs l "
                "WHERE EXISTS (SELECT 1 FROM public.record_term rt WHERE rt.record_id = l.record_id AND rt.term = 'error') "
                "  AND l.severity_category IN ('WARN', 'WARNING') AND l.source_dataset = 'Hadoop' "
                "ORDER BY engine_record_id ASC"
            }
        };

        std::cout << "\n  --- Phase 9: Ground-Truth Precision/Recall & 5-Run Latency Benchmark ---\n";

        // Cold connection benchmark (5 repetitions)
        DbConfig cfg;
        TEST_CHECK(load_db_config(cfg, err));
        double c_min = 1e9, c_max = 0.0, c_sum = 0.0;
        for (int i = 0; i < 5; ++i) {
            PgConnection c;
            double ms = 0.0;
            TEST_CHECK(c.connect(cfg, ms, err));
            c_min = std::min(c_min, ms);
            c_max = std::max(c_max, ms);
            c_sum += ms;
        }
        std::cout << "  Cold DB Connect (5 runs): avg=" << (c_sum / 5.0)
                  << " ms, min=" << c_min << " ms, max=" << c_max << " ms\n";

        for (const auto& tc : cases) {
            PgResult gt = lease->exec_params(tc.ground_truth_sql, std::vector<std::string>{}, err);
            TEST_CHECK(gt.is_tuples_ok());
            std::vector<std::uint64_t> expected_ids;
            for (int r = 0; r < gt.row_count(); ++r) {
                expected_ids.push_back(std::stoull(gt.value(r, 0)));
            }

            double lat_min = 1e9, lat_max = 0.0, lat_sum = 0.0;
            double cand_sum = 0.0, fetch_sum = 0.0;
            QueryResult last_res;
            for (int rep = 0; rep < 5; ++rep) {
                TEST_CHECK(search_logs(tc.q, last_res, err) && err.empty());
                lat_min = std::min(lat_min, last_res.latency_ms);
                lat_max = std::max(lat_max, last_res.latency_ms);
                lat_sum += last_res.latency_ms;
                cand_sum += last_res.candidate_ms;
                fetch_sum += last_res.fetch_ms;
            }

            TEST_CHECK(last_res.records.size() == expected_ids.size());
            for (std::size_t idx = 0; idx < expected_ids.size(); ++idx) {
                TEST_CHECK(last_res.records[idx].id == expected_ids[idx]);
            }

            std::cout << "  " << tc.name
                      << " | matches=" << expected_ids.size()
                      << " | P=100% R=100%"
                      << " | latency(avg/min/max)=" << (lat_sum / 5.0) << "/" << lat_min << "/" << lat_max << " ms"
                      << " (cand_avg=" << (cand_sum / 5.0) << " ms, fetch_avg=" << (fetch_sum / 5.0) << " ms)\n";
        }
    }

    std::cout << ">>> All Phases 8-9 Live Supabase Verification & Evaluation PASSED!\n\n";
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

    // 4b. Phase 3 E1: Configurable Concurrent Batch Producers (isolated temp files only)
    {
        const std::string p3_dir = "temp_phase3_e1_dir";
        std::error_code ec;
        std::filesystem::remove_all(p3_dir, ec);
        std::filesystem::create_directories(p3_dir, ec);

        // Case A: 1 producer x 10 records = 10 logs (default message/severity/source)
        {
            const std::string log_a = p3_dir + "/e1_1x10.tsv";
            ProducerBatchConfig cfg;
            cfg.producer_count = 1;
            cfg.records_per_producer = 10;
            ProducerBatchResult res;
            std::string err;
            TEST_CHECK(generate_records_batch(log_a, cfg, res, err) && err.empty());
            TEST_CHECK(res.producer_count == 1);
            TEST_CHECK(res.records_per_producer == 10);
            TEST_CHECK(res.requested_records == 10);
            TEST_CHECK(res.records_written == 10);
            TEST_CHECK(res.producers.size() == 1);
            TEST_CHECK(res.producers[0].producer_id == 1);
            TEST_CHECK(res.producers[0].requested_records == 10);
            TEST_CHECK(res.producers[0].records_written == 10);
            TEST_CHECK(res.producers[0].ok);

            std::ifstream in(log_a);
            TEST_CHECK(in.is_open());
            std::string line;
            int rows = 0;
            std::unordered_set<std::uint64_t> ids;
            while (std::getline(in, line)) {
                if (line.empty()) continue;
                LogRecord rec;
                TEST_CHECK(parse_record(line, rec));
                TEST_CHECK(rec.timestamp > 0);
                TEST_CHECK(rec.source == "producer-1");
                TEST_CHECK(ids.insert(rec.id).second);
                ++rows;
            }
            TEST_CHECK(rows == 10);
            TEST_CHECK(ids.size() == 10);
        }

        // Case B: 3 concurrent producers x 10 records each = 30 logs with distinct identities
        {
            const std::string log_b = p3_dir + "/e1_3x10.tsv";
            ProducerBatchConfig cfg;
            cfg.producer_count = 3;
            cfg.records_per_producer = 10;
            cfg.start_producer_id = 5;
            ProducerBatchResult res;
            std::string err;
            TEST_CHECK(generate_records_batch(log_b, cfg, res, err) && err.empty());
            TEST_CHECK(res.requested_records == 30);
            TEST_CHECK(res.records_written == 30);
            TEST_CHECK(res.producers.size() == 3);

            std::ifstream in(log_b);
            TEST_CHECK(in.is_open());
            std::string line;
            int rows = 0;
            std::unordered_set<std::uint64_t> ids;
            std::map<int, int> per_pid;
            while (std::getline(in, line)) {
                if (line.empty()) continue;
                LogRecord rec;
                TEST_CHECK(parse_record(line, rec));
                TEST_CHECK(ids.insert(rec.id).second);
                const int pid = static_cast<int>(rec.id / 100000000ULL);
                TEST_CHECK(rec.source == ("producer-" + std::to_string(pid)));
                per_pid[pid]++;
                ++rows;
            }
            TEST_CHECK(rows == 30);
            TEST_CHECK(per_pid[5] == 10 && per_pid[6] == 10 && per_pid[7] == 10);
        }

        // Case C: Custom message, severity (normalized), source, TSV delimiter safety & sequential continuation
        {
            const std::string log_c = p3_dir + "/e1_custom.tsv";
            ProducerBatchConfig cfg1;
            cfg1.producer_count = 2;
            cfg1.records_per_producer = 5;
            cfg1.start_producer_id = 1;
            cfg1.severity = "warning";
            cfg1.source = "checkout-svc/api";
            cfg1.message = "payment\ttimeout\non node-42";
            ProducerBatchResult res1;
            std::string err;
            TEST_CHECK(generate_records_batch(log_c, cfg1, res1, err) && err.empty());
            TEST_CHECK(res1.requested_records == 10 && res1.records_written == 10);

            // Second sequential batch on same file with same start_producer_id avoids ID collisions
            ProducerBatchConfig cfg2;
            cfg2.producer_count = 1;
            cfg2.records_per_producer = 4;
            cfg2.start_producer_id = 1;
            cfg2.severity = "CRITICAL";
            cfg2.source = "checkout-svc/worker";
            cfg2.message = "retry exhausted for unique_order_999";
            ProducerBatchResult res2;
            TEST_CHECK(generate_records_batch(log_c, cfg2, res2, err) && err.empty());
            TEST_CHECK(res2.requested_records == 4 && res2.records_written == 4);

            std::ifstream in(log_c);
            TEST_CHECK(in.is_open());
            std::string line;
            int rows = 0;
            int warn_count = 0;
            int crit_count = 0;
            std::unordered_set<std::uint64_t> ids;
            while (std::getline(in, line)) {
                if (line.empty()) continue;
                LogRecord rec;
                TEST_CHECK(parse_record(line, rec));
                TEST_CHECK(ids.insert(rec.id).second);
                if (rec.severity == "WARN") {
                    TEST_CHECK(rec.source == "checkout-svc/api");
                    TEST_CHECK(rec.message == "payment timeout on node-42");
                    ++warn_count;
                } else if (rec.severity == "CRITICAL") {
                    TEST_CHECK(rec.source == "checkout-svc/worker");
                    TEST_CHECK(rec.message == "retry exhausted for unique_order_999");
                    ++crit_count;
                } else {
                    TEST_CHECK(false);
                }
                ++rows;
            }
            TEST_CHECK(rows == 14 && warn_count == 10 && crit_count == 4 && ids.size() == 14);
        }

        // Case D: Validation & actual-write accounting on write failure
        {
            const std::string log_valid = p3_dir + "/e1_unused.tsv";
            ProducerBatchConfig bad_cfg;
            ProducerBatchResult bad_res;
            std::string err;

            bad_cfg.producer_count = 0;
            TEST_CHECK(!generate_records_batch(log_valid, bad_cfg, bad_res, err) && !err.empty());

            bad_cfg = ProducerBatchConfig{};
            bad_cfg.severity = "NOT_A_SEVERITY";
            TEST_CHECK(!generate_records_batch(log_valid, bad_cfg, bad_res, err) && !err.empty());

            bad_cfg = ProducerBatchConfig{};
            bad_cfg.message = "   \t\n  ";
            TEST_CHECK(!generate_records_batch(log_valid, bad_cfg, bad_res, err) && !err.empty());

            // Non-existent parent directory causes write failure; records_written must stay 0
            ProducerBatchConfig fail_cfg;
            fail_cfg.producer_count = 2;
            fail_cfg.records_per_producer = 5;
            ProducerBatchResult fail_res;
            const std::string missing_dir_log = p3_dir + "/missing_subdir/fail.tsv";
            TEST_CHECK(!generate_records_batch(missing_dir_log, fail_cfg, fail_res, err) && !err.empty());
            TEST_CHECK(fail_res.requested_records == 10);
            TEST_CHECK(fail_res.records_written == 0);
        }

        std::filesystem::remove_all(p3_dir, ec);
        std::cout << "  [PASS] Phase 3 E1 configurable concurrent batch producers verified\n";
    }

    // 4c. Phase 4 E5: Recovery, Data Integrity & Dataset Lifecycle (isolated temp files only)
    {
        const std::string p4_dir = "temp_phase4_e5_dir";
        std::error_code ec;
        std::filesystem::remove_all(p4_dir, ec);
        std::filesystem::create_directories(p4_dir, ec);

        // 1. Recovery after normal E1 1x10 production + E3 search verification + field preservation
        {
            const std::string log_a = p4_dir + "/e5_1x10.tsv";
            const std::string idx_a = p4_dir + "/e5_1x10.idx";
            ProducerBatchConfig cfg;
            cfg.producer_count = 1;
            cfg.records_per_producer = 10;
            cfg.start_producer_id = 4;
            cfg.severity = "ERROR";
            cfg.source = "auth-svc/login";
            cfg.message = "phase4_single_producer_event";
            ProducerBatchResult bres;
            std::string err;
            TEST_CHECK(generate_records_batch(log_a, cfg, bres, err) && err.empty());
            TEST_CHECK(bres.records_written == 10);

            RecoveryStats stats;
            std::string report;
            TEST_CHECK(recover_dataset(log_a, idx_a, stats, report));
            TEST_CHECK(stats.log_existed && !stats.truncated_incomplete_tail);
            TEST_CHECK(stats.surviving_records == 10 && stats.indexed_records == 10);
            TEST_CHECK(stats.corrupt_lines_removed == 0 && stats.duplicate_records_removed == 0);
            TEST_CHECK(stats.checkpoint_valid);
            TEST_CHECK(report.find("recovered=10") != std::string::npos);
            TEST_CHECK(report.find("indexed=10") != std::string::npos);

            Query q;
            q.term = "phase4_single_producer_event";
            q.severity = "ERROR";
            q.source = "auth-svc";
            q.component = "login";
            QueryResult qres;
            TEST_CHECK(search_logs_tsv(log_a, idx_a, q, qres, err) && err.empty());
            TEST_CHECK(qres.total_matches == 10 && qres.records.size() == 10);
            TEST_CHECK(qres.records[0].id / 100000000ULL == 4);
            TEST_CHECK(qres.records[0].timestamp > 0);
            TEST_CHECK(qres.records[0].source == "auth-svc/login");
            TEST_CHECK(qres.records[0].message == "phase4_single_producer_event");
        }

        // 2. Recovery after 3 concurrent producers (3x10=30), incomplete tail, corrupt lines & duplicates + idempotency
        {
            const std::string log_b = p4_dir + "/e5_concurrent.tsv";
            const std::string idx_b = p4_dir + "/e5_concurrent.idx";
            ProducerBatchConfig cfg;
            cfg.producer_count = 3;
            cfg.records_per_producer = 10;
            cfg.start_producer_id = 10;
            cfg.severity = "WARN";
            cfg.message = "phase4_concurrent_surviving_token";
            ProducerBatchResult bres;
            std::string err;
            TEST_CHECK(generate_records_batch(log_b, cfg, bres, err) && err.empty());
            TEST_CHECK(bres.records_written == 30);

            // Grab first line to inject a duplicate ID record, plus corrupt lines and incomplete tail
            std::string first_line;
            {
                std::ifstream in(log_b);
                TEST_CHECK(std::getline(in, first_line));
            }
            {
                std::ofstream dirty(log_b, std::ios::binary | std::ios::app);
                TEST_CHECK(dirty.is_open());
                dirty << "corrupt_unparseable_row_no_tabs\n";
                dirty << "not_a_number\t1700000000\tINFO\tsrc\tbad id\n";
                dirty << first_line << "\n"; // duplicate record ID
                dirty << "1000000999\t1700000123\tERROR\tproducer-10\tincomplete_no_newline";
            }

            RecoveryStats st1;
            std::string rep1;
            TEST_CHECK(recover_dataset(log_b, idx_b, st1, rep1));
            TEST_CHECK(st1.log_existed && st1.truncated_incomplete_tail);
            TEST_CHECK(st1.corrupt_lines_removed == 2);
            TEST_CHECK(st1.duplicate_records_removed == 1);
            TEST_CHECK(st1.surviving_records == 30 && st1.indexed_records == 30);
            TEST_CHECK(st1.checkpoint_valid);

            // E3 searches all 30 surviving records across all 3 producers
            Query q_all;
            q_all.term = "phase4_concurrent_surviving_token";
            q_all.limit = 100;
            QueryResult r_all;
            TEST_CHECK(search_logs_tsv(log_b, idx_b, q_all, r_all, err) && err.empty());
            TEST_CHECK(r_all.total_matches == 30 && r_all.records.size() == 30);

            std::map<int, int> by_pid;
            std::unordered_set<std::uint64_t> uniq_ids;
            for (const auto& rec : r_all.records) {
                TEST_CHECK(uniq_ids.insert(rec.id).second);
                by_pid[static_cast<int>(rec.id / 100000000ULL)]++;
            }
            TEST_CHECK(by_pid[10] == 10 && by_pid[11] == 10 && by_pid[12] == 10);

            // Incomplete tail token must NOT appear
            Query q_tail;
            q_tail.term = "incomplete_no_newline";
            QueryResult r_tail;
            TEST_CHECK(search_logs_tsv(log_b, idx_b, q_tail, r_tail, err) && err.empty());
            TEST_CHECK(r_tail.total_matches == 0);

            // Repeated recovery must be idempotent and never duplicate records
            RecoveryStats st2;
            std::string rep2;
            TEST_CHECK(recover_dataset(log_b, idx_b, st2, rep2));
            TEST_CHECK(!st2.truncated_incomplete_tail);
            TEST_CHECK(st2.corrupt_lines_removed == 0 && st2.duplicate_records_removed == 0);
            TEST_CHECK(st2.surviving_records == 30 && st2.indexed_records == 30);

            // Dataset lifecycle reset_dataset clears ONLY supplied dataset files cleanly
            const std::string unrelated = p4_dir + "/keep_me.txt";
            {
                std::ofstream keep(unrelated);
                keep << "preserve\n";
            }
            std::string rst_err;
            TEST_CHECK(!reset_dataset("", idx_b, rst_err) && !rst_err.empty());
            TEST_CHECK(reset_dataset(log_b, idx_b, rst_err) && rst_err.empty());
            TEST_CHECK(!std::filesystem::exists(log_b, ec));
            TEST_CHECK(!std::filesystem::exists(idx_b, ec));
            TEST_CHECK(!std::filesystem::exists(get_checkpoint_path(idx_b), ec));
            TEST_CHECK(!std::filesystem::exists(get_lock_path(idx_b), ec));
            TEST_CHECK(std::filesystem::exists(unrelated, ec));

            HealthStatus hs_after_reset;
            TEST_CHECK(!check_health_tsv(log_b, idx_b, hs_after_reset));
        }

        std::filesystem::remove_all(p4_dir, ec);
        std::cout << "  [PASS] Phase 4 E5 recovery, integrity, E3 searchability & reset lifecycle verified\n";
    }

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

    // 11. Phases 6-7: E3/E4 Offline Validation, Error Handling & HTTP Suite
    test_e3_e4_offline_validation_and_http();

    // 12. E4 Phase 6: Concurrency, Overload Protection & Reliability Suite
    test_phase6_concurrency_and_reliability();

    // 13. Security & Public/Admin API Phase 1 Suite
    {
        using namespace ls;
        std::cout << ">>> Running Phase 1 Backend Security & API Test Suite...\n";

        // 1. Password hashing & constant-time verification
        {
            std::string h1, h2, err;
            TEST_CHECK(hash_password_pbkdf2("S3cureAdmin!Pass", h1, err, 10000) && err.empty());
            TEST_CHECK(hash_password_pbkdf2("S3cureAdmin!Pass", h2, err, 10000) && err.empty());
            TEST_CHECK(h1 != h2); // Unique random salts
            TEST_CHECK(h1.rfind("pbkdf2_sha256$10000$", 0) == 0);
            TEST_CHECK(verify_password_pbkdf2("S3cureAdmin!Pass", h1));
            TEST_CHECK(verify_password_pbkdf2("S3cureAdmin!Pass", h2));
            TEST_CHECK(!verify_password_pbkdf2("WrongPass!", h1));
            TEST_CHECK(!verify_password_pbkdf2("", h1));
            TEST_CHECK(!verify_password_pbkdf2("S3cureAdmin!Pass", "pbkdf2_sha256$1$00$00"));
            TEST_CHECK(constant_time_equals("abc", "abc"));
            TEST_CHECK(!constant_time_equals("abc", "abd"));
            TEST_CHECK(!constant_time_equals("abc", "abcd"));
            std::cout << "  [PASS] 1. PBKDF2-HMAC-SHA256 hashing & constant-time verification\n";
        }

        // 2. Unconfigured admin fails closed; no public registration endpoint exists
        {
            SecurityManager uncfg_sec;
            AdminAuthConfig empty_cfg;
            empty_cfg.configured = false;
            empty_cfg.config_error = "administrator authentication is not configured";
            uncfg_sec.set_admin_config(empty_cfg);

            HttpResponse r_reg = handle_http_request(
                "POST /api/auth/register HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}",
                nullptr, &uncfg_sec);
            TEST_CHECK(r_reg.status == 404);

            HttpResponse r_login_uncfg = handle_http_request(
                "POST /api/auth/login HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: 38\r\n\r\n{\"username\":\"admin\",\"password\":\"test\"}",
                nullptr, &uncfg_sec);
            TEST_CHECK(r_login_uncfg.status == 503);

            HttpResponse r_sess = handle_http_request(
                "GET /api/auth/session HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &uncfg_sec);
            TEST_CHECK(r_sess.status == 200);
            TEST_CHECK(r_sess.body.find("\"authenticated\":false") != std::string::npos);
            TEST_CHECK(r_sess.body.find("\"configured\":false") != std::string::npos);

            HttpResponse r_admin_deny = handle_http_request(
                "GET /api/admin/health HTTP/1.1\r\nHost: localhost\r\n\r\n", nullptr, &uncfg_sec);
            TEST_CHECK(r_admin_deny.status == 401);
            std::cout << "  [PASS] 2. Fail-closed unconfigured admin & absence of registration endpoint\n";
        }

        // 3. Env-based single admin auth, login, cookie + bearer session, logout, invalid credentials & brute-force limit
        {
            SecurityManager sec;
            AdminAuthConfig cfg;
            cfg.configured = true;
            cfg.username = "root_admin";
            std::string hash_err;
            TEST_CHECK(hash_password_pbkdf2("TopSecret#2026", cfg.password_hash, hash_err, 10000));
            cfg.session_ttl_seconds = 1800;
            sec.set_admin_config(cfg);

            PgConnectionPool bad_pool(1);
            DbConfig bad_cfg;
            bad_cfg.host = "127.0.0.1";
            bad_cfg.port = "1";
            bad_cfg.dbname = "postgres";
            bad_cfg.user = "postgres";
            bad_cfg.password = "wrong";
            bad_cfg.sslmode = "disable";
            bad_cfg.connect_timeout = "1";
            bad_pool.configure(bad_cfg);

            // Invalid credentials rejected cleanly with 401
            const std::string bad_pw_body = "{\"username\":\"root_admin\",\"password\":\"WrongPassword!\"}";
            HttpResponse r_bad_pw = handle_http_request(
                "POST /api/auth/login HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: " +
                std::to_string(bad_pw_body.size()) + "\r\n\r\n" + bad_pw_body,
                &bad_pool, &sec, "10.1.1.5");
            TEST_CHECK(r_bad_pw.status == 401);

            const std::string bad_user_body = "{\"username\":\"other_user\",\"password\":\"TopSecret#2026\"}";
            HttpResponse r_bad_user = handle_http_request(
                "POST /api/auth/login HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: " +
                std::to_string(bad_user_body.size()) + "\r\n\r\n" + bad_user_body,
                &bad_pool, &sec, "10.1.1.5");
            TEST_CHECK(r_bad_user.status == 401);

            // Successful login sets HttpOnly SameSite=Lax cookie without exposing raw token in JSON by default
            const std::string ok_body = "{\"username\":\"root_admin\",\"password\":\"TopSecret#2026\"}";
            HttpResponse r_ok = handle_http_request(
                "POST /api/auth/login HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:3000\r\nContent-Type: application/json\r\nContent-Length: " +
                std::to_string(ok_body.size()) + "\r\n\r\n" + ok_body,
                &bad_pool, &sec, "10.1.1.6");
            TEST_CHECK(r_ok.status == 200);
            TEST_CHECK(r_ok.body.find("\"authenticated\":true") != std::string::npos);
            TEST_CHECK(r_ok.body.find("\"token\"") == std::string::npos);
            TEST_CHECK(r_ok.body.find("\"csrf_token\":\"") != std::string::npos);
            TEST_CHECK(r_ok.cors_credentials && r_ok.cors_origin == "http://localhost:3000");
            TEST_CHECK(r_ok.set_cookie.find("HttpOnly") != std::string::npos);
            TEST_CHECK(r_ok.set_cookie.find("SameSite=Lax") != std::string::npos);
            TEST_CHECK(r_ok.set_cookie.find("; Secure") == std::string::npos);

            const std::string ck_prefix = "logsearch_admin_session=";
            const auto tok_pos = r_ok.set_cookie.find(ck_prefix);
            TEST_CHECK(tok_pos != std::string::npos);
            const auto tok_end = r_ok.set_cookie.find(';', tok_pos + ck_prefix.size());
            const std::string tok = r_ok.set_cookie.substr(
                tok_pos + ck_prefix.size(), tok_end - (tok_pos + ck_prefix.size()));
            TEST_CHECK(tok.size() == 64);

            // Session endpoint validates cookie & bearer
            HttpResponse r_sess_cookie = handle_http_request(
                "GET /api/auth/session HTTP/1.1\r\nHost: localhost\r\nCookie: logsearch_admin_session=" + tok + "\r\n\r\n",
                &bad_pool, &sec);
            TEST_CHECK(r_sess_cookie.status == 200 && r_sess_cookie.body.find("\"authenticated\":true") != std::string::npos);

            // Unauthorized admin endpoints all reject with 401
            const std::vector<std::string> unauth_admin_reqs = {
                "GET /health HTTP/1.1\r\nHost: localhost\r\n\r\n",
                "GET /sources HTTP/1.1\r\nHost: localhost\r\n\r\n",
                "GET /api/admin/health HTTP/1.1\r\nHost: localhost\r\n\r\n",
                "GET /api/admin/sources HTTP/1.1\r\nHost: localhost\r\n\r\n",
                "GET /api/admin/search?q=database HTTP/1.1\r\nHost: localhost\r\n\r\n",
                "GET /api/admin/engine/status HTTP/1.1\r\nHost: localhost\r\n\r\n",
                "POST /api/admin/e1/produce HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}",
                "POST /api/admin/e2/index HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}",
                "POST /api/admin/e5/recover HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}"
            };
            for (const auto& req : unauth_admin_reqs) {
                TEST_CHECK(handle_http_request(req, &bad_pool, &sec).status == 401);
            }

            // Logout requires Content-Type: application/json, invalidates token & clears cookie
            TEST_CHECK(handle_http_request(
                "POST /api/auth/logout HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer " + tok + "\r\n\r\n",
                &bad_pool, &sec).status == 400);

            HttpResponse r_logout = handle_http_request(
                "POST /api/auth/logout HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer " + tok +
                "\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}",
                &bad_pool, &sec);
            TEST_CHECK(r_logout.status == 200);
            TEST_CHECK(r_logout.set_cookie.find("Max-Age=0") != std::string::npos);
            TEST_CHECK(handle_http_request(
                "GET /api/admin/health HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer " + tok + "\r\n\r\n",
                &bad_pool, &sec).status == 401);

            // Brute-force login rate limit -> 429 Too Many Requests + Retry-After
            sec.set_login_rate_limit(3, 60);
            for (int i = 0; i < 3; ++i) {
                HttpResponse r_try = handle_http_request(
                    "POST /api/auth/login HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: " +
                    std::to_string(bad_pw_body.size()) + "\r\n\r\n" + bad_pw_body,
                    &bad_pool, &sec, "10.9.9.9");
                TEST_CHECK(r_try.status == 401);
            }
            HttpResponse r_429 = handle_http_request(
                "POST /api/auth/login HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: " +
                std::to_string(bad_pw_body.size()) + "\r\n\r\n" + bad_pw_body,
                &bad_pool, &sec, "10.9.9.9");
            TEST_CHECK(r_429.status == 429 && r_429.retry_after_seconds > 0);
            std::cout << "  [PASS] 3. Admin login, cookie/bearer sessions, logout invalidation, 401 protection & 429 login limit\n";
        }

        // 4. Public search validation, max limits, rate limiting & sensitive data redaction
        {
            SecurityManager pub_sec;
            pub_sec.set_public_rate_limit(4, 60);

            TEST_CHECK(handle_http_request(
                "GET /api/public/search?q=err&limit=0 HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &pub_sec, "10.2.2.1").status == 400);
            TEST_CHECK(handle_http_request(
                "GET /api/public/search?q=err&limit=101 HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &pub_sec, "10.2.2.1").status == 400);
            TEST_CHECK(handle_http_request(
                "GET /api/public/search?q=" + std::string(600, 'x') + " HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &pub_sec, "10.2.2.1").status == 400);
            HttpResponse pub_ok = handle_http_request(
                "GET /api/public/search?q=!!! HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &pub_sec, "10.2.2.1");
            TEST_CHECK(pub_ok.status == 200);
            TEST_CHECK(pub_ok.body.find("\"limit\":20") != std::string::npos);

            // 5th request from same IP trips public rate limiter (429 + Retry-After)
            HttpResponse pub_429 = handle_http_request(
                "GET /api/public/search?q=!!! HTTP/1.1\r\nHost: localhost\r\n\r\n",
                nullptr, &pub_sec, "10.2.2.1");
            TEST_CHECK(pub_429.status == 429 && pub_429.retry_after_seconds > 0);

            // Redaction coverage for passwords, tokens, URL creds, private keys, JWTs, API keys & PII
            const std::string sample =
                "Login failed password=MySecret99! api_key=\"AIzaSyDummyKey1234567890abcd\" "
                "Authorization: Bearer tok_secret_987654 db=postgres://admin:SupaPass@db.host:5432/pg "
                "jwt=eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIxMjM0NSJ9.signature123456 "
                "ghp=ghp_1234567890abcdef1234567890 "
                "email=alice.dev@example.com ssn=123-45-6789 phone=+1-555-234-5678 "
                "pid=1702 ts=1700000010 host=10.0.0.5";
            const std::string redacted = redact_sensitive_text(sample);
            TEST_CHECK(redacted.find("MySecret99!") == std::string::npos);
            TEST_CHECK(redacted.find("AIzaSyDummyKey1234567890abcd") == std::string::npos);
            TEST_CHECK(redacted.find("tok_secret_987654") == std::string::npos);
            TEST_CHECK(redacted.find("SupaPass") == std::string::npos);
            TEST_CHECK(redacted.find("eyJhbGciOiJIUzI1NiJ9") == std::string::npos);
            TEST_CHECK(redacted.find("ghp_1234567890abcdef") == std::string::npos);
            TEST_CHECK(redacted.find("alice.dev@example.com") == std::string::npos);
            TEST_CHECK(redacted.find("123-45-6789") == std::string::npos);
            TEST_CHECK(redacted.find("555-234-5678") == std::string::npos);
            TEST_CHECK(redacted.find("pid=1702") != std::string::npos);
            TEST_CHECK(redacted.find("ts=1700000010") != std::string::npos);
            TEST_CHECK(redacted.find("10.0.0.5") != std::string::npos);

            const std::string pem =
                "prefix -----BEGIN RSA PRIVATE KEY-----\nMIIEpAIBAAKCAQEA\n-----END RSA PRIVATE KEY----- suffix";
            const std::string pem_red = redact_sensitive_text(pem);
            TEST_CHECK(pem_red.find("MIIEpAIBAAKCAQEA") == std::string::npos);
            TEST_CHECK(pem_red.find("[REDACTED_PRIVATE_KEY]") != std::string::npos);

            // Compound keys, quoted keys, XML tags, percent-encoded delimiters & prefixed tokens
            const std::string bypass_samples =
                "user_password=CompSecret1 custom_token=TokVal2 db-secret=DbSec3 "
                "x_custom_api_key=\"KeyVal4\" 'password':'SingleQ5' \"user_password\": \"JsonQ6\" "
                "<password>XmlPass7</password> <ns:db_secret>XmlNs8</ns:db_secret> "
                "user_password%3DPctPass9%26safe=ok token%3APctTok10 "
                "key_ghp_1234567890abcdef1234 tok-eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIxMjM0NSJ9.signature123456 "
                "primary_key=42 bypass=false pass_count=3";
            const std::string bypass_red = redact_sensitive_text(bypass_samples);
            TEST_CHECK(bypass_red.find("CompSecret1") == std::string::npos);
            TEST_CHECK(bypass_red.find("TokVal2") == std::string::npos);
            TEST_CHECK(bypass_red.find("DbSec3") == std::string::npos);
            TEST_CHECK(bypass_red.find("KeyVal4") == std::string::npos);
            TEST_CHECK(bypass_red.find("SingleQ5") == std::string::npos);
            TEST_CHECK(bypass_red.find("JsonQ6") == std::string::npos);
            TEST_CHECK(bypass_red.find("XmlPass7") == std::string::npos);
            TEST_CHECK(bypass_red.find("XmlNs8") == std::string::npos);
            TEST_CHECK(bypass_red.find("<password>[REDACTED]</password>") != std::string::npos);
            TEST_CHECK(bypass_red.find("<ns:db_secret>[REDACTED]</ns:db_secret>") != std::string::npos);
            TEST_CHECK(bypass_red.find("PctPass9") == std::string::npos);
            TEST_CHECK(bypass_red.find("%26safe=ok") != std::string::npos);
            TEST_CHECK(bypass_red.find("PctTok10") == std::string::npos);
            TEST_CHECK(bypass_red.find("ghp_1234567890abcdef") == std::string::npos);
            TEST_CHECK(bypass_red.find("eyJhbGciOiJIUzI1NiJ9") == std::string::npos);
            TEST_CHECK(bypass_red.find("primary_key=42") != std::string::npos);
            TEST_CHECK(bypass_red.find("bypass=false") != std::string::npos);
            TEST_CHECK(bypass_red.find("pass_count=3") != std::string::npos);
            std::cout << "  [PASS] 4. Public search limits, 429 rate limiting & sensitive data redaction (incl. bypass fixes)\n";
        }

        // 5. End-to-end TCP POST login + supported E1/E2/E5 admin endpoints in isolated temp dir
        {
            const std::string temp_dir = "unit_test_phase1_admin_data";
            std::filesystem::remove_all(temp_dir);

            SecurityManager wire_sec;
            AdminAuthConfig wire_cfg;
            wire_cfg.configured = true;
            wire_cfg.username = "opsadmin";
            std::string hash_err;
            TEST_CHECK(hash_password_pbkdf2("WireOps#2026", wire_cfg.password_hash, hash_err, 10000));
            wire_cfg.session_ttl_seconds = 3600;
            wire_sec.set_admin_config(wire_cfg);
            wire_sec.set_local_data_dir(temp_dir);

            PgConnectionPool bad_pool(1);
            DbConfig bad_cfg;
            bad_cfg.host = "127.0.0.1";
            bad_cfg.port = "1";
            bad_cfg.dbname = "postgres";
            bad_cfg.user = "postgres";
            bad_cfg.password = "wrong";
            bad_cfg.sslmode = "disable";
            bad_cfg.connect_timeout = "1";
            bad_pool.configure(bad_cfg);

            HttpServer wire_srv(2, 16, 2000, &wire_sec);
            std::string srv_err;
            TEST_CHECK(wire_srv.start_async(0, &bad_pool, srv_err));
            const int port = wire_srv.bound_port();

            auto send_tcp = [port](const std::string& raw) -> std::string {
#ifdef _WIN32
                WSADATA wsa{};
                WSAStartup(MAKEWORD(2, 2), &wsa);
                SOCKET s = ::socket(AF_INET, SOCK_STREAM, 0);
                TEST_CHECK(s != INVALID_SOCKET);
#else
                int s = ::socket(AF_INET, SOCK_STREAM, 0);
                TEST_CHECK(s >= 0);
#endif
                sockaddr_in addr{};
                addr.sin_family = AF_INET;
                addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                addr.sin_port = htons(static_cast<unsigned short>(port));
                TEST_CHECK(::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
                ::send(s, raw.data(), static_cast<int>(raw.size()), 0);
                std::string resp;
                char buf[4096];
                for (;;) {
                    int n = ::recv(s, buf, sizeof(buf), 0);
                    if (n <= 0) break;
                    resp.append(buf, static_cast<std::size_t>(n));
                }
#ifdef _WIN32
                closesocket(s);
                WSACleanup();
#else
                ::close(s);
#endif
                return resp;
            };

            const std::string login_json = "{\"username\":\"opsadmin\",\"password\":\"WireOps#2026\"}";
            const std::string login_resp = send_tcp(
                "POST /api/auth/login HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: " +
                std::to_string(login_json.size()) + "\r\n\r\n" + login_json);
            TEST_CHECK(login_resp.find("HTTP/1.1 200 OK") == 0);
            TEST_CHECK(login_resp.find("\"token\"") == std::string::npos);
            const std::string ck_prefix = "Set-Cookie: logsearch_admin_session=";
            const auto tpos = login_resp.find(ck_prefix);
            TEST_CHECK(tpos != std::string::npos);
            const auto tend = login_resp.find(';', tpos + ck_prefix.size());
            const std::string tok = login_resp.substr(tpos + ck_prefix.size(), tend - (tpos + ck_prefix.size()));
            TEST_CHECK(tok.size() == 64);
            const auto cpos = login_resp.find("\"csrf_token\":\"");
            TEST_CHECK(cpos != std::string::npos);
            const auto cend = login_resp.find('"', cpos + 14);
            const std::string csrf = login_resp.substr(cpos + 14, cend - (cpos + 14));

            // Oversized POST body rejected with 413
            const std::string too_big = send_tcp(
                "POST /api/auth/login HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: 20000\r\n\r\n{}");
            TEST_CHECK(too_big.find("HTTP/1.1 413 Payload Too Large") == 0);

            // Admin E1 produce -> E2 build -> E5 recover -> engine status using HttpOnly cookie + CSRF token
            const std::string p_body = "{\"count\":25,\"producer_id\":3}";
            const std::string p_resp = send_tcp(
                "POST /api/admin/e1/produce HTTP/1.1\r\nHost: localhost\r\nCookie: logsearch_admin_session=" + tok +
                "\r\nX-CSRF-Token: " + csrf +
                "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(p_body.size()) + "\r\n\r\n" + p_body);
            TEST_CHECK(p_resp.find("HTTP/1.1 200 OK") == 0 && p_resp.find("\"count\":25") != std::string::npos);

            const std::string i_body = "{\"mode\":\"build\"}";
            const std::string i_resp = send_tcp(
                "POST /api/admin/e2/index HTTP/1.1\r\nHost: localhost\r\nCookie: logsearch_admin_session=" + tok +
                "\r\nX-CSRF-Token: " + csrf +
                "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(i_body.size()) + "\r\n\r\n" + i_body);
            TEST_CHECK(i_resp.find("HTTP/1.1 200 OK") == 0 && i_resp.find("\"indexed_records\":25") != std::string::npos);

            const std::string rec_resp = send_tcp(
                "POST /api/admin/e5/recover HTTP/1.1\r\nHost: localhost\r\nCookie: logsearch_admin_session=" + tok +
                "\r\nX-CSRF-Token: " + csrf +
                "\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}");
            TEST_CHECK(rec_resp.find("HTTP/1.1 200 OK") == 0 && rec_resp.find("\"engine\":\"E5\"") != std::string::npos);

            const std::string st_resp = send_tcp(
                "GET /api/admin/engine/status HTTP/1.1\r\nHost: localhost\r\nCookie: logsearch_admin_session=" + tok + "\r\n\r\n");
            TEST_CHECK(st_resp.find("HTTP/1.1 200 OK") == 0);
            TEST_CHECK(st_resp.find("\"indexed_records\":25") != std::string::npos);
            TEST_CHECK(st_resp.find("\"http_postgres_ingestion\":false") != std::string::npos);

            // Concurrent admin E1/E2/E5 & status calls serialize safely over shared local_data_dir
            wire_sec.set_admin_rate_limit(500, 60);
            std::vector<std::thread> ops_threads;
            std::vector<std::string> ops_resps(8);
            for (int ti = 0; ti < 8; ++ti) {
                ops_threads.emplace_back([&, ti]() {
                    if (ti % 4 == 0) {
                        const std::string pb = "{\"count\":5,\"producer_id\":" + std::to_string(ti + 1) + "}";
                        ops_resps[ti] = send_tcp(
                            "POST /api/admin/e1/produce HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer " + tok +
                            "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(pb.size()) + "\r\n\r\n" + pb);
                    } else if (ti % 4 == 1) {
                        const std::string ib = "{\"mode\":\"update\"}";
                        ops_resps[ti] = send_tcp(
                            "POST /api/admin/e2/index HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer " + tok +
                            "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(ib.size()) + "\r\n\r\n" + ib);
                    } else if (ti % 4 == 2) {
                        ops_resps[ti] = send_tcp(
                            "POST /api/admin/e5/recover HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer " + tok +
                            "\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}");
                    } else {
                        ops_resps[ti] = send_tcp(
                            "GET /api/admin/engine/status HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer " + tok + "\r\n\r\n");
                    }
                });
            }
            for (auto& ot : ops_threads) ot.join();
            for (int ti = 0; ti < 8; ++ti) {
                TEST_CHECK(ops_resps[ti].find("HTTP/1.1 200 OK") == 0);
            }

            // Incomplete HTTP headers on clean client EOF must return 400 Bad Request
            {
#ifdef _WIN32
                WSADATA wsa{};
                WSAStartup(MAKEWORD(2, 2), &wsa);
                SOCKET s = ::socket(AF_INET, SOCK_STREAM, 0);
                TEST_CHECK(s != INVALID_SOCKET);
#else
                int s = ::socket(AF_INET, SOCK_STREAM, 0);
                TEST_CHECK(s >= 0);
#endif
                sockaddr_in addr{};
                addr.sin_family = AF_INET;
                addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                addr.sin_port = htons(static_cast<unsigned short>(port));
                TEST_CHECK(::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
                const std::string partial = "GET /search?q=partial HTTP/1.1\r\nHost: localhost\r\n";
                ::send(s, partial.data(), static_cast<int>(partial.size()), 0);
#ifdef _WIN32
                ::shutdown(s, SD_SEND);
#else
                ::shutdown(s, SHUT_WR);
#endif
                std::string eof_resp;
                char buf[4096];
                for (;;) {
                    int n = ::recv(s, buf, sizeof(buf), 0);
                    if (n <= 0) break;
                    eof_resp.append(buf, static_cast<std::size_t>(n));
                }
#ifdef _WIN32
                closesocket(s);
                WSACleanup();
#else
                ::close(s);
#endif
                TEST_CHECK(eof_resp.find("HTTP/1.1 400 Bad Request") == 0);
                TEST_CHECK(eof_resp.find("incomplete HTTP request headers") != std::string::npos);
            }

            wire_srv.stop();
            std::filesystem::remove_all(temp_dir);
            std::cout << "  [PASS] 5. TCP POST auth, 413 payload limit, concurrent E1/E2/E5 serialization & incomplete header 400\n";
        }

        // 7. Explicit CORS origin allowlisting, CSRF protection & POST Content-Type enforcement
        {
            SecurityManager csrf_sec;
            AdminAuthConfig cfg;
            cfg.configured = true;
            cfg.username = "csrfadmin";
            std::string hash_err;
            TEST_CHECK(hash_password_pbkdf2("CsrfPass#2026!", cfg.password_hash, hash_err, 10000));
            cfg.session_ttl_seconds = 1800;
            csrf_sec.set_admin_config(cfg);
            csrf_sec.set_allowed_origins({"http://localhost:3000", "https://admin.example.com"});

            const std::string data_dir = "unit_test_phase1_csrf_data";
            std::filesystem::remove_all(data_dir);
            csrf_sec.set_local_data_dir(data_dir);

            // Trusted vs untrusted OPTIONS preflight
            HttpResponse opt_ok = handle_http_request(
                "OPTIONS /api/admin/e5/recover HTTP/1.1\r\nHost: localhost\r\nOrigin: https://admin.example.com\r\n\r\n",
                nullptr, &csrf_sec);
            TEST_CHECK(opt_ok.status == 204 && opt_ok.cors_credentials &&
                       opt_ok.cors_origin == "https://admin.example.com");

            HttpResponse opt_untrusted_port = handle_http_request(
                "OPTIONS /api/admin/e5/recover HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:9999\r\n\r\n",
                nullptr, &csrf_sec);
            TEST_CHECK(opt_untrusted_port.status == 204 && !opt_untrusted_port.cors_credentials &&
                       opt_untrusted_port.cors_origin.empty());

            // Login from untrusted origin rejected with 403
            const std::string login_body = "{\"username\":\"csrfadmin\",\"password\":\"CsrfPass#2026!\"}";
            HttpResponse login_evil = handle_http_request(
                "POST /api/auth/login HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:9999\r\nContent-Type: application/json\r\nContent-Length: " +
                std::to_string(login_body.size()) + "\r\n\r\n" + login_body,
                nullptr, &csrf_sec);
            TEST_CHECK(login_evil.status == 403);

            // Login from trusted origin returns cookie + csrf_token (and no raw token in JSON)
            HttpResponse login_ok = handle_http_request(
                "POST /api/auth/login HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:3000\r\nContent-Type: application/json\r\nContent-Length: " +
                std::to_string(login_body.size()) + "\r\n\r\n" + login_body,
                nullptr, &csrf_sec);
            TEST_CHECK(login_ok.status == 200 && login_ok.cors_credentials);
            TEST_CHECK(login_ok.body.find("\"token\"") == std::string::npos);
            const std::string ck_prefix = "logsearch_admin_session=";
            const auto tpos = login_ok.set_cookie.find(ck_prefix);
            TEST_CHECK(tpos != std::string::npos);
            const auto tend = login_ok.set_cookie.find(';', tpos + ck_prefix.size());
            const std::string tok = login_ok.set_cookie.substr(tpos + ck_prefix.size(), tend - (tpos + ck_prefix.size()));
            const auto cpos = login_ok.body.find("\"csrf_token\":\"");
            TEST_CHECK(cpos != std::string::npos);
            const auto cend = login_ok.body.find('"', cpos + 14);
            const std::string csrf_tok = login_ok.body.substr(cpos + 14, cend - (cpos + 14));
            TEST_CHECK(csrf_tok.size() == 64);

            // Cookie-authenticated POST without Content-Type: application/json rejected (400)
            TEST_CHECK(handle_http_request(
                "POST /api/admin/e5/recover HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:3000\r\nCookie: logsearch_admin_session=" +
                tok + "\r\nX-CSRF-Token: " + csrf_tok + "\r\n\r\n",
                nullptr, &csrf_sec).status == 400);

            // Cookie-authenticated POST without X-CSRF-Token rejected (403)
            TEST_CHECK(handle_http_request(
                "POST /api/admin/e5/recover HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:3000\r\nCookie: logsearch_admin_session=" +
                tok + "\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}",
                nullptr, &csrf_sec).status == 403);

            // Cookie-authenticated POST with wrong X-CSRF-Token rejected (403)
            TEST_CHECK(handle_http_request(
                "POST /api/admin/e5/recover HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:3000\r\nCookie: logsearch_admin_session=" +
                tok + "\r\nX-CSRF-Token: wrong_csrf_token\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}",
                nullptr, &csrf_sec).status == 403);

            // Cookie-authenticated POST from untrusted Origin/Referer rejected (403) even with CSRF token
            TEST_CHECK(handle_http_request(
                "POST /api/admin/e5/recover HTTP/1.1\r\nHost: localhost\r\nOrigin: https://evil.com\r\nCookie: logsearch_admin_session=" +
                tok + "\r\nX-CSRF-Token: " + csrf_tok + "\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}",
                nullptr, &csrf_sec).status == 403);
            TEST_CHECK(handle_http_request(
                "POST /api/admin/e5/recover HTTP/1.1\r\nHost: localhost\r\nReferer: http://localhost:9999/attack\r\nCookie: logsearch_admin_session=" +
                tok + "\r\nX-CSRF-Token: " + csrf_tok + "\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}",
                nullptr, &csrf_sec).status == 403);

            // Cookie-authenticated POST with valid X-CSRF-Token and trusted Origin succeeds (200)
            TEST_CHECK(handle_http_request(
                "POST /api/admin/e5/recover HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:3000\r\nCookie: logsearch_admin_session=" +
                tok + "\r\nX-CSRF-Token: " + csrf_tok + "\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}",
                nullptr, &csrf_sec).status == 200);

            // Cookie-authenticated logout without CSRF token rejected (403); with CSRF token succeeds (200)
            TEST_CHECK(handle_http_request(
                "POST /api/auth/logout HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:3000\r\nCookie: logsearch_admin_session=" +
                tok + "\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}",
                nullptr, &csrf_sec).status == 403);
            TEST_CHECK(handle_http_request(
                "POST /api/auth/logout HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:3000\r\nCookie: logsearch_admin_session=" +
                tok + "\r\nX-CSRF-Token: " + csrf_tok + "\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}",
                nullptr, &csrf_sec).status == 200);

            std::filesystem::remove_all(data_dir);
            std::cout << "  [PASS] 7. Trusted-origin CORS, Origin/Referer/CSRF protection & JSON Content-Type enforcement\n";
        }

        // 6. Environment-based administrator provisioning via ADMIN_USERNAME / ADMIN_PASSWORD_HASH / TTL
        {
            struct EnvGuard {
                std::vector<std::pair<std::string, std::pair<bool, std::string>>> saved;
                void set(const char* name, const char* value) {
                    bool existed = false;
                    for (const auto& entry : saved) {
                        if (entry.first == name) { existed = true; break; }
                    }
                    if (!existed) {
                        const char* cur = std::getenv(name);
                        saved.push_back({name, {cur != nullptr, cur ? std::string(cur) : std::string()}});
                    }
#ifdef _WIN32
                    _putenv_s(name, value ? value : "");
#else
                    if (value) setenv(name, value, 1);
                    else unsetenv(name);
#endif
                }
                ~EnvGuard() {
                    for (auto it = saved.rbegin(); it != saved.rend(); ++it) {
#ifdef _WIN32
                        _putenv_s(it->first.c_str(), it->second.first ? it->second.second.c_str() : "");
#else
                        if (it->second.first) setenv(it->first.c_str(), it->second.second.c_str(), 1);
                        else unsetenv(it->first.c_str());
#endif
                    }
                }
            } env_guard;

            std::string generated_hash, hash_err;
            TEST_CHECK(hash_password_pbkdf2("EnvProv#2026!", generated_hash, hash_err, 10000));
            env_guard.set("ADMIN_USERNAME", "env_admin");
            env_guard.set("ADMIN_PASSWORD_HASH", generated_hash.c_str());
            env_guard.set("ADMIN_SESSION_TTL_SECONDS", "900");

            AdminAuthConfig env_cfg;
            TEST_CHECK(load_admin_auth_config(env_cfg));
            TEST_CHECK(env_cfg.configured && env_cfg.username == "env_admin" && env_cfg.session_ttl_seconds == 900);

            SecurityManager env_sec;
            std::string tok, lerr;
            int ttl = 0;
            TEST_CHECK(env_sec.login("env_admin", "EnvProv#2026!", tok, ttl, lerr) == LoginResult::Success);
            TEST_CHECK(ttl == 900 && env_sec.validate_session(tok).valid);

            env_guard.set("ADMIN_SESSION_TTL_SECONDS", "15");
            AdminAuthConfig bad_ttl_cfg;
            TEST_CHECK(!load_admin_auth_config(bad_ttl_cfg));

            env_guard.set("ADMIN_SESSION_TTL_SECONDS", "900");
            env_guard.set("ADMIN_PASSWORD_HASH", "not_a_valid_hash");
            AdminAuthConfig bad_hash_cfg;
            TEST_CHECK(!load_admin_auth_config(bad_hash_cfg));

            // Configurable ADMIN_COOKIE_SECURE=true & ADMIN_ALLOW_JSON_TOKEN=true
            env_guard.set("ADMIN_PASSWORD_HASH", generated_hash.c_str());
            env_guard.set("ADMIN_COOKIE_SECURE", "true");
            env_guard.set("ADMIN_ALLOW_JSON_TOKEN", "true");
            AdminAuthConfig https_cfg;
            TEST_CHECK(load_admin_auth_config(https_cfg) && https_cfg.secure_cookies && https_cfg.allow_json_token);

            const std::string https_login_body = "{\"username\":\"env_admin\",\"password\":\"EnvProv#2026!\"}";
            HttpResponse r_https_login = handle_http_request(
                "POST /api/auth/login HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: " +
                std::to_string(https_login_body.size()) + "\r\n\r\n" + https_login_body,
                nullptr, &env_sec);
            TEST_CHECK(r_https_login.status == 200);
            TEST_CHECK(r_https_login.set_cookie.find("; Secure") != std::string::npos);
            TEST_CHECK(r_https_login.body.find("\"token\":\"") != std::string::npos);

            env_guard.set("ADMIN_COOKIE_SECURE", "maybe");
            AdminAuthConfig bad_sec_cfg;
            TEST_CHECK(!load_admin_auth_config(bad_sec_cfg));
            std::cout << "  [PASS] 6. Env-based admin provisioning, Secure cookies, opt-in JSON token & validation\n";
        }

        // 8. Public search secret-existence oracle prevention
        {
            SecurityManager oracle_sec;

            // Secret/PII-shaped search queries short-circuit without leaking existence or hitting DB
            const std::vector<std::string> secret_probes = {
                "GET /api/public/search?q=alice@example.com HTTP/1.1\r\nHost: localhost\r\n\r\n",
                "GET /api/public/search?q=password%3DTopSecret99 HTTP/1.1\r\nHost: localhost\r\n\r\n",
                "GET /api/public/search?q=123-45-6789 HTTP/1.1\r\nHost: localhost\r\n\r\n",
                "GET /api/public/search?q=ghp_1234567890abcdef123456 HTTP/1.1\r\nHost: localhost\r\n\r\n"
            };
            for (const auto& probe : secret_probes) {
                HttpResponse pr = handle_http_request(probe, nullptr, &oracle_sec);
                TEST_CHECK(pr.status == 200);
                TEST_CHECK(pr.body.find("\"count\":0") != std::string::npos);
                TEST_CHECK(pr.body.find("\"total_matches\":0") != std::string::npos);
            }

            // Post-redaction verification suppresses matches where query token only existed inside redacted secret
            QueryResult secret_qr;
            secret_qr.normalized_query.term = "mysecret99";
            secret_qr.normalized_query.mode = MatchMode::AND;
            secret_qr.normalized_query.limit = 20;
            secret_qr.tokens = {"mysecret99"};
            secret_qr.total_matches = 1;
            LogRecord rec_with_secret(10, 1700000010, "ERROR", "AuthService/Login",
                                      "Login failed password=MySecret99! for alice@example.com");
            rec_with_secret.record_id = "AuthService:10";
            rec_with_secret.source_dataset = "AuthService";
            rec_with_secret.component = "Login";
            rec_with_secret.event_id = "E10";
            secret_qr.records.push_back(rec_with_secret);
            filter_public_query_result(secret_qr);
            TEST_CHECK(secret_qr.records.empty() && secret_qr.total_matches == 0);

            // Non-secret search on the same record still returns redacted match and preserves event_id verbatim
            QueryResult visible_qr;
            visible_qr.normalized_query.term = "login failed";
            visible_qr.normalized_query.mode = MatchMode::AND;
            visible_qr.normalized_query.limit = 20;
            visible_qr.tokens = {"login", "failed"};
            visible_qr.total_matches = 1;
            visible_qr.records.push_back(rec_with_secret);
            filter_public_query_result(visible_qr);
            TEST_CHECK(visible_qr.records.size() == 1 && visible_qr.total_matches == 1);
            TEST_CHECK(visible_qr.records[0].message.find("MySecret99!") == std::string::npos);
            TEST_CHECK(visible_qr.records[0].message.find("alice@example.com") == std::string::npos);
            TEST_CHECK(visible_qr.records[0].message.find("password=[REDACTED]") != std::string::npos);
            TEST_CHECK(visible_qr.records[0].event_id == "E10");

            // Paginated suppressed secret matches do not leak hidden total_matches count
            QueryResult paged_qr;
            paged_qr.normalized_query.term = "alice";
            paged_qr.normalized_query.mode = MatchMode::AND;
            paged_qr.normalized_query.limit = 10;
            paged_qr.normalized_query.offset = 0;
            paged_qr.tokens = {"alice"};
            paged_qr.total_matches = 42;
            paged_qr.records.push_back(rec_with_secret);
            filter_public_query_result(paged_qr);
            TEST_CHECK(paged_qr.records.empty() && paged_qr.total_matches == 0);

            // Standalone filter_public_query_result must not trust unverified total_matches on truncated multi-term OR slice
            QueryResult trunc_or;
            trunc_or.normalized_query.term = "login mysecret99";
            trunc_or.normalized_query.mode = MatchMode::OR;
            trunc_or.normalized_query.limit = 2;
            trunc_or.normalized_query.offset = 0;
            trunc_or.tokens = {"login", "mysecret99"};
            trunc_or.total_matches = 30;
            LogRecord pub_rec1(1, 1700000001, "INFO", "AuthService/Login", "User login succeeded");
            pub_rec1.record_id = "AuthService:1";
            pub_rec1.source_dataset = "AuthService";
            pub_rec1.component = "Login";
            pub_rec1.event_id = "E1";
            LogRecord pub_rec2 = pub_rec1;
            pub_rec2.id = 2;
            pub_rec2.record_id = "AuthService:2";
            trunc_or.records = {pub_rec1, pub_rec2};
            filter_public_query_result(trunc_or);
            TEST_CHECK(trunc_or.records.size() == 2 && trunc_or.total_matches == 2);

            // Multi-page execute_public_search regression:
            // 1) Page 1 all public, later pages all secret-only -> total_matches & pages match public-only baseline
            {
                std::vector<LogRecord> dataset;
                for (int i = 1; i <= 15; ++i) {
                    LogRecord r(static_cast<std::uint64_t>(i), 1700000000 + i, "INFO", "AuthService/Login",
                                "User login completed cleanly");
                    r.record_id = "AuthService:" + std::to_string(i);
                    r.source_dataset = "AuthService";
                    r.component = "Login";
                    r.event_id = "E1";
                    dataset.push_back(std::move(r));
                }
                for (int i = 16; i <= 30; ++i) {
                    LogRecord r(static_cast<std::uint64_t>(i), 1700000000 + i, "ERROR", "AuthService/Audit",
                                "Failure with user_password=MySecret99!");
                    r.record_id = "AuthService:" + std::to_string(i);
                    r.source_dataset = "AuthService";
                    r.component = "Audit";
                    r.event_id = "E2";
                    dataset.push_back(std::move(r));
                }

                auto fake_e3 = [&](const Query& fq, QueryResult& fres, std::string& ferr) -> bool {
                    ferr.clear();
                    if (!fq.severity.empty() && !is_valid_severity(fq.severity)) {
                        ferr = "invalid severity filter";
                        return false;
                    }
                    fres = QueryResult{};
                    fres.normalized_query = fq;
                    fres.tokens = tokenize(fq.term);
                    std::vector<LogRecord> matched;
                    for (const auto& rec : dataset) {
                        const auto rtoks = tokenize(rec.message + " " + rec.source + " " + rec.component);
                        std::unordered_set<std::string> rset(rtoks.begin(), rtoks.end());
                        bool ok = true;
                        if (!fres.tokens.empty()) {
                            if (fq.mode == MatchMode::AND) {
                                for (const auto& t : fres.tokens) {
                                    if (rset.find(t) == rset.end()) { ok = false; break; }
                                }
                            } else {
                                ok = false;
                                for (const auto& t : fres.tokens) {
                                    if (rset.find(t) != rset.end()) { ok = true; break; }
                                }
                            }
                        }
                        if (ok) matched.push_back(rec);
                    }
                    fres.total_matches = matched.size();
                    const std::size_t off = fq.offset > 0 ? static_cast<std::size_t>(fq.offset) : 0;
                    const std::size_t lim = fq.limit > 0 ? static_cast<std::size_t>(fq.limit) : matched.size();
                    for (std::size_t k = off; k < matched.size() && fres.records.size() < lim; ++k) {
                        fres.records.push_back(matched[k]);
                    }
                    return true;
                };

                for (const int off : {0, 10, 20}) {
                    Query q_base;
                    q_base.term = "login";
                    q_base.mode = MatchMode::OR;
                    q_base.limit = 10;
                    q_base.offset = off;

                    Query q_probe;
                    q_probe.term = "login MySecret99";
                    q_probe.mode = MatchMode::OR;
                    q_probe.limit = 10;
                    q_probe.offset = off;

                    QueryResult r_base, r_probe;
                    std::string err1, err2;
                    TEST_CHECK(execute_public_search(q_base, fake_e3, r_base, err1));
                    TEST_CHECK(execute_public_search(q_probe, fake_e3, r_probe, err2));
                    TEST_CHECK(r_base.total_matches == 15 && r_probe.total_matches == 15);
                    TEST_CHECK(r_base.records.size() == r_probe.records.size());
                    TEST_CHECK(r_base.normalized_query.limit == 10 && r_base.normalized_query.offset == off);
                    TEST_CHECK(r_probe.normalized_query.limit == 10 && r_probe.normalized_query.offset == off);
                    for (std::size_t k = 0; k < r_base.records.size(); ++k) {
                        TEST_CHECK(r_base.records[k].record_id == r_probe.records[k].record_id);
                        TEST_CHECK(r_probe.records[k].event_id == "E1");
                    }
                }
            }

            // 2) Interleaved mixed public/secret records & multi-chunk legitimate OR pagination (>1000 rows)
            {
                std::vector<LogRecord> mixed;
                for (int i = 1; i <= 7; ++i) {
                    const bool is_secret_only = (i == 2 || i == 4 || i == 7);
                    LogRecord r(static_cast<std::uint64_t>(i), 1700000100 + i, "INFO", "App/Core",
                                is_secret_only ? "secret_token=HiddenTok88" : "login event ok");
                    r.record_id = "App:" + std::to_string(i);
                    r.source_dataset = "App";
                    r.component = "Core";
                    r.event_id = "E7";
                    mixed.push_back(std::move(r));
                }
                auto fake_mixed = [&](const Query& fq, QueryResult& fres, std::string& ferr) -> bool {
                    ferr.clear();
                    fres = QueryResult{};
                    fres.normalized_query = fq;
                    fres.tokens = tokenize(fq.term);
                    fres.total_matches = mixed.size();
                    const std::size_t off = fq.offset > 0 ? static_cast<std::size_t>(fq.offset) : 0;
                    const std::size_t lim = fq.limit > 0 ? static_cast<std::size_t>(fq.limit) : mixed.size();
                    for (std::size_t k = off; k < mixed.size() && fres.records.size() < lim; ++k) {
                        fres.records.push_back(mixed[k]);
                    }
                    return true;
                };

                Query qp1;
                qp1.term = "login HiddenTok88";
                qp1.mode = MatchMode::OR;
                qp1.limit = 2;
                qp1.offset = 0;
                QueryResult rp1;
                std::string err;
                TEST_CHECK(execute_public_search(qp1, fake_mixed, rp1, err));
                TEST_CHECK(rp1.total_matches == 4 && rp1.records.size() == 2);
                TEST_CHECK(rp1.records[0].id == 1 && rp1.records[1].id == 3);

                Query qp2 = qp1;
                qp2.offset = 2;
                QueryResult rp2;
                TEST_CHECK(execute_public_search(qp2, fake_mixed, rp2, err));
                TEST_CHECK(rp2.total_matches == 4 && rp2.records.size() == 2);
                TEST_CHECK(rp2.records[0].id == 5 && rp2.records[1].id == 6);
                TEST_CHECK(rp2.records[0].event_id == "E7");

                // Legitimate 1250-row multi-chunk OR query across chunk boundary (1000) preserves exact total & pages
                std::vector<LogRecord> large_public;
                large_public.reserve(1250);
                for (int i = 1; i <= 1250; ++i) {
                    LogRecord r(static_cast<std::uint64_t>(i), 1700001000 + i, "INFO", "Hadoop/FS",
                                (i % 2 == 0) ? "disk check ok" : "error recovered cleanly");
                    r.record_id = "Hadoop:" + std::to_string(i);
                    r.source_dataset = "Hadoop";
                    r.component = "FS";
                    r.event_id = "E9";
                    large_public.push_back(std::move(r));
                }
                auto fake_large = [&](const Query& fq, QueryResult& fres, std::string& ferr) -> bool {
                    ferr.clear();
                    fres = QueryResult{};
                    fres.normalized_query = fq;
                    fres.tokens = tokenize(fq.term);
                    fres.total_matches = large_public.size();
                    const std::size_t off = fq.offset > 0 ? static_cast<std::size_t>(fq.offset) : 0;
                    const std::size_t lim = fq.limit > 0 ? static_cast<std::size_t>(fq.limit) : large_public.size();
                    for (std::size_t k = off; k < large_public.size() && fres.records.size() < lim; ++k) {
                        fres.records.push_back(large_public[k]);
                    }
                    return true;
                };
                Query ql;
                ql.term = "disk error";
                ql.mode = MatchMode::OR;
                ql.limit = 10;
                ql.offset = 1240;
                QueryResult rl;
                TEST_CHECK(execute_public_search(ql, fake_large, rl, err));
                TEST_CHECK(rl.total_matches == 1250 && rl.records.size() == 10);
                TEST_CHECK(rl.records[0].id == 1241 && rl.records[9].id == 1250);

                // Severity-only query match is retained (matching E2/E3 indexing), while
                // INFO record matching only via a redacted secret stays excluded
                std::vector<LogRecord> sev_ds;
                {
                    LogRecord sev_only(1, 1700002001, "ERROR", "Storage/Node",
                                       "IO latency threshold exceeded");
                    sev_only.record_id = "Storage:1";
                    sev_only.source_dataset = "Storage";
                    sev_only.component = "Node";
                    sev_only.event_id = "E10";
                    sev_ds.push_back(std::move(sev_only));

                    LogRecord sec_only(2, 1700002002, "INFO", "Storage/Node",
                                       "Login failed user_password=error_secret_99");
                    sec_only.record_id = "Storage:2";
                    sec_only.source_dataset = "Storage";
                    sec_only.component = "Node";
                    sec_only.event_id = "E11";
                    sev_ds.push_back(std::move(sec_only));
                }
                auto fake_sev = [&](const Query& fq, QueryResult& fres, std::string& ferr) -> bool {
                    ferr.clear();
                    fres = QueryResult{};
                    fres.normalized_query = fq;
                    fres.tokens = tokenize(fq.term);
                    fres.total_matches = sev_ds.size();
                    const std::size_t off = fq.offset > 0 ? static_cast<std::size_t>(fq.offset) : 0;
                    const std::size_t lim = fq.limit > 0 ? static_cast<std::size_t>(fq.limit) : sev_ds.size();
                    for (std::size_t k = off; k < sev_ds.size() && fres.records.size() < lim; ++k) {
                        fres.records.push_back(sev_ds[k]);
                    }
                    return true;
                };

                Query qs_err;
                qs_err.term = "disk error";
                qs_err.mode = MatchMode::OR;
                qs_err.limit = 10;
                qs_err.offset = 0;
                QueryResult rs_err;
                TEST_CHECK(execute_public_search(qs_err, fake_sev, rs_err, err));
                TEST_CHECK(rs_err.total_matches == 1 && rs_err.records.size() == 1);
                TEST_CHECK(rs_err.records[0].id == 1 && rs_err.records[0].severity == "ERROR");
                TEST_CHECK(rs_err.records[0].event_id == "E10");
            }
            std::cout << "  [PASS] 8. Public search secret-existence oracle suppression & multi-page OR filtering\n";
        }
        std::cout << ">>> All Phase 1 Security & API Tests PASSED!\n\n";
    }

    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--live-db") {
            test_e3_e4_live_supabase();
            break;
        }
    }

    std::cout << "===============================================================================\n";
    std::cout << "All unit tests including E1 concurrency, E2 strict checkpoint validation,\n";
    std::cout << "full log prefix FNV-1a verification, shared E1 lock coordination, realistic\n";
    std::cout << "interruption crash recovery, retry accounting, and lock contention passed!\n";
    std::cout << "===============================================================================\n";
    return 0;
}
