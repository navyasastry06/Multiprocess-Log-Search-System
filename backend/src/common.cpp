#include "logsearch/common.hpp"
#include <algorithm>
#include <cctype>
#include <sstream>

namespace ls {
std::string serialize(const LogRecord& r) {
    std::ostringstream o;
    o << r.id << '\t' << r.timestamp << '\t' << r.severity << '\t'
      << r.source << '\t' << r.message << '\n';
    return o.str();
}
bool parse_record(const std::string& line, LogRecord& out) {
    std::istringstream in(line);
    std::string id, ts;
    if (!std::getline(in, id, '\t') || !std::getline(in, ts, '\t') ||
        !std::getline(in, out.severity, '\t') || !std::getline(in, out.source, '\t') ||
        !std::getline(in, out.message)) return false;
    try {
        std::size_t a=0,b=0;
        out.id=std::stoull(id,&a); out.timestamp=std::stoll(ts,&b);
        return a==id.size() && b==ts.size() && !out.severity.empty();
    } catch (...) { return false; }
}
std::string lower(std::string s) {
    std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    return s;
}
std::vector<std::string> tokenize(const std::string& text) {
    std::vector<std::string> out; std::string cur;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c=='_') cur.push_back(static_cast<char>(std::tolower(c)));
        else if (!cur.empty()) { out.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
}
