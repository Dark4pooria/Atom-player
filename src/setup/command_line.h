// The switches of AtomPlayerSetup.exe and Uninstall.exe. There are no others; anything else is ignored.
#pragma once
#include <string>
#include <string_view>

namespace atom::setup {
struct CommandLine {
    bool silent = false;                 // /S         no window, exit code 0 or 1, the reason for a failure in %TEMP%
    bool update = false;                 // /UPDATE    keeps the folder and the choices of the installed copy, asks nothing
    bool relaunch = false;               // /RELAUNCH  starts the player afterwards
    std::wstring folder;                 // /D=C:\My folder   always last and without quotes
};
CommandLine parseCommandLine(std::wstring_view arguments);   // without the program name
}  // namespace atom::setup
