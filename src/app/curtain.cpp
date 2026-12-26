#include "app/curtain.h"

#include <dwmapi.h>

#include <utility>

namespace atom {

std::optional<LRESULT> Curtain::Sheet::onMessage(UINT msg, WPARAM, LPARAM) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    return std::nullopt;
}

void Curtain::close(HWND window, RECT monitor, IDXGISwapChain* film, const ui::Fit& fit) {
    if (closed_ || !sheet_.create({.title = L"", .style = WS_POPUP, .exStyle = WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT, .owner = window, .bounds = monitor, .transparent = true, .activates = false})) return;
    const BOOL still = TRUE;
    DwmSetWindowAttribute(sheet_.hwnd(), DWMWA_TRANSITIONS_FORCEDISABLED, &still, sizeof still);
    {
        const ui::Window::Batch together(sheet_);
        sheet_.showBase(false);
        sheet_.setGround(true);
        sheet_.setPicture(film, {0, 0, monitor.right - monitor.left, monitor.bottom - monitor.top}, fit);
    }
    const HWND above = GetWindow(window, GW_HWNDPREV);                          // below open panels
    SetWindowPos(sheet_.hwnd(), above && above != sheet_.hwnd() ? above : HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    closed_ = true;
    DwmFlush();
}

void Curtain::fall() {
    if (!std::exchange(closed_, false)) return;
    DwmFlush();
    sheet_.setPicture(nullptr, {});                                             // or it would keep the engine's chain
    sheet_.destroy();
}

}  // namespace atom
