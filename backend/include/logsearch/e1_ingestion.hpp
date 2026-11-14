#pragma once
#include "logsearch/common.hpp"
#include <string>

namespace ls {

// Ingests and appends a single log record safely using OS-level file locking and flush
bool append_record(const std::string& path, const LogRecord& record, std::string& error);

// Simulates a producer generating count records with unique ID = producer_id * 100000000 + seq
bool generate_records(const std::string& path, int count, int producer_id, std::string& error);

// Inter-Process Communication (IPC) signaling functions between E1 and downstream E2
bool notify_records_available(std::string& error);
bool wait_for_records_notification(int timeout_ms);

}

