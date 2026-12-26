// Between the window and full screen. The place of a window and its pixels reach the screen on two ways, so for a moment one would be seen
// without the other. Meanwhile this sheet covers the monitor: with the film where full screen shows it, and black around it. It comes and
// goes within one picture of the screen.
#pragma once
#include "ui/window.h"

namespace atom {

class Curtain {
public:
    ~Curtain() { fall(); }
    // Returns when it is on the screen, right above the window. It takes neither the focus nor the mouse.
    void close(HWND window, RECT monitor, IDXGISwapChain* film, const ui::Fit&);
    void fall();                                            // when all that has changed behind it is there
private:
    struct Sheet : ui::Window {
        std::optional<LRESULT> onMessage(UINT, WPARAM, LPARAM) override;
    };
    Sheet sheet_;
    bool closed_ = false;
};

}  // namespace atom
