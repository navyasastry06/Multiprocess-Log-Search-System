#pragma once
#include <string>
namespace ls {
// Removes a non-newline-terminated final tail and rebuilds the derived index.
bool recover(const std::string& log_path, const std::string& index_path, std::string& report);
}
