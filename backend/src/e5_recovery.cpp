#include "logsearch/e5_recovery.hpp"
#include "logsearch/e2_index.hpp"
#include <fstream>
#include <cstdio>
#include <string>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ls {
bool recover(const std::string& log_path,const std::string& index_path,std::string& report) {
    std::ifstream in(log_path,std::ios::binary);
    if(!in) { report="log file does not exist yet; nothing to recover"; return true; }
    std::string data((std::istreambuf_iterator<char>(in)),{});
    in.close();
    if(!data.empty() && data.back()!='\n') {
        const auto pos=data.find_last_of('\n');
        const std::size_t valid_size=(pos==std::string::npos)?0:pos+1;
        const std::string tmp=log_path+".recover.tmp";
        std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
        if(!out){report="cannot create recovery temporary file";return false;}
        out.write(data.data(),static_cast<std::streamsize>(valid_size)); out.close();
        if (!out) {
            report = "failed to write recovery file";
            return false;
        }
#ifdef _WIN32
        if (!MoveFileExA(tmp.c_str(), log_path.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            report = "failed to replace log with recovered version; Windows error: " +
                     std::to_string(GetLastError());
            return false;
        }
#else
        if (std::rename(tmp.c_str(), log_path.c_str()) != 0) {
            report = "failed to replace log with recovered version";
            return false;
        }
#endif
        report="discarded incomplete final record; ";
    } else report="log record boundaries look complete; ";
    std::string error;
    if(!build_index(log_path,index_path,error)){report+=error;return false;}
    report+="index rebuilt from complete newline-terminated records";
    return true;
}
}
