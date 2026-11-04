#pragma once
#include "logsearch/common.hpp"
#include <string>
namespace ls {
bool append_record(const std::string& path, const LogRecord& record, std::string& error);
bool generate_records(const std::string& path, int count, int producer_id, std::string& error);
}
