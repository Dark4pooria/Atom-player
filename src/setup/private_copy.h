// Uninstall.exe cannot delete itself while it runs, only move itself to %TEMP%, and that only works within one drive.
// On another drive it has to continue from a copy.
#pragma once
#include <string>

namespace atom::setup {
bool needsPrivateCopy();                         // this program is on another drive than %TEMP%
// Copies this program to a fresh folder under %TEMP% that only this user can open, and starts it there with these arguments.
// The caller ends at once; uninstall() in the copy waits for that. The copy itself stays in %TEMP%.
bool startPrivateCopy(const std::wstring& arguments, std::wstring& error);
}  // namespace atom::setup
