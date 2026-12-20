#include "setup/private_copy.h"
#include <windows.h>
#include "setup/files.h"
#include "setup/protection.h"

namespace atom::setup {
namespace {

std::wstring thisProgram() {
    std::wstring path(32'768, L'\0');                          // the longest path there is
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return path;
}

std::wstring tempFolder() {
    wchar_t path[MAX_PATH + 1];
    return std::wstring(path, GetTempPathW(ARRAYSIZE(path), path));
}

std::wstring driveOf(const std::wstring& path) {               // also right for a drive mounted as a folder
    wchar_t volume[MAX_PATH + 1];
    return GetVolumePathNameW(path.c_str(), volume, ARRAYSIZE(volume)) ? volume : std::wstring();
}

// The file stays open without write sharing from the check until Windows has loaded it.
DWORD startChecked(const std::wstring& program, const std::vector<uint8_t>& expected, const std::wstring& arguments) {
    const Handle locked(CreateFileW(program.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
    if (!locked) return GetLastError();
    if (readFile(program) != expected) return ERROR_FILE_CORRUPT;
    std::wstring command = L"\"" + program + L"\" " + arguments;
    STARTUPINFOW start{.cb = sizeof start};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, parentFolder(program).c_str(), &start, &process)) return GetLastError();
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return ERROR_SUCCESS;
}

}  // namespace

bool needsPrivateCopy() { return !samePath(driveOf(thisProgram()), driveOf(tempFolder())); }

bool startPrivateCopy(const std::wstring& arguments, std::wstring& error) {
    const std::wstring program = thisProgram(), folder = joinPath(tempFolder(), L"Atom Player " + randomName());
    const std::wstring copy = joinPath(folder, lastName(program));
    DWORD code = createPrivateFolder(folder);
    if (!code) {
        const auto content = readFile(program);
        code = content && writeFile(copy, content->data(), content->size()) ? startChecked(copy, *content, arguments) : GetLastError();
        if (!code) return true;
        discardFile(copy);
        RemoveDirectoryW(folder.c_str());
    }
    error = L"Atom Player cannot continue from the temporary folder. " + systemMessage(code);
    return false;
}

}  // namespace atom::setup
