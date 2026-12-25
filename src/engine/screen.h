// What the player has to know about the monitor and the graphics device.
#pragma once
#include <windows.h>
#include <optional>

struct ID3D11Device;

namespace atom {

// The monitor that shows most of the window runs in HDR. Asks the graphics driver: not on the window's thread.
bool shownInHdr(HWND);
void pretendHdr(std::optional<bool>);       // tests only: the answer from now on, nothing = the truth again

// The device is gone for good, as after a new graphics driver or a crash of the old one. Costs next to nothing.
bool deviceLost(ID3D11Device*);
void pretendDeviceLost(bool);               // tests only: no safe call can provoke it

}  // namespace atom
