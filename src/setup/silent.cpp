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

// Nobody waits for this update, so it never closes a film, not even one that was started a moment ago: it waits for its end.
bool installInBackground(InstallOptions options, const std::wstring& folder, std::span<const uint8_t> payload, std::wstring& error) {
    options.closePlayer = false;
    waitForPlayers(folder);
    while (!install(options, payload, nullptr, error))
        if (!waitForPlayers(folder)) return false;
    return true;
}

}  // namespace

int installSilently(const CommandLine& line, std::span<const uint8_t> payload) {
    const ExistingInstall before = findExisting();
    InstallOptions options = defaultOptions();
    options.update = line.update;
    if (!line.folder.empty()) options.folder = line.folder;

    std::wstring error = L"A newer version of Atom Player is already installed.";
    const bool done = !(before.found && before.version > appVersion()) &&
                      (line.update && !line.relaunch ? installInBackground(options, before.folder, payload, error) : install(options, payload, nullptr, error));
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
