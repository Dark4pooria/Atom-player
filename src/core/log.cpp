#include "core/log.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <mutex>

namespace atom::log {

namespace {

std::atomic<bool> g_enabled{false};
std::mutex g_mutex;
HANDLE g_file = INVALID_HANDLE_VALUE;

double qpcMs() {
    static const double ticksPerMs = [] {
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        return static_cast<double>(frequency.QuadPart) / 1000.0;
    }();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart) / ticksPerMs;
}

double processAgeMs() {
    const auto ticks = [](const FILETIME& t) { return static_cast<int64_t>(t.dwHighDateTime) << 32 | t.dwLowDateTime; };
    FILETIME created{}, exited, kernel, user, now;
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    GetSystemTimePreciseAsFileTime(&now);
    return static_cast<double>(ticks(now) - ticks(created)) / 1e4;
}

}  // namespace

void open(const std::wstring& file) {
    const std::lock_guard lock(g_mutex);
    if (g_file != INVALID_HANDLE_VALUE) CloseHandle(g_file);
    // Append access makes each WriteFile land as one whole line; readers may have the file open at the same time.
    g_file = CreateFileW(file.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                         CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    g_enabled = g_file != INVALID_HANDLE_VALUE;
}

bool enabled() { return g_enabled.load(std::memory_order_relaxed); }

void write(std::string_view tag, std::string_view fields) {
    if (!enabled()) return;
    std::string line = std::to_string(static_cast<int64_t>(nowMs()));
    line.reserve(line.size() + tag.size() + fields.size() + 3);
    line.append(1, ' ').append(tag);
    if (!fields.empty()) line.append(1, ' ').append(fields);
    std::replace_if(line.begin(), line.end(), [](char c) { return c == '\r' || c == '\n'; }, ' ');
    line += '\n';

    const std::lock_guard lock(g_mutex);
    DWORD written;
    WriteFile(g_file, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
}

double nowMs() {
    static const double processStart = qpcMs() - processAgeMs();
    return qpcMs() - processStart;
}

}  // namespace atom::log
