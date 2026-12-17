#include "logsearch/e1_ingestion.hpp"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <ctime>
#include <fstream>
#include <sstream>
#include <thread>
#include <unordered_map>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__unix__)
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace ls {

namespace {
#if defined(_WIN32)
const char* const IPC_EVENT_NAME = "Local\\LogSearch_NewRecords_Event";
#endif

constexpr std::uint64_t kProducerIdStride = 100000000ULL;
constexpr std::uint64_t kMaxSeqPerProducer = 99999999ULL;

std::string trim_copy_e1(const std::string& s) {
    std::size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    std::size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

bool sanitize_tsv_text(const std::string& raw,
                       const char* field_name,
                       std::size_t max_len,
                       std::string& out,
                       std::string& error) {
    out.clear();
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if (c == '\t' || c == '\r' || c == '\n') {
            out.push_back(' ');
        } else if (c < 0x20 || c == 0x7F) {
            error = std::string(field_name) + " contains unsupported control characters";
            return false;
        } else {
            out.push_back(static_cast<char>(c));
        }
    }
    out = trim_copy_e1(out);
    if (out.empty()) {
        error = std::string(field_name) + " must not be blank when provided";
        return false;
    }
    if (out.size() > max_len) {
        error = std::string(field_name) + " exceeds maximum length of " + std::to_string(max_len) + " bytes";
        return false;
    }
    return true;
}

bool normalize_e1_severity(const std::string& raw, std::string& out, std::string& error) {
    std::string cleaned = trim_copy_e1(raw);
    if (cleaned.empty()) {
        error = "severity must not be blank when provided";
        return false;
    }
    for (unsigned char c : cleaned) {
        if (c < 0x20 || c == 0x7F) {
            error = "severity contains unsupported control characters";
            return false;
        }
    }
    std::transform(cleaned.begin(), cleaned.end(), cleaned.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    if (cleaned == "WARNING") {
        cleaned = "WARN";
    }
    const bool known =
        (cleaned == "DEBUG" || cleaned == "VERBOSE" || cleaned == "INFO" ||
         cleaned == "NOTICE" || cleaned == "WARN" || cleaned == "ERROR" ||
         cleaned == "SEVERE" || cleaned == "CRITICAL" || cleaned == "ALERT" ||
         cleaned == "EMERGENCY" || cleaned == "FATAL" || cleaned == "UNKNOWN");
    if (!known) {
        error = "invalid severity: '" + raw + "'";
        return false;
    }
    out = std::move(cleaned);
    return true;
}

std::unordered_map<int, std::uint64_t> scan_max_producer_sequences(const std::string& path) {
    std::unordered_map<int, std::uint64_t> max_seq;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return max_seq;
    }
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) continue;
        LogRecord rec;
        if (!parse_record(line, rec)) continue;
        const std::uint64_t pid_u = rec.id / kProducerIdStride;
        const std::uint64_t seq = rec.id % kProducerIdStride;
        if (pid_u > 0 && pid_u <= 1000000ULL) {
            const int pid = static_cast<int>(pid_u);
            auto it = max_seq.find(pid);
            if (it == max_seq.end() || seq > it->second) {
                max_seq[pid] = seq;
            }
        }
    }
    return max_seq;
}

} // namespace

bool notify_records_available(std::string& error) {
#if defined(_WIN32)
    HANDLE hEvent = CreateEventA(NULL, FALSE, FALSE, IPC_EVENT_NAME);
    if (!hEvent) {
        error = "CreateEvent failed; Windows error: " + std::to_string(GetLastError());
        return false;
    }
    SetEvent(hEvent);
    CloseHandle(hEvent);
    return true;
#else
    (void)error;
    return true;
#endif
}

bool wait_for_records_notification(int timeout_ms) {
#if defined(_WIN32)
    HANDLE hEvent = CreateEventA(NULL, FALSE, FALSE, IPC_EVENT_NAME);
    if (!hEvent) return false;
    DWORD res = WaitForSingleObject(hEvent, timeout_ms < 0 ? INFINITE : static_cast<DWORD>(timeout_ms));
    CloseHandle(hEvent);
    return (res == WAIT_OBJECT_0);
#else
    (void)timeout_ms;
    return true;
#endif
}

bool append_record(const std::string& path, const LogRecord& r, std::string& error) {
#if defined(_WIN32)
    // Open or create file with shared read/write access across processes
    HANDLE hFile = CreateFileA(
        path.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
    if (hFile == INVALID_HANDLE_VALUE) {
        error = "cannot open log file; Windows error: " + std::to_string(GetLastError());
        return false;
    }

    // Acquire exclusive OS-level file lock to serialize concurrent appends
    OVERLAPPED ov = {};
    if (!LockFileEx(hFile, LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &ov)) {
        error = "cannot acquire exclusive lock; Windows error: " + std::to_string(GetLastError());
        CloseHandle(hFile);
        return false;
    }

    // Seek to the end of file for atomic append
    LARGE_INTEGER liOffset;
    liOffset.QuadPart = 0;
    if (!SetFilePointerEx(hFile, liOffset, NULL, FILE_END)) {
        error = "cannot seek to end of file; Windows error: " + std::to_string(GetLastError());
        UnlockFileEx(hFile, 0, MAXDWORD, MAXDWORD, &ov);
        CloseHandle(hFile);
        return false;
    }

    const std::string data = serialize(r);
    DWORD bytesWritten = 0;
    BOOL writeOk = WriteFile(hFile, data.data(), static_cast<DWORD>(data.size()), &bytesWritten, NULL);
    if (!writeOk || bytesWritten != data.size()) {
        error = "write failed or partial write; Windows error: " + std::to_string(GetLastError());
        UnlockFileEx(hFile, 0, MAXDWORD, MAXDWORD, &ov);
        CloseHandle(hFile);
        return false;
    }

    // Flush file buffers to disk to guarantee durable persistence (Win32 fsync)
    if (!FlushFileBuffers(hFile)) {
        error = "FlushFileBuffers failed; Windows error: " + std::to_string(GetLastError());
        UnlockFileEx(hFile, 0, MAXDWORD, MAXDWORD, &ov);
        CloseHandle(hFile);
        return false;
    }

    // Release lock and close handle
    UnlockFileEx(hFile, 0, MAXDWORD, MAXDWORD, &ov);
    CloseHandle(hFile);

    // Signal downstream E2 indexer via IPC
    std::string notify_err;
    notify_records_available(notify_err);

    return true;

#elif defined(__unix__)
    int fd = ::open(path.c_str(), O_WRONLY|O_CREAT|O_APPEND, 0644);
    if (fd < 0) { error="open log file failed"; return false; }
    if (::flock(fd, LOCK_EX) != 0) { error="lock log file failed"; ::close(fd); return false; }
    const std::string data = serialize(r);
    const ssize_t n = ::write(fd, data.data(), data.size());
    const bool ok = (n == static_cast<ssize_t>(data.size()));
    if (!ok) error="write failed or partial write";
    if (ok && ::fsync(fd)!=0) { error="fsync failed"; ::flock(fd,LOCK_UN); ::close(fd); return false; }
    ::flock(fd,LOCK_UN); ::close(fd);
    return ok;
#else
    std::ofstream out(path, std::ios::app);
    if (!out) { error="open log file failed"; return false; }
    out << serialize(r); out.flush();
    if (!out) { error="write failed"; return false; }
    return true;
#endif
}

bool generate_records(const std::string& path, int count, int producer_id, std::string& error) {
    for (int i = 0; i < count; ++i) {
        LogRecord r;
        r.id = static_cast<unsigned long long>(producer_id) * kProducerIdStride + static_cast<unsigned long long>(i + 1);
        r.timestamp = static_cast<std::int64_t>(std::time(nullptr));
        r.severity = (i % 10 == 0) ? "ERROR" : ((i % 3 == 0) ? "WARN" : "INFO");
        r.source = "producer-" + std::to_string(producer_id);
        r.message = (i % 10 == 0) ? "disk read error sample " + std::to_string(i) : "normal operation sample " + std::to_string(i);
        if (!append_record(path, r, error)) return false;
    }
    return true;
}

bool generate_records_batch(const std::string& path,
                            const ProducerBatchConfig& config,
                            ProducerBatchResult& result,
                            std::string& error) {
    result = ProducerBatchResult{};
    error.clear();

    if (path.empty()) {
        error = "log path must not be empty";
        return false;
    }
    if (config.producer_count < 1 || config.producer_count > 1000) {
        error = "producer_count must be between 1 and 1000";
        return false;
    }
    if (config.records_per_producer < 1 || config.records_per_producer > 100000) {
        error = "records_per_producer must be between 1 and 100000";
        return false;
    }
    if (config.start_producer_id < 1 || config.start_producer_id > 1000000) {
        error = "start_producer_id must be between 1 and 1000000";
        return false;
    }
    if (static_cast<std::uint64_t>(config.start_producer_id) +
        static_cast<std::uint64_t>(config.producer_count) - 1ULL > 1000000ULL) {
        error = "producer_id range exceeds maximum supported bound";
        return false;
    }

    std::string custom_severity;
    if (!config.severity.empty()) {
        if (!normalize_e1_severity(config.severity, custom_severity, error)) {
            return false;
        }
    }

    std::string custom_source;
    if (!config.source.empty()) {
        if (!sanitize_tsv_text(config.source, "source", 256, custom_source, error)) {
            return false;
        }
    }

    std::string custom_message;
    if (!config.message.empty()) {
        if (!sanitize_tsv_text(config.message, "message", 8192, custom_message, error)) {
            return false;
        }
    }

    const auto existing_max_seq = scan_max_producer_sequences(path);
    std::vector<std::uint64_t> base_seqs(static_cast<std::size_t>(config.producer_count), 0);
    for (int idx = 0; idx < config.producer_count; ++idx) {
        const int pid = config.start_producer_id + idx;
        auto it = existing_max_seq.find(pid);
        const std::uint64_t base_seq = (it != existing_max_seq.end()) ? it->second : 0ULL;
        if (base_seq + static_cast<std::uint64_t>(config.records_per_producer) > kMaxSeqPerProducer) {
            error = "record sequence range exhausted for producer_id " + std::to_string(pid);
            return false;
        }
        base_seqs[static_cast<std::size_t>(idx)] = base_seq;
    }

    result.producer_count = config.producer_count;
    result.records_per_producer = config.records_per_producer;
    result.requested_records = static_cast<std::size_t>(config.producer_count) *
                               static_cast<std::size_t>(config.records_per_producer);
    result.records_written = 0;
    result.producers.resize(static_cast<std::size_t>(config.producer_count));
    for (int idx = 0; idx < config.producer_count; ++idx) {
        auto& st = result.producers[static_cast<std::size_t>(idx)];
        st.producer_id = config.start_producer_id + idx;
        st.requested_records = config.records_per_producer;
        st.records_written = 0;
        st.ok = false;
    }

    const int thread_count = std::min(config.producer_count, 64);
    std::atomic<int> next_idx{0};
    std::vector<std::thread> workers;
    workers.reserve(static_cast<std::size_t>(thread_count));

    for (int t = 0; t < thread_count; ++t) {
        workers.emplace_back([&]() {
            for (;;) {
                const int idx = next_idx.fetch_add(1);
                if (idx >= config.producer_count) break;

                ProducerWriteStats& st = result.producers[static_cast<std::size_t>(idx)];
                const int pid = st.producer_id;
                const std::uint64_t base_seq = base_seqs[static_cast<std::size_t>(idx)];
                std::string local_err;
                bool all_ok = true;

                for (int i = 0; i < config.records_per_producer; ++i) {
                    const std::uint64_t seq = base_seq + static_cast<std::uint64_t>(i + 1);
                    LogRecord r;
                    r.id = static_cast<std::uint64_t>(pid) * kProducerIdStride + seq;
                    r.timestamp = static_cast<std::int64_t>(std::time(nullptr));
                    r.severity = custom_severity.empty()
                        ? ((i % 10 == 0) ? "ERROR" : ((i % 3 == 0) ? "WARN" : "INFO"))
                        : custom_severity;
                    r.source = custom_source.empty()
                        ? ("producer-" + std::to_string(pid))
                        : custom_source;
                    r.message = custom_message.empty()
                        ? ((i % 10 == 0) ? "disk read error sample " + std::to_string(i)
                                         : "normal operation sample " + std::to_string(i))
                        : custom_message;
                    if (!append_record(path, r, local_err)) {
                        all_ok = false;
                        break;
                    }
                    ++st.records_written;
                }
                st.ok = all_ok;
                st.error = local_err;
            }
        });
    }

    for (auto& w : workers) {
        w.join();
    }

    std::size_t total_written = 0;
    for (const auto& st : result.producers) {
        total_written += static_cast<std::size_t>(st.records_written);
        if (!st.ok && error.empty()) {
            error = st.error.empty()
                ? ("producer " + std::to_string(st.producer_id) + " failed to write all records")
                : st.error;
        }
    }
    result.records_written = total_written;
    return error.empty() && result.records_written == result.requested_records;
}

} // namespace ls
