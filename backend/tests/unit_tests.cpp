#include "logsearch/common.hpp"
#include "logsearch/e1_ingestion.hpp"
#include "logsearch/e2_index.hpp"
#include "logsearch/e3_query.hpp"
#include "logsearch/e5_recovery.hpp"
#include <cassert>
#include <fstream>
#include <cstdio>
#include <iostream>
#include <thread>
#include <vector>
#include <unordered_set>
#include <map>

int main() {
    using namespace ls;

    // 1. Serialization & Tokenization tests
    LogRecord r{42, 1700000000, "ERROR", "test-source", "Disk read failed"};
    LogRecord parsed;
    std::string line = serialize(r);
    assert(!line.empty() && parse_record(line, parsed));
    assert(parsed.id == 42 && parsed.severity == "ERROR" && parsed.message == "Disk read failed");

    auto tokens = tokenize("Disk READ failed!");
    assert(tokens.size() == 3 && tokens[0] == "disk" && tokens[1] == "read");

    // 2. Index & Query tests
    const std::string log = "unit_test_logs.tsv", idx = "unit_test_index.tsv";
    {
        std::ofstream out(log);
        out << serialize(r);
        out << serialize(LogRecord{43, 1700000100, "INFO", "test-source", "service healthy"});
    }
    std::string error;
    assert(build_index(log, idx, error));
    Query q;
    q.term = "read";
    auto rows = search_logs(log, idx, q, error);
    assert(error.empty() && rows.size() == 1 && rows[0].id == 42);
    assert(recover(log, idx, error));
    std::remove(log.c_str());
    std::remove(idx.c_str());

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
            bool ok = generate_records(conc_log, RECORDS_PER_PRODUCER, p, err);
            assert(ok && err.empty());
        });
    }

    for (auto& t : producers) {
        t.join();
    }

    // Verify concurrent ingestion integrity
    std::ifstream in(conc_log);
    assert(in.is_open());
    std::string l;
    int line_count = 0;
    std::unordered_set<unsigned long long> seen_ids;
    std::map<int, int> count_by_producer;

    while (std::getline(in, l)) {
        if (l.empty()) continue;
        LogRecord rec;
        bool parse_ok = parse_record(l, rec);
        assert(parse_ok); // Ensures no torn or interleaved writes occurred

        assert(seen_ids.find(rec.id) == seen_ids.end()); // Unique IDs
        seen_ids.insert(rec.id);

        int pid = static_cast<int>(rec.id / 100000000ULL);
        count_by_producer[pid]++;
        line_count++;
    }
    in.close();

    assert(line_count == TOTAL_EXPECTED);
    for (int p = 1; p <= NUM_PRODUCERS; ++p) {
        assert(count_by_producer[p] == RECORDS_PER_PRODUCER);
    }
    std::remove(conc_log.c_str());

    // 4. E1: IPC notification test
    std::string notify_err;
    assert(notify_records_available(notify_err));

    std::cout << "All unit tests including E1 concurrency and file locking passed!\n";
    return 0;
}
