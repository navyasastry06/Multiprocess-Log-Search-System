#include "logsearch/e5_recovery.hpp"
#include "logsearch/common.hpp"
#include "logsearch/e2_index.hpp"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_set>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__unix__)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace ls {

namespace {

bool write_durable_temp_file(const std::string& tmp_path, const std::string& content, std::string& error) {
#if defined(_WIN32)
    HANDLE hFile = CreateFileA(
        tmp_path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        error = "cannot create recovery temporary file; Windows error: " + std::to_string(GetLastError());
        return false;
    }
    std::size_t written_total = 0;
    while (written_total < content.size()) {
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(content.size() - written_total, 65536));
        DWORD written = 0;
        if (!WriteFile(hFile, content.data() + written_total, chunk, &written, NULL) || written == 0) {
            error = "failed to write recovery file; Windows error: " + std::to_string(GetLastError());
            CloseHandle(hFile);
            DeleteFileA(tmp_path.c_str());
            return false;
        }
        written_total += written;
    }
    if (!FlushFileBuffers(hFile)) {
        error = "FlushFileBuffers failed on recovery file; Windows error: " + std::to_string(GetLastError());
        CloseHandle(hFile);
        DeleteFileA(tmp_path.c_str());
        return false;
    }
    CloseHandle(hFile);
    return true;
#elif defined(__unix__)
    int fd = ::open(tmp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        error = "cannot create recovery temporary file";
        return false;
    }
    std::size_t written_total = 0;
    while (written_total < content.size()) {
        const ssize_t n = ::write(fd, content.data() + written_total, content.size() - written_total);
        if (n <= 0) {
            error = "failed to write recovery file";
            ::close(fd);
            ::unlink(tmp_path.c_str());
            return false;
        }
        written_total += static_cast<std::size_t>(n);
    }
    if (::fsync(fd) != 0) {
        error = "fsync failed on recovery file";
        ::close(fd);
        ::unlink(tmp_path.c_str());
        return false;
    }
    ::close(fd);
    return true;
#else
    std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
    if (!out) {
        error = "cannot create recovery temporary file";
        return false;
    }
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.flush();
    if (!out) {
        error = "failed to write recovery file";
        out.close();
        std::remove(tmp_path.c_str());
        return false;
    }
    return true;
#endif
}

bool replace_file_atomically(const std::string& src_tmp, const std::string& dst, std::string& error) {
#if defined(_WIN32)
    for (int retry = 0; retry < 5; ++retry) {
        if (MoveFileExA(src_tmp.c_str(), dst.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }
        Sleep(10);
    }
    error = "failed to replace log with recovered version; Windows error: " + std::to_string(GetLastError());
    DeleteFileA(src_tmp.c_str());
    return false;
#else
    if (std::rename(src_tmp.c_str(), dst.c_str()) != 0) {
        error = "failed to replace log with recovered version";
        std::remove(src_tmp.c_str());
        return false;
    }
    return true;
#endif
}

} // namespace

bool recover_dataset(const std::string& log_path,
                     const std::string& index_path,
                     RecoveryStats& stats,
                     std::string& report) {
    stats = RecoveryStats{};
    report.clear();

    if (log_path.empty() || index_path.empty()) {
        report = "log_path and index_path must not be empty";
        return false;
    }

    std::error_code ec;
    if (!std::filesystem::exists(log_path, ec) || ec) {
        // Clear any orphaned index/checkpoint artifacts when no producer log exists.
        std::filesystem::remove(index_path, ec);
        std::filesystem::remove(get_checkpoint_path(index_path), ec);
        report = "log file does not exist yet; nothing to recover (recovered=0, indexed=0)";
        return true;
    }

    std::ifstream in(log_path, std::ios::binary);
    if (!in) {
        report = "cannot open log file for recovery: " + log_path;
        return false;
    }
    std::string data((std::istreambuf_iterator<char>(in)), {});
    in.close();

    stats.log_existed = true;

    std::size_t complete_end = data.size();
    if (!data.empty() && data.back() != '\n') {
        const auto pos = data.find_last_of('\n');
        complete_end = (pos == std::string::npos) ? 0 : (pos + 1);
        stats.truncated_incomplete_tail = true;
    }

    std::string clean_log;
    clean_log.reserve(complete_end);
    std::unordered_set<std::uint64_t> seen_ids;

    std::size_t line_start = 0;
    while (line_start < complete_end) {
        const auto nl = data.find('\n', line_start);
        const std::size_t line_end = (nl == std::string::npos || nl >= complete_end) ? complete_end : nl;
        std::string line = data.substr(line_start, line_end - line_start);
        line_start = (nl == std::string::npos) ? complete_end : (nl + 1);

        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }

        LogRecord rec;
        if (!parse_record(line, rec)) {
            ++stats.corrupt_lines_removed;
            continue;
        }
        if (!seen_ids.insert(rec.id).second) {
            ++stats.duplicate_records_removed;
            continue;
        }
        ++stats.surviving_records;
        clean_log.append(line);
        clean_log.push_back('\n');
    }

    const bool needs_rewrite =
        stats.truncated_incomplete_tail ||
        stats.corrupt_lines_removed > 0 ||
        stats.duplicate_records_removed > 0;

    if (needs_rewrite) {
        const std::string tmp = log_path + ".recover.tmp";
        std::string io_err;
        if (!write_durable_temp_file(tmp, clean_log, io_err) ||
            !replace_file_atomically(tmp, log_path, io_err)) {
            report = io_err;
            return false;
        }
    }

    std::string idx_err;
    if (!build_index(log_path, index_path, idx_err)) {
        report = idx_err;
        return false;
    }

    IndexCheckpoint cp;
    std::string cp_err;
    if (!load_checkpoint(get_checkpoint_path(index_path), cp, cp_err) || !cp.valid) {
        report = cp_err.empty() ? "recovery rebuilt index but checkpoint validation failed" : cp_err;
        return false;
    }
    stats.indexed_records = static_cast<std::size_t>(cp.indexed_records);
    stats.checkpoint_valid = cp.valid;

    std::ostringstream msg;
    if (stats.truncated_incomplete_tail) {
        msg << "discarded incomplete final record; ";
    }
    if (stats.corrupt_lines_removed > 0) {
        msg << "removed " << stats.corrupt_lines_removed << " corrupt line(s); ";
    }
    if (stats.duplicate_records_removed > 0) {
        msg << "removed " << stats.duplicate_records_removed << " duplicate record(s); ";
    }
    if (!needs_rewrite) {
        msg << "log record boundaries look complete; ";
    }
    msg << "index rebuilt from complete records (recovered=" << stats.surviving_records
        << ", indexed=" << stats.indexed_records << ")";
    report = msg.str();
    return true;
}

bool recover(const std::string& log_path, const std::string& index_path, std::string& report) {
    RecoveryStats stats;
    return recover_dataset(log_path, index_path, stats, report);
}

bool reset_dataset(const std::string& log_path, const std::string& index_path, std::string& error) {
    error.clear();
    if (log_path.empty() || index_path.empty()) {
        error = "log_path and index_path must not be empty";
        return false;
    }

    const std::string targets[] = {
        log_path,
        log_path + ".recover.tmp",
        index_path,
        index_path + ".tmp",
        get_checkpoint_path(index_path),
        get_checkpoint_path(index_path) + ".tmp",
        get_lock_path(index_path)
    };

    for (const auto& p : targets) {
        std::error_code ec;
        if (std::filesystem::exists(p, ec) && !ec) {
            std::filesystem::remove(p, ec);
            if (ec) {
                error = "failed to remove dataset artifact '" + p + "': " + ec.message();
                return false;
            }
        }
    }
    return true;
}

} // namespace ls
