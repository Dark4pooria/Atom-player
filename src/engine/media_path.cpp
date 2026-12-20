#include "engine/media_path.h"

#include <windows.h>
#include <shlwapi.h>

#include "core/media_types.h"

namespace atom {

namespace {

bool same(std::wstring_view a, const wchar_t* b) { return StrCmpICW(std::wstring(a).c_str(), b) == 0; }

bool isDrivePath(std::wstring_view path) {      // "C:\..." without alternate streams or a hidden "http:"
    return path.size() > 3 && iswascii(path[0]) && iswalpha(path[0]) && path[1] == L':' && path[2] == L'\\' &&
           path.find(L':', 2) == path.npos;
}

bool isSharePath(std::wstring_view path) {      // "server\share\...". "\\.\" and "\\?\" are devices, not servers.
    const size_t serverEnd = path.find(L'\\');
    if (serverEnd == path.npos || serverEnd == 0 || path.find(L':') != path.npos) return false;
    const std::wstring_view server = path.substr(0, serverEnd), rest = path.substr(serverEnd + 1);
    const size_t shareEnd = rest.find(L'\\');
    if (shareEnd == rest.npos || shareEnd == 0) return false;
    if (server == L"." || server == L"?" || server.find(L'@') != server.npos) return false;
    const std::wstring_view share = rest.substr(0, shareEnd);
    return !same(share, L"pipe") && !same(share, L"mailslot") && !same(share, L"IPC$");
}

}  // namespace

std::optional<std::wstring> localMediaPath(const std::wstring& path) {
    if (path.empty() || path.find(L'\0') != path.npos || path.find(L"://") != path.npos) return std::nullopt;
    std::wstring full(GetFullPathNameW(path.c_str(), 0, nullptr, nullptr), L'\0');
    if (full.empty()) return std::nullopt;
    full.resize(GetFullPathNameW(path.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr));

    const std::wstring_view view = full;
    bool allowed;
    if (view.starts_with(L"\\\\?\\UNC\\")) allowed = isSharePath(view.substr(8));
    else if (view.starts_with(L"\\\\?\\")) allowed = isDrivePath(view.substr(4));
    else if (view.starts_with(L"\\\\")) allowed = isSharePath(view.substr(2));
    else allowed = isDrivePath(view);
    if (!allowed) return std::nullopt;
    return longPath(full);
}

}  // namespace atom
