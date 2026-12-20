#include "app/window_frame.h"

#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>

#include "ui/menu.h"

namespace atom {
namespace {

constexpr DWORD kFrameStyles = WS_CAPTION | WS_THICKFRAME;
constexpr int kTopGrip = 5, kFarthest = 1 << 20;
constexpr COLORREF kBorder = RGB(0x3C, 0x3C, 0x3C);

int scaled(int dips, UINT dpi) { return MulDiv(dips, dpi, USER_DEFAULT_SCREEN_DPI); }

// Windows 10 and later keep the grips for resizing outside the visible window: left, right and below.
int gripWidth(UINT dpi) { return GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi); }

MONITORINFO infoOf(HMONITOR monitor) {
    MONITORINFO info{sizeof info};
    GetMonitorInfoW(monitor, &info);
    return info;
}

// A taskbar that hides itself comes back only if the pointer can touch the edge of the screen beneath the window.
void leaveEdgeForTaskbar(RECT& client, HMONITOR monitor) {
    constexpr LONG kEdge = 2;
    APPBARDATA bar{sizeof bar};
    if (!(SHAppBarMessage(ABM_GETSTATE, &bar) & ABS_AUTOHIDE)) return;
    bar.rc = infoOf(monitor).rcMonitor;
    const auto hidesAt = [&bar](UINT edge) {
        bar.uEdge = edge;
        return SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &bar) != 0;
    };
    if (hidesAt(ABE_BOTTOM)) client.bottom -= kEdge;
    if (hidesAt(ABE_TOP)) client.top += kEdge;
    if (hidesAt(ABE_LEFT)) client.left += kEdge;
    if (hidesAt(ABE_RIGHT)) client.right -= kEdge;
}

}  // namespace

RECT WindowFrame::startBounds(const Settings& s) {
    const auto sane = [](int v) { return v > -kFarthest && v < kFarthest; };
    const bool stored = sane(s.windowX) && sane(s.windowY) && sane(s.windowW) && sane(s.windowH) && s.windowW > 0 && s.windowH > 0;
    RECT wanted{s.windowX, s.windowY, 0, 0};
    HMONITOR monitor = nullptr;
    if (stored) {
        wanted.right = wanted.left + s.windowW;
        wanted.bottom = wanted.top + s.windowH;
        monitor = MonitorFromRect(&wanted, MONITOR_DEFAULTTONULL);
    }
    const bool known = monitor != nullptr;
    if (!known) monitor = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);

    const RECT work = infoOf(monitor).rcWork;
    const auto dpi = static_cast<UINT>(GetDpiForSystem());                 // good enough for the grips
    const int grip = gripWidth(dpi), roomW = work.right - work.left + 2 * grip, roomH = work.bottom - work.top + grip;
    const int w = std::min(known ? s.windowW : scaled(kDefault.w, dpi) + 2 * grip, roomW);
    const int h = std::min(known ? s.windowH : scaled(kDefault.h, dpi) + grip, roomH);
    const int right = work.left - grip + roomW - w, bottom = work.top + roomH - h;
    const int x = known ? std::clamp<int>(wanted.left, work.left - grip, right) : (work.left - grip + right) / 2;
    const int y = known ? std::clamp<int>(wanted.top, work.top, bottom) : (work.top + bottom) / 2;
    return {x, y, x + w, y + h};
}

void WindowFrame::attach(HWND hwnd) {
    hwnd_ = hwnd;
    const BOOL dark = TRUE;
    const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof corners);
    DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &kBorder, sizeof kBorder);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    moved();
}

std::optional<LRESULT> WindowFrame::handle(UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_NCCALCSIZE:
        shrinkToClient(*reinterpret_cast<RECT*>(l));                       // the first member of NCCALCSIZE_PARAMS
        return 0;
    case WM_NCHITTEST: return hitTest(w, l);
    case WM_NCACTIVATE: return DefWindowProcW(hwnd_, msg, w, -1);          // -1: nothing to paint
    case WM_GETMINMAXINFO: {
        const UINT scale = dpi();
        const int grip = gripWidth(scale);
        reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {scaled(kSmallest.w, scale) + 2 * grip, scaled(kSmallest.h, scale) + grip};
        return 0;
    }
    }
    return std::nullopt;
}

void WindowFrame::shrinkToClient(RECT& r) const {
    if (fullscreen_) return;
    const int grip = gripWidth(dpi());
    r.left += grip;
    r.right -= grip;
    r.bottom -= grip;
    if (!IsZoomed(hwnd_)) return;
    r.top += grip;                                                         // a maximised window hangs over the edges of the screen
    leaveEdgeForTaskbar(r, MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST));
}

std::optional<LRESULT> WindowFrame::hitTest(WPARAM w, LPARAM l) const {
    if (fullscreen_) return std::nullopt;
    if (const LRESULT hit = DefWindowProcW(hwnd_, WM_NCHITTEST, w, l); hit != HTCLIENT) return hit;
    POINT p{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))};
    ScreenToClient(hwnd_, &p);
    if (IsZoomed(hwnd_) || p.y >= scaled(kTopGrip, dpi())) return std::nullopt;
    RECT client;
    GetClientRect(hwnd_, &client);
    const int corner = gripWidth(dpi());
    return p.x < corner ? HTTOPLEFT : p.x >= client.right - corner ? HTTOPRIGHT : HTTOP;
}

void WindowFrame::moved() {
    if (!fullscreen_ && !IsZoomed(hwnd_) && !IsIconic(hwnd_)) GetWindowRect(hwnd_, &normal_);
}

void WindowFrame::store(Settings& s) const {
    s.windowX = normal_.left;
    s.windowY = normal_.top;
    s.windowW = normal_.right - normal_.left;
    s.windowH = normal_.bottom - normal_.top;
    WINDOWPLACEMENT placement{sizeof placement};
    GetWindowPlacement(hwnd_, &placement);
    s.maximized = IsZoomed(hwnd_) || (IsIconic(hwnd_) && (placement.flags & WPF_RESTORETOMAXIMIZED));
}

void WindowFrame::setFullscreen(bool on) {
    if (on == fullscreen_) return;
    const LONG_PTR style = GetWindowLongPtrW(hwnd_, GWL_STYLE);
    fullscreen_ = on;
    // Without these styles there is no border, shadow or rounding, and Windows takes the window for what it is: full screen.
    SetWindowLongPtrW(hwnd_, GWL_STYLE, on ? style & ~kFrameStyles : style | kFrameStyles);
    if (on) {
        GetWindowRect(hwnd_, &before_);
        coverMonitor();
    } else {
        SetWindowPos(hwnd_, nullptr, before_.left, before_.top, before_.right - before_.left, before_.bottom - before_.top,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

void WindowFrame::coverMonitor() const {
    const RECT r = infoOf(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST)).rcMonitor;
    SetWindowPos(hwnd_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void WindowFrame::systemMenu(POINT screen) const {
    const bool zoomed = IsZoomed(hwnd_) != FALSE;
    const std::vector<ui::MenuItem> items{
        {.id = SC_RESTORE, .text = L"Restore", .enabled = zoomed},
        {.id = SC_MOVE, .text = L"Move", .enabled = !zoomed},
        {.id = SC_SIZE, .text = L"Size", .enabled = !zoomed},
        {.id = SC_MINIMIZE, .text = L"Minimize"},
        {.id = SC_MAXIMIZE, .text = L"Maximize", .enabled = !zoomed},
        ui::MenuItem::line(),
        {.id = SC_CLOSE, .text = L"Close", .shortcut = L"Alt+F4"},
    };
    if (const int command = ui::trackMenu(hwnd_, screen, items).id) PostMessageW(hwnd_, WM_SYSCOMMAND, command, 0);
}

}  // namespace atom
