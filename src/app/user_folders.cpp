#include "app/user_folders.h"

#include <windows.h>
#include <shlobj.h>

namespace atom {
namespace {

struct Known { const KNOWNFOLDERID& id; const wchar_t* name; };
const Known& known(UserFolder folder) {
    static const Known all[] = {{FOLDERID_Videos, L"Videos"}, {FOLDERID_Music, L"Music"}, {FOLDERID_Downloads, L"Downloads"}};
    return all[static_cast<int>(folder)];
}
std::wstring g_root;

}  // namespace

void setUserFoldersRoot(const std::wstring& folder) { g_root = folder; }

std::wstring userFolderPath(UserFolder folder) {
    if (!g_root.empty()) return g_root + L'\\' + known(folder).name;
    PWSTR found = nullptr;
    const HRESULT hr = SHGetKnownFolderPath(known(folder).id, KF_FLAG_DONT_VERIFY, nullptr, &found);
    const std::wstring path = SUCCEEDED(hr) ? found : L"";
    CoTaskMemFree(found);
    return path;
}

}  // namespace atom
