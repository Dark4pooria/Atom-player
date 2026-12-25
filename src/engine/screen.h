// What the player has to know about the monitor.
#pragma once
#include <windows.h>
#include <optional>

namespace atom {

// The monitor that shows most of the window runs in HDR. Asks the graphics driver: not on the window's thread.
bool shownInHdr(HWND);
void pretendHdr(std::optional<bool>);       // tests only: the answer from now on, nothing = the truth again

}  // namespace atom
