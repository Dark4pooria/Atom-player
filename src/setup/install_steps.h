// What installing and uninstalling do, without any UI. Per user, no administrator rights.
#pragma once
#include <functional>
#include <span>
#include <string>
#include "core/version.h"

namespace atom::setup {
struct InstallOptions {
    std::wstring folder;                 // default: %LOCALAPPDATA%\Programs\Atom Player, or the folder of the installed copy
    bool desktopShortcut = true, startMenuShortcut = true, openWith = true;
    bool update = false;                 // keep the user's earlier choices (stored under HKCU\Software\AtomPlayer)
    bool closePlayer = true;             // false: a player that is open stops the install instead
};
struct ExistingInstall { bool found = false; std::wstring folder; Version version; InstallOptions options; };
ExistingInstall findExisting();
InstallOptions defaultOptions();
// The folder install() really uses: the chosen one, or "Atom Player" inside it when it already holds other things.
// Empty when Atom Player cannot go there: not a full path, too long, with a % in it, on a network drive, inside the Windows
// folder, or where another account could swap it (its folder, or behind its link).
std::wstring installFolderFor(const std::wstring& chosen);
uint64_t requiredBytes(std::span<const uint8_t> payload);
// False on exFAT and FAT32 drives: every account on this PC can change the program there. Worth a remark next to the folder.
bool driveHasPermissions(const std::wstring& folder);

using Progress = std::function<bool(double fraction, const std::wstring& what)>;    // false = cancel
// Closes a running Atom Player politely (WM_CLOSE, waits up to 10 s), extracts, writes shortcuts, "Open with",
// Default apps capabilities and the Apps & features entry. On cancel or failure it puts back what was there before.
// Only this user, SYSTEM and Administrators can change the folder afterwards. Links inside it are never followed.
// True with a text in error: installed, but a shortcut could not be created.
bool install(const InstallOptions&, std::span<const uint8_t> payload, const Progress&, std::wstring& error);
// Removes only what install() created plus downloaded updates and the cache; settings only if asked. Never deletes foreign files.
// Waits for an Uninstall.exe from that folder to end first (see private_copy.h).
bool uninstall(const std::wstring& folder, bool removeSettings, const Progress&, std::wstring& error);
bool launch(const std::wstring& folder);
// Waits as long as a window of the player in this folder is open. False if there was none.
bool waitForPlayers(const std::wstring& folder);
}  // namespace atom::setup
