// AtomPlayerSetup.exe, and Uninstall.exe when built with ATOM_UNINSTALLER. The switches are in command_line.h.
#include <windows.h>
#include <objbase.h>
#include "core/hardening.h"
#include "setup/command_line.h"
#include "setup/silent.h"
#ifdef ATOM_UNINSTALLER
#include "setup/files.h"
#include "setup/private_copy.h"
#include "setup/remove_window.h"
#else
#include "setup/install_window.h"
#include "setup/resource.h"
#endif

using namespace atom::setup;

namespace {

int showWindow(SetupWindow& window, int show) {
    if (!window.open(show)) {
        MessageBoxW(nullptr, L"Windows could not start the graphics that this program needs. Restart the PC and try again.", L"Atom Player", MB_OK);
        return 1;
    }
    window.run();
    return 0;
}

#ifdef ATOM_UNINSTALLER

std::wstring ownFolder() {
    std::wstring path(32'768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return parentFolder(path);
}

int start(const CommandLine& line, int show) {
    const std::wstring folder = line.folder.empty() ? ownFolder() : line.folder;
    AllowSetForegroundWindow(ASFW_ANY);                    // for the window of the copy
    // Without a copy everything is removed all the same, only this file may stay.
    if (std::wstring ignored; needsPrivateCopy() && startPrivateCopy((line.silent ? L"/S /D=" : L"/D=") + folder, ignored)) return 0;
    if (line.silent) return removeSilently(folder);
    RemoveWindow window(folder);
    return showWindow(window, show);
}

#else

std::span<const uint8_t> payload() {                       // empty in builds for development
    const HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_PAYLOAD), RT_RCDATA);
    const HGLOBAL data = resource ? LoadResource(nullptr, resource) : nullptr;
    return data ? std::span(static_cast<const uint8_t*>(LockResource(data)), SizeofResource(nullptr, resource)) : std::span<const uint8_t>();
}

int start(const CommandLine& line, int show) {
    if (line.silent) return installSilently(line, payload());
    InstallWindow window(line, payload());
    return showWindow(window, show);
}

#endif

}  // namespace

int WINAPI wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR arguments, _In_ int show) {
    atom::hardenProcess();
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    const int code = start(parseCommandLine(arguments), show);
    ui::shutdownGraphics();
    if (com) CoUninitialize();
    return code;
}
