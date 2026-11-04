#include "logsearch/e1_ingestion.hpp"
#include <ctime>
#include <fstream>
#include <sstream>
#ifdef __unix__
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace ls {
bool append_record(const std::string& path, const LogRecord& r, std::string& error) {
#ifdef __unix__
    int fd = ::open(path.c_str(), O_WRONLY|O_CREAT|O_APPEND, 0644);
    if (fd < 0) { error="open log file failed"; return false; }
    if (::flock(fd, LOCK_EX) != 0) { error="lock log file failed"; ::close(fd); return false; }
    const std::string data=serialize(r);
    const ssize_t n=::write(fd,data.data(),data.size());
    const bool ok=(n == static_cast<ssize_t>(data.size()));
    if (!ok) error="write failed or partial write";
    if (ok && ::fsync(fd)!=0) { error="fsync failed"; ::flock(fd,LOCK_UN); ::close(fd); return false; }
    ::flock(fd,LOCK_UN); ::close(fd);
    return ok;
#else
    std::ofstream out(path,std::ios::app);
    if(!out){error="open log file failed";return false;}
    out<<serialize(r); out.flush();
    if(!out){error="write failed";return false;} return true;
#endif
}
bool generate_records(const std::string& path, int count, int producer_id, std::string& error) {
    for(int i=0;i<count;++i) {
        LogRecord r;
        r.id=static_cast<unsigned long long>(producer_id)*100000000ULL+static_cast<unsigned long long>(i+1);
        r.timestamp=static_cast<std::int64_t>(std::time(nullptr));
        r.severity=(i%10==0)?"ERROR":((i%3==0)?"WARN":"INFO");
        r.source="producer-"+std::to_string(producer_id);
        r.message=(i%10==0)?"disk read error sample "+std::to_string(i):"normal operation sample "+std::to_string(i);
        if(!append_record(path,r,error)) return false;
    }
    return true;
}
}
