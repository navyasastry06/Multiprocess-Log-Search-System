#include "logsearch/e1_ingestion.hpp"
#include "logsearch/e2_index.hpp"
#include "logsearch/e3_query.hpp"
#include "logsearch/e4_http.hpp"
#include "logsearch/e5_recovery.hpp"
#include <iostream>
#include <cstdlib>

int main(int argc,char**argv) {
    if(argc<2) {
        std::cerr<<"Commands: produce <log> <count> <producer-id> | index <log> <index> | search <log> <index> <term> | recover <log> <index> | serve <log> <index> <port>\n";
        return 2;
    }
    const std::string cmd=argv[1], log=(argc>2?argv[2]:"data/logs.tsv"), idx=(argc>3?argv[3]:"data/index.tsv");
    std::string error;
    if(cmd=="produce" && argc>=5) {
        if(!ls::generate_records(log,std::stoi(argv[3]),std::stoi(argv[4]),error)){std::cerr<<error<<'\n';return 1;}
        std::cout<<"records generated\n"; return 0;
    }
    if(cmd=="index") {
        if(!ls::build_index(log,idx,error)){std::cerr<<error<<'\n';return 1;}
        std::cout<<"index built\n";return 0;
    }
    if(cmd=="search" && argc>=5) {
        ls::Query q; q.term=argv[4]; auto rows=ls::search_logs(log,idx,q,error);
        if(!error.empty()){std::cerr<<error<<'\n';return 1;}
        for(const auto&r:rows)std::cout<<r.id<<'\t'<<r.severity<<'\t'<<r.message<<'\n';
        std::cout<<"count="<<rows.size()<<'\n';return 0;
    }
    if(cmd=="recover") {
        if(!ls::recover(log,idx,error)){std::cerr<<error<<'\n';return 1;}
        std::cout<<error<<'\n';return 0;
    }
    if(cmd=="serve" && argc>=5) return ls::serve_http(log,idx,std::stoi(argv[4]));
    std::cerr<<"invalid command or missing arguments\n";return 2;
}
