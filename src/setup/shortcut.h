// Windows shortcuts (.lnk). COM must be initialised on the calling thread.
#pragma once
#include <string>

namespace atom::setup {
bool writeShortcut(const std::wstring& link, const std::wstring& exe);       // with the taskbar identity of Atom Player
std::wstring shortcutTarget(const std::wstring& link);                       // "" if there is no readable shortcut
}  // namespace atom::setup
