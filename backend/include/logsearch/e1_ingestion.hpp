#pragma once
#include "logsearch/common.hpp"
#include <cstddef>
#include <string>
#include <vector>

namespace ls {

struct ProducerBatchConfig {
    int producer_count = 1;
    int records_per_producer = 100;
    int start_producer_id = 1;
    std::string severity; // empty => default E1 mix (ERROR/WARN/INFO)
    std::string source;   // empty => "producer-<producer_id>" per producer
    std::string message;  // empty => default E1 sample messages
};

struct ProducerWriteStats {
    int producer_id = 0;
    int requested_records = 0;
    int records_written = 0;
    bool ok = false;
    std::string error;
};

struct ProducerBatchResult {
    int producer_count = 0;
    int records_per_producer = 0;
    std::size_t requested_records = 0;
    std::size_t records_written = 0;
    std::vector<ProducerWriteStats> producers;
};

// Ingests and appends a single log record safely using OS-level file locking and flush
bool append_record(const std::string& path, const LogRecord& record, std::string& error);

// Simulates a producer generating count records with unique ID = producer_id * 100000000 + seq
bool generate_records(const std::string& path, int count, int producer_id, std::string& error);

// Runs multiple concurrent producers and reports exact requested vs. written record counts
bool generate_records_batch(const std::string& path,
                            const ProducerBatchConfig& config,
                            ProducerBatchResult& result,
                            std::string& error);

// Inter-Process Communication (IPC) signaling functions between E1 and downstream E2
bool notify_records_available(std::string& error);
bool wait_for_records_notification(int timeout_ms);

}

