#include "logsearch/e3_query.hpp"
#include "logsearch/e2_index.hpp"
#include <fstream>
#include <set>
namespace ls {
std::vector<LogRecord> search_logs(const std::string& log_path,const std::string& index_path,
                                   const Query& q,std::string& error) {
    InvertedIndex idx;
    if(!load_index(index_path,idx,error)) return {};
    const auto it=idx.find(lower(q.term));
    if(it==idx.end()) return {};
    const std::set<unsigned long long>& ids=it->second;
    std::ifstream in(log_path); if(!in){error="cannot open log file";return {};}
    std::vector<LogRecord> results; std::string line; LogRecord r;
    while(std::getline(in,line)) {
        if(!parse_record(line,r) || ids.find(r.id)==ids.end()) continue;
        if(!q.severity.empty() && lower(r.severity)!=lower(q.severity)) continue;
        if(r.timestamp<q.from_ts || r.timestamp>q.to_ts) continue;
        results.push_back(r);
    }
    return results;
}
}
