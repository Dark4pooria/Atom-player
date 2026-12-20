#include "engine/engine_file.h"

#include <memory>
#include <string_view>

#include "core/sha256.h"

namespace atom {

namespace {

constexpr DWORD kReadBytes = 1 << 20;       // fits the processor's cache

struct Closer { void operator()(HANDLE handle) const { CloseHandle(handle); } };
using File = std::unique_ptr<void, Closer>;

// Other programs may read the file while it is open here, but not change, rename or delete it.
File openForReading(const std::wstring& path) {
    const HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                      FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    return File(handle == INVALID_HANDLE_VALUE ? nullptr : handle);
}

std::wstring engineFolder() {
    std::wstring path(MAX_PATH, L'\0');
    DWORD length;
    while ((length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()))) == path.size())
        path.resize(path.size() * 2);
    path.resize(length);
    return path.substr(0, path.rfind(L'\\') + 1) + L"engine\\";
}

bool isGenuine(HANDLE file) {
    const auto buffer = std::make_unique_for_overwrite<BYTE[]>(kReadBytes);
    Sha256 hash;
    DWORD read = 0;
    do {
        if (!ReadFile(file, buffer.get(), kReadBytes, &read, nullptr)) return false;
        hash.add(buffer.get(), read);
    } while (read);
    Sha256Digest digest;
    return hash.finish(digest) && toHex(digest) == ATOM_ENGINE_SHA256;
}

}  // namespace

HMODULE loadTrustedEngine(std::wstring& error) {
    const std::wstring path = engineFolder() + L"libmpv-2.dll";
    const File file = openForReading(path);
    if (!file) {
        const DWORD code = GetLastError();
        error = code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND
                    ? L"The video engine file is missing. Please reinstall Atom Player."
                    : L"The video engine file cannot be read. Another program may be using it. Please start Atom Player again.";
        return nullptr;
    }
    if (!isGenuine(file.get())) {
        error = L"The video engine file was changed or is damaged. Please reinstall Atom Player.";
        return nullptr;
    }
    // Still open, so this loads exactly the bytes that were checked. Its own imports come from System32 only.
    const HMODULE engine = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!engine) error = L"The video engine could not be loaded (Windows error " + std::to_wstring(GetLastError()) + L").";
    return engine;
}

std::string engineVersion() {
    const File file = openForReading(engineFolder() + L"version.txt");
    char text[64];
    DWORD read = 0;
    if (!file || !ReadFile(file.get(), text, sizeof text, &read, nullptr)) return {};
    const std::string_view line(text, read);
    return std::string(line.substr(0, line.find_first_of("\r\n")));
}

}  // namespace atom
