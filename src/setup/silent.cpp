#include "setup/silent.h"
#include <windows.h>
#include <cwchar>
#include "core/format.h"
#include "setup/files.h"
#include "setup/install_steps.h"

namespace atom::setup {
namespace {

int failed(const std::wstring& what, const std::wstring& reason) {
    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t time[32], temp[MAX_PATH + 1];
    swprintf_s(time, L"%04u-%02u-%02u %02u:%02u:%02u", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    const std::string line = toUtf8(std::wstring(time) + L"  " + what + L" " + reason + L"\r\n");
    if (GetTempPathW(ARRAYSIZE(temp), temp)) writeFile(joinPath(temp, L"Atom Player setup.log"), line.data(), line.size());
    return 1;
}

// A window of the player that runs from this folder.
Handle playerWithWindow(const std::wstring& folder) {
    struct Search { std::wstring exe; Handle player; } search{joinPath(folder, L"AtomPlayer.exe"), Handle()};
    EnumWindows([](HWND window, LPARAM param) -> BOOL {
        if (!GetPropW(window, L"AtomPlayer.Main")) return TRUE;
        auto& s = *reinterpret_cast<Search*>(param);
        DWORD id = 0;
        GetWindowThreadProcessId(window, &id);
        Handle process(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id));
        wchar_t path[1024];
        DWORD length = ARRAYSIZE(path);
        if (!process || !QueryFullProcessImageNameW(process.get(), 0, path, &length) || !samePath(path, s.exe)) return TRUE;
        s.player = std::move(process);
        return FALSE;
    }, reinterpret_cast<LPARAM>(&search));
    return std::move(search.player);
}

}  // namespace

int installSilently(const CommandLine& line, std::span<const uint8_t> payload) {
    const ExistingInstall before = findExisting();
    InstallOptions options = defaultOptions();
    options.update = line.update;
    if (!line.folder.empty()) options.folder = line.folder;

    // An update that nobody is waiting for never closes a film in a second window; install() would.
    if (line.update && !line.relaunch)
        while (const Handle player = playerWithWindow(before.folder)) WaitForSingleObject(player.get(), INFINITE);

    std::wstring error = L"A newer version of Atom Player is already installed.";
    const bool done = !(before.found && before.version > appVersion()) && install(options, payload, nullptr, error);
    if (line.relaunch) {                                   // after a failure this is the version that was there before
        if (const ExistingInstall now = findExisting(); now.found) launch(now.folder);
    }
    return done ? 0 : failed(L"Atom Player " + fromUtf8(toString(appVersion())) + L" was not installed.", error);
}

int removeSilently(const std::wstring& folder) {
    std::wstring error;
    return uninstall(folder, false, nullptr, error) ? 0 : failed(L"Atom Player was not removed.", error);
}

}  // namespace atom::setup
