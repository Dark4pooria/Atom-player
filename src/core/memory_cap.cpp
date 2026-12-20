#include "core/memory_cap.h"

#include <windows.h>

#include <algorithm>
#include <format>

#include "core/log.h"

namespace atom {

namespace {

constexpr uint64_t kMB = 1 << 20;

// Measured with 10 bit films of 7680 x 4320: 1.8 GB when the graphics card decodes. Without its help the decoder needs a
// picture per thread: 3.1 GB on 4 threads, 3.4 GB on 8, 4.8 GB on 16, and it never uses more. PCs with many threads have much memory.
constexpr uint64_t kLeast = 3500 * kMB, kMost = 6000 * kMB;

uint64_t installedMemory() {
    MEMORYSTATUSEX memory{.dwLength = sizeof memory};
    GlobalMemoryStatusEx(&memory);
    return memory.ullTotalPhys;
}

}  // namespace

uint64_t memoryCapFor(uint64_t installed) { return std::clamp(installed / 2, kLeast, kMost); }

bool capMemory(uint64_t bytes) {
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job) return false;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK;
    limits.ProcessMemoryLimit = bytes;
    const bool capped = SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits) &&
                        AssignProcessToJobObject(job, GetCurrentProcess());
    CloseHandle(job);       // the job lives as long as this process
    return capped;
}

void capMemory() {
    // Inside the engine, no memory means the end of the program. Without this, Windows first collects a report about it:
    // the window hangs and the memory stays taken for three more seconds.
    SetErrorMode(GetErrorMode() | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    const uint64_t bytes = memoryCapFor(installedMemory());
    log::write("memory-cap", std::format("mb={}", capMemory(bytes) ? bytes / kMB : 0));
}

}  // namespace atom
