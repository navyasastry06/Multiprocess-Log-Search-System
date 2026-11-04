#pragma once
#include <string>
namespace ls {
int serve_http(const std::string& log_path, const std::string& index_path, int port);
}
