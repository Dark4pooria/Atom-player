// Popup menus on glass, with submenus, check marks and shortcuts.
#pragma once
#include "ui/window.h"

namespace ui {

struct MenuItem {
    int id = 0; std::wstring text; std::wstring shortcut;
    bool enabled = true, checked = false, separator = false;
    std::vector<MenuItem> children;
    static MenuItem line() { MenuItem m; m.separator = true; return m; }
};

struct MenuResult {
    int id = 0;             // 0 = dismissed
    int move = 0;           // menu bars: -1 / +1 when Left / Right left the top menu or the pointer moved to a neighbour
};
// Modal: runs its own message loop and returns the choice. Stays on the monitor, flips when there is no room.
// Arrow keys, Enter, Esc and letters work. `neighbour` (optional) maps a screen point to -1/+1/0 for menu bars.
MenuResult trackMenu(HWND owner, POINT screen, const std::vector<MenuItem>& items,
                     std::function<int(POINT)> neighbour = nullptr, int minWidthPx = 0);
bool menuOpen();

}  // namespace ui
