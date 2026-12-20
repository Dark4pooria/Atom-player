#include "app/single_instance.h"

#include <windows.h>

#include "app/incoming_files.h"
#include "app/main_window.h"
#include "core/log.h"

namespace atom {
namespace {

constexpr DWORD kAnswerMs = 5000, kLookAgainMs = 15;
constexpr double kPatienceMs = 4000;        // the first one may still be starting, or just closing

HWND runningWindow() {
    HWND found = nullptr;
    EnumWindows([](HWND hwnd, LPARAM result) -> BOOL {
        if (!GetPropW(hwnd, MainWindow::kClassTitle)) return TRUE;
        *reinterpret_cast<HWND*>(result) = hwnd;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&found));
    return found;
}

bool handOver(HWND window, const std::vector<std::wstring>& paths) {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    AllowSetForegroundWindow(process);
    std::wstring block = packPaths(paths);
    COPYDATASTRUCT data{MainWindow::kOpenFilesCopyData, static_cast<DWORD>(block.size() * sizeof(wchar_t)), block.data()};
    DWORD_PTR taken = 0;
    return SendMessageTimeoutW(window, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data), SMTO_ABORTIFHUNG, kAnswerMs, &taken) && taken;
}

}  // namespace

bool handedToRunningInstance(const std::vector<std::wstring>& paths) {
    // Whoever owns the mutex is the one; it is given up only by the end of the process.
    const HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\AtomPlayer.Running");
    if (!mutex || GetLastError() != ERROR_ALREADY_EXISTS) return false;
    const double giveUp = log::nowMs() + kPatienceMs;
    while (log::nowMs() < giveUp) {
        if (const HWND window = runningWindow()) return handOver(window, paths);
        if (WaitForSingleObject(mutex, kLookAgainMs) != WAIT_TIMEOUT) return false;
    }
    return false;
}

}  // namespace atom
