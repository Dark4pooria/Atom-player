#include "app/incoming_files.h"

#include <algorithm>
#include <cstring>

#include "engine/media_path.h"

namespace atom {
namespace {

constexpr size_t kMaxBytes = 1 << 20, kMaxLetters = 32767, kMaxPaths = 10000;

std::wstring fullPath(const std::wstring& path) {
    std::wstring full(GetFullPathNameW(path.c_str(), 0, nullptr, nullptr), L'\0');
    if (!full.empty()) full.resize(GetFullPathNameW(path.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr));
    return full;
}

// A whole drive ("D:\") or share ("\\server\films") is fine as well, so a folder is judged by a file in it.
bool openable(const std::wstring& full) {
    const bool share = full.starts_with(L"\\\\") && !full.starts_with(L"\\\\?\\");
    return localMediaPath(full.ends_with(L'\\') ? full + L'x' : full) || (share && localMediaPath(full + L"\\x"));
}

}  // namespace

std::vector<std::wstring> openablePaths(std::vector<std::wstring> paths) {
    if (paths.size() > kMaxPaths) paths.resize(kMaxPaths);
    std::erase_if(paths, [](std::wstring& path) {
        if (path.empty() || path.size() > kMaxLetters || path.find(L"://") != path.npos) return true;
        path = fullPath(path);
        return path.empty() || !openable(path);
    });
    return paths;
}

std::wstring packPaths(const std::vector<std::wstring>& paths) {
    std::wstring block;
    for (const std::wstring& path : paths)
        if ((block.size() + path.size() + 1) * sizeof(wchar_t) <= kMaxBytes) block.append(path).push_back(L'\0');
    return block;
}

std::vector<std::wstring> unpackPaths(std::span<const std::byte> data) {
    if (data.empty() || data.size() > kMaxBytes || data.size() % sizeof(wchar_t)) return {};
    std::wstring block(data.size() / sizeof(wchar_t), L'\0');
    std::memcpy(block.data(), data.data(), data.size());
    std::vector<std::wstring> paths;
    for (size_t from = 0; from < block.size() && paths.size() < kMaxPaths;) {
        const size_t to = std::min(block.find(L'\0', from), block.size());
        paths.push_back(block.substr(from, to - from));
        from = to + 1;
    }
    return openablePaths(std::move(paths));
}

std::vector<std::wstring> droppedPaths(HDROP drop) {
    std::vector<std::wstring> paths;
    const UINT count = std::min<UINT>(DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0), kMaxPaths);
    for (UINT i = 0; i < count; ++i) {
        std::wstring path(DragQueryFileW(drop, i, nullptr, 0) + size_t{1}, L'\0');
        path.resize(DragQueryFileW(drop, i, path.data(), static_cast<UINT>(path.size())));
        paths.push_back(std::move(path));
    }
    return openablePaths(std::move(paths));
}

}  // namespace atom
