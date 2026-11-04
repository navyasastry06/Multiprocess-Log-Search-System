#pragma once
#include <map>
#include <set>
#include <string>
namespace ls {
using InvertedIndex = std::map<std::string, std::set<unsigned long long>>;
bool build_index(const std::string& log_path, const std::string& index_path, std::string& error);
bool load_index(const std::string& index_path, InvertedIndex& index, std::string& error);
}
