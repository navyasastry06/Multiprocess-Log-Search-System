#include "logsearch/e2_index.hpp"
#include "logsearch/common.hpp"
#include <fstream>
#include <sstream>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ls {
bool build_index(const std::string& log_path,const std::string& index_path,std::string& error) {
    std::ifstream in(log_path);
    if(!in){error="cannot open log file";return false;}
    InvertedIndex idx; std::string line; LogRecord r;
    while(std::getline(in,line)) {
        if(!parse_record(line,r)) continue;
        for(const auto& term:tokenize(r.message+" "+r.severity+" "+r.source)) idx[term].insert(r.id);
    }
    const std::string tmp=index_path+".tmp";
    std::ofstream out(tmp,std::ios::trunc);
    if(!out){error="cannot open temporary index";return false;}
    for(const auto& kv:idx) for(auto id:kv.second) out<<kv.first<<'\t'<<id<<'\n';
    out.flush(); if(!out){error="failed writing index";return false;} out.close();
#ifdef _WIN32
    if (!MoveFileExA(tmp.c_str(), index_path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        error = "cannot replace index file; Windows error: " +
                std::to_string(GetLastError());
        return false;
    }
#else
    if (std::rename(tmp.c_str(), index_path.c_str()) != 0) {
        error = "cannot replace index file";
        return false;
    }
#endif
    return true;
}
bool load_index(const std::string& path,InvertedIndex& index,std::string& error) {
    std::ifstream in(path); if(!in){error="cannot open index file";return false;}
    std::string line,term,id;
    while(std::getline(in,line)) {
        std::istringstream ss(line);
        if(!std::getline(ss,term,'\t')||!std::getline(ss,id)) continue;
        try { index[term].insert(std::stoull(id)); } catch (...) {}
    }
    return true;
}
}
