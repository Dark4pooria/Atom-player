// What the player has to know about the monitor and the graphics device.
#pragma once
#include <windows.h>
#include <optional>

struct ID3D11Device;

namespace atom {

// The monitor that shows most of the program's window runs in HDR; any window inside it will do for the question.
// Asks the graphics driver: not on the window's thread.
bool shownInHdr(HWND);
void pretendHdr(std::optional<bool>, HMONITOR only = nullptr);      // tests only: the answer from now on, for one monitor or all; nothing = the truth again

// The device is gone for good, as after a new graphics driver or a crash of the old one. Costs next to nothing.
bool deviceLost(ID3D11Device*);
void pretendDeviceLost(bool);               // tests only: no safe call can provoke it

}  // namespace atom
