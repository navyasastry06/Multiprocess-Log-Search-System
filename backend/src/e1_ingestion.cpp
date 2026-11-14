#include "logsearch/e1_ingestion.hpp"
#include <ctime>
#include <fstream>
#include <sstream>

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
}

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
        r.id = static_cast<unsigned long long>(producer_id) * 100000000ULL + static_cast<unsigned long long>(i + 1);
        r.timestamp = static_cast<std::int64_t>(std::time(nullptr));
        r.severity = (i % 10 == 0) ? "ERROR" : ((i % 3 == 0) ? "WARN" : "INFO");
        r.source = "producer-" + std::to_string(producer_id);
        r.message = (i % 10 == 0) ? "disk read error sample " + std::to_string(i) : "normal operation sample " + std::to_string(i);
        if (!append_record(path, r, error)) return false;
    }
    return true;
}

} // namespace ls
