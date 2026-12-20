// Where installing writes to. Tests point all of it at scratch places and never touch the real ones.
#pragma once
#include <windows.h>
#include <string>

namespace atom::setup {

struct Locations {
    HKEY registry = HKEY_CURRENT_USER;
    std::wstring programs;                 // the default install folder goes in here
    std::wstring startMenu, desktop;       // folders for shortcuts
    std::wstring profile;                  // outside of it other accounts may have rights
    std::wstring user;                     // who installs, as SID text
    bool tellExplorer = true;              // announce changed file types
    DWORD closeTimeoutMs = 10'000;         // how long a running player may take to close
};
const Locations& locations();              // the user's own folders unless replaced
void replaceLocations(Locations);          // tests only; setDataRoot() moves the update, cache and settings folders

}  // namespace atom::setup
