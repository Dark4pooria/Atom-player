#include "app/file_dialogs.h"

#include <commctrl.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <span>

#include "core/media_types.h"

namespace atom {
namespace {

using Microsoft::WRL::ComPtr;

// The dialog runs its own message loop, inside the command that opened it. Until it has ended the program cannot.
LRESULT CALLBACK closeFirst(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR dialog) {
    if (msg == WM_CLOSE || msg == WM_DESTROY || (msg == WM_ENDSESSION && w))
        reinterpret_cast<IFileOpenDialog*>(dialog)->Close(HRESULT_FROM_WIN32(ERROR_CANCELLED));
    return DefSubclassProc(hwnd, msg, w, l);
}

std::wstring pattern(std::span<const wchar_t* const> extensions) {
    std::wstring all;
    for (const wchar_t* extension : extensions) all.append(all.empty() ? L"*" : L";*").append(extension);
    return all;
}

std::vector<std::wstring> paths(IFileOpenDialog* dialog) {
    std::vector<std::wstring> chosen;
    ComPtr<IShellItemArray> items;
    DWORD count = 0;
    if (FAILED(dialog->GetResults(&items)) || FAILED(items->GetCount(&count))) return chosen;
    for (DWORD i = 0; i < count; ++i) {
        ComPtr<IShellItem> item;
        wchar_t* path = nullptr;
        if (SUCCEEDED(items->GetItemAt(i, &item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) chosen.emplace_back(path);
        CoTaskMemFree(path);
    }
    return chosen;
}

struct Question {
    const wchar_t* title;
    FILEOPENDIALOGOPTIONS options;
    std::vector<COMDLG_FILTERSPEC> filters;
    std::wstring folder;
};

std::vector<std::wstring> ask(HWND owner, const Question& question) {
    static bool asking = false;                             // the panels stay usable meanwhile, and so do their buttons
    if (asking) return {};
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return {};
    FILEOPENDIALOGOPTIONS options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | question.options | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR | FOS_DONTADDTORECENT);
    dialog->SetTitle(question.title);
    if (!question.filters.empty()) dialog->SetFileTypes(static_cast<UINT>(question.filters.size()), question.filters.data());
    ComPtr<IShellItem> folder;
    if (!question.folder.empty() && SUCCEEDED(SHCreateItemFromParsingName(question.folder.c_str(), nullptr, IID_PPV_ARGS(&folder)))) dialog->SetFolder(folder.Get());

    SetWindowSubclass(owner, closeFirst, 0, reinterpret_cast<DWORD_PTR>(dialog.Get()));
    asking = true;
    const HRESULT answer = dialog->Show(owner);
    asking = false;
    RemoveWindowSubclass(owner, closeFirst, 0);
    return SUCCEEDED(answer) ? paths(dialog.Get()) : std::vector<std::wstring>();
}

}  // namespace

std::vector<std::wstring> chooseMedia(HWND owner) {
    const std::wstring media = pattern(mediaExtensions());
    return ask(owner, {L"Open files", FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST, {{L"Video and sound", media.c_str()}, {L"All files", L"*.*"}}, {}});
}

std::vector<std::wstring> chooseFolder(HWND owner) { return ask(owner, {L"Open folder", FOS_PICKFOLDERS | FOS_ALLOWMULTISELECT, {}, {}}); }

std::vector<std::wstring> chooseSubtitles(HWND owner, const std::wstring& videoFile) {
    const std::wstring subtitles = pattern(subtitleExtensions());
    const size_t slash = videoFile.find_last_of(L'\\');
    return ask(owner, {L"Add subtitles", FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST, {{L"Subtitles", subtitles.c_str()}},
                       slash == videoFile.npos ? std::wstring() : videoFile.substr(0, slash + 1)});
}

}  // namespace atom
