#pragma once
#include "logsearch/common.hpp"
#include <string>
#include <vector>
namespace ls {
std::vector<LogRecord> search_logs(const std::string& log_path, const std::string& index_path,
                                   const Query& query, std::string& error);
}
