#include "setup/shortcut.h"
#include <windows.h>
#include <shlobj.h>
#include <propkey.h>
#include <wrl/client.h>
#include "setup/files.h"

using Microsoft::WRL::ComPtr;

namespace atom::setup {

bool writeShortcut(const std::wstring& link, const std::wstring& exe) {
    ComPtr<IShellLinkW> shell;
    ComPtr<IPropertyStore> properties;
    ComPtr<IPersistFile> file;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shell))) ||
        FAILED(shell.As(&properties)) || FAILED(shell.As(&file))) return false;
    wchar_t id[] = L"AtomPlayer.AtomPlayer";
    PROPVARIANT appId{};                                       // SetValue copies it, so there is nothing to free
    appId.vt = VT_LPWSTR;
    appId.pwszVal = id;
    return SUCCEEDED(shell->SetPath(exe.c_str())) && SUCCEEDED(shell->SetWorkingDirectory(parentFolder(exe).c_str())) &&
           SUCCEEDED(shell->SetIconLocation(exe.c_str(), 0)) && SUCCEEDED(shell->SetDescription(L"Play videos and music")) &&
           SUCCEEDED(properties->SetValue(PKEY_AppUserModel_ID, appId)) && SUCCEEDED(properties->Commit()) &&
           SUCCEEDED(file->Save(link.c_str(), TRUE));
}

std::wstring shortcutTarget(const std::wstring& link) {
    ComPtr<IShellLinkW> shell;
    ComPtr<IPersistFile> file;
    wchar_t target[MAX_PATH] = L"";
    if (!fileExists(link) || FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shell))) ||
        FAILED(shell.As(&file)) || FAILED(file->Load(link.c_str(), STGM_READ)) ||
        FAILED(shell->GetPath(target, ARRAYSIZE(target), nullptr, SLGP_RAWPATH))) return {};
    return target;
}

}  // namespace atom::setup
