#include "logsearch/common.hpp"
#include "logsearch/e2_index.hpp"
#include "logsearch/e3_query.hpp"
#include "logsearch/e5_recovery.hpp"
#include <cassert>
#include <fstream>
#include <cstdio>
#include <iostream>

int main() {
    using namespace ls;
    LogRecord r{42,1700000000,"ERROR","test-source","Disk read failed"};
    LogRecord parsed;
    std::string line=serialize(r); assert(!line.empty() && parse_record(line,parsed));
    assert(parsed.id==42 && parsed.severity=="ERROR" && parsed.message=="Disk read failed");
    auto tokens=tokenize("Disk READ failed!"); assert(tokens.size()==3 && tokens[0]=="disk" && tokens[1]=="read");

    const std::string log="unit_test_logs.tsv", idx="unit_test_index.tsv";
    {std::ofstream out(log);out<<serialize(r);out<<serialize(LogRecord{43,1700000100,"INFO","test-source","service healthy"});}
    std::string error; assert(build_index(log,idx,error));
    Query q; q.term="read"; auto rows=search_logs(log,idx,q,error);
    assert(error.empty() && rows.size()==1 && rows[0].id==42);
    assert(recover(log,idx,error));
    std::remove(log.c_str());std::remove(idx.c_str());
    std::cout<<"basic unit tests passed\n";
}
