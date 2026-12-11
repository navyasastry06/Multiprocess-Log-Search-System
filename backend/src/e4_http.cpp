#include "logsearch/e4_http.hpp"
#include "logsearch/e3_query.hpp"
#include <sstream>
#include <string>
#include <iostream>
#ifdef __unix__
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
namespace ls {
static std::string json_escape(const std::string& s) {
    std::string o; for(char c:s){if(c=='"'||c=='\\')o.push_back('\\'); if(c=='\n'||c=='\r')continue; o.push_back(c);} return o;
}
int serve_http(const std::string& log_path,const std::string& index_path,int port) {
#ifndef __unix__
    (void)log_path;(void)index_path;(void)port; std::cerr<<"POSIX sockets required\n"; return 1;
#else
    int server=::socket(AF_INET,SOCK_STREAM,0); if(server<0){perror("socket");return 1;}
    int yes=1; setsockopt(server,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof(yes));
    sockaddr_in addr{}; addr.sin_family=AF_INET; addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK); addr.sin_port=htons(static_cast<uint16_t>(port));
    if(bind(server,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))<0 || listen(server,16)<0){perror("bind/listen");close(server);return 1;}
    std::cout<<"Listening on http://127.0.0.1:"<<port<<"/search?q=error\n";
    for(;;) {
        int client=accept(server,nullptr,nullptr); if(client<0)continue;
        char buf[4096]{}; const ssize_t n=read(client,buf,sizeof(buf)-1);
        std::string req= n>0?std::string(buf,static_cast<std::size_t>(n)):"";
        std::istringstream in(req); std::string method,target,version; in>>method>>target>>version;
        std::string body; int status=200; std::string status_text="OK";
        if(method!="GET" || target.find("/search?")!=0) {status=400;status_text="Bad Request";body="{\"error\":\"use GET /search?q=term\"}";}
        else {
            ls::Query q; std::string params=target.substr(target.find('?')+1); std::istringstream ps(params); std::string part;
            while(std::getline(ps,part,'&')) {
                auto eq=part.find('='); if(eq==std::string::npos)continue;
                auto k=part.substr(0,eq),v=part.substr(eq+1);
                if(k=="q")q.term=v; else if(k=="severity")q.severity=v;
                else if(k=="from") {try{q.from_ts=std::stoll(v);}catch(...){}}
                else if(k=="to") {try{q.to_ts=std::stoll(v);}catch(...){}}
            }
            if(q.term.empty()){status=400;status_text="Bad Request";body="{\"error\":\"missing q\"}";}
            else {
                std::string error; (void)log_path; (void)index_path;
                auto rows=search_logs(q,error);
                if(!error.empty()){status=500;status_text="Internal Server Error";body="{\"error\":\""+json_escape(error)+"\"}";}
                else {
                    std::ostringstream out; out<<"{\"count\":"<<rows.size()<<",\"results\":[";
                    for(std::size_t i=0;i<rows.size();++i){if(i)out<<',';const auto&r=rows[i];
                        out<<"{\"id\":"<<r.id<<",\"timestamp\":"<<r.timestamp<<",\"severity\":\""<<json_escape(r.severity)
                           <<"\",\"source\":\""<<json_escape(r.source)<<"\",\"message\":\""<<json_escape(r.message)<<"\"}";
                    } out<<"]}";body=out.str();
                }
            }
        }
        std::ostringstream response; response<<"HTTP/1.1 "<<status<<' '<<status_text<<"\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "<<body.size()<<"\r\n\r\n"<<body;
        auto s=response.str(); (void)write(client,s.data(),s.size()); close(client);
    }
    close(server); return 0;
#endif
}
}
