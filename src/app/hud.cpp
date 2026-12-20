#include "app/hud.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "ui/menu.h"

namespace atom {
namespace {

using namespace ui;

constexpr float kShadow = 24, kHeight = 44, kWidth = 820, kSide = 40, kBottom = 48, kRadius = 12;
constexpr UINT kRestMs = 2500, kFadeInMs = 140, kFadeOutMs = 260;
constexpr UINT_PTR kRestTimer = 1, kHideTimer = 2;

}  // namespace

Hud::Hud(App& app, CommandHost& host) : bar_(root().emplace<ControlBar>(app, host, true)) {}

bool Hud::createFor(HWND owner) {
    RECT at;
    GetWindowRect(owner, &at);
    return create({.title = L"Atom Player controls", .exStyle = WS_EX_TOOLWINDOW, .owner = owner, .bounds = {at.left, at.top, at.left + 10, at.top + 10},
                   .transparent = true, .activates = false});
}

// Centred near the bottom of the monitor that the full screen covers.
void Hud::place() {
    MONITORINFO monitor{sizeof monitor};
    GetMonitorInfoW(MonitorFromWindow(GetWindow(hwnd(), GW_OWNER), MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT& screen = monitor.rcMonitor;
    SetWindowPos(hwnd(), nullptr, screen.left, screen.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);      // takes on the monitor's scale
    const float s = scale(), screenWidth = (screen.right - screen.left) / s;
    const auto px = [s](float v) { return static_cast<int>(std::lround(v * s)); };
    const int width = px(std::min(kWidth, screenWidth - 2 * kSide) + 2 * kShadow), height = px(kHeight + 2 * kShadow);
    SetWindowPos(hwnd(), nullptr, screen.left + (screen.right - screen.left - width) / 2, screen.bottom - px(kBottom - kShadow) - height, width, height,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

void Hud::begin() {
    GetCursorPos(&pointer_);
    lastMove_ = GetTickCount64();
    SetTimer(hwnd(), kRestTimer, kRestMs, nullptr);             // hides the pointer
}

void Hud::end() {
    KillTimer(hwnd(), kRestTimer);
    KillTimer(hwnd(), kHideTimer);
    shown_ = pointerOn_ = false;
    ShowWindow(hwnd(), SW_HIDE);
    wakePointer(true);
}

void Hud::wakePointer(bool awake) {
    if (awake == awake_) return;
    awake_ = awake;
    if (onPointer) onPointer();
}

void Hud::show() {
    lastMove_ = GetTickCount64();
    if (shown_) return;
    shown_ = true;
    KillTimer(hwnd(), kHideTimer);
    refresh(kAll);
    if (!IsWindowVisible(hwnd())) {
        place();
        fadeTo(0, 0);
        ShowWindow(hwnd(), SW_SHOWNOACTIVATE);
    }
    fadeTo(1, kFadeInMs);
    SetTimer(hwnd(), kRestTimer, kRestMs, nullptr);
}

void Hud::fadeOut() {
    wakePointer(false);
    if (!std::exchange(shown_, false)) return;
    fadeTo(0, kFadeOutMs);
    SetTimer(hwnd(), kHideTimer, kFadeOutMs + 20, nullptr);
}

// Windows also reports the pointer when a window appears beneath it.
void Hud::pointerAt(POINT screen) {
    if (screen.x == pointer_.x && screen.y == pointer_.y) return;
    pointer_ = screen;
    wakePointer(true);
    show();
}

// One timer per rest, however much the mouse moves: it looks back instead of being set again with every move.
void Hud::restCheck() {
    const ULONGLONG rested = GetTickCount64() - lastMove_;
    const bool busy = pointerOn_ || menuOpen() || bar_->interacting();
    if (busy || rested + USER_TIMER_MINIMUM < kRestMs) {
        SetTimer(hwnd(), kRestTimer, busy ? kRestMs : static_cast<UINT>(kRestMs - rested), nullptr);
        return;
    }
    KillTimer(hwnd(), kRestTimer);
    fadeOut();
}

void Hud::refresh(uint32_t changes) { if (shown_) bar_->refresh(changes, false, true); }

void Hud::onLayout(Size size) { bar_->setBounds(Rect{0, 0, size.w, size.h}.inset(kShadow, kShadow)); }

void Hud::onPaint(Painter& p, Size size) {
    const Rect box = Rect{0, 0, size.w, size.h}.inset(kShadow, kShadow);
    const float line = 1 / p.scale();
    drawShadow(p, box, kRadius, kShadow * 0.8f, 0.5f);
    p.fillRounded(box, kRadius, rgb(0x242524, 0.94f));
    p.strokeRounded(box, kRadius, rgb(0x0A0A0A, 0.9f));
    p.strokeRounded(box.inset(line, line), kRadius - line, {1, 1, 1, 0.13f});
}

std::optional<LRESULT> Hud::onMessage(UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_NCHITTEST: {
        POINT at{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))};
        ScreenToClient(hwnd(), &at);
        const Size s = size();
        return Rect{0, 0, s.w, s.h}.inset(kShadow, kShadow).contains({at.x / scale(), at.y / scale()}) ? HTCLIENT : HTTRANSPARENT;
    }
    case WM_MOUSEMOVE: {
        POINT at{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))};
        ClientToScreen(hwnd(), &at);
        pointerAt(at);
        pointerOn_ = awake_;
        break;
    }
    case WM_MOUSELEAVE:
        pointerOn_ = false;
        lastMove_ = GetTickCount64();
        break;
    case WM_TIMER:
        if (w == kRestTimer) return restCheck(), 0;
        if (w != kHideTimer) break;
        KillTimer(hwnd(), kHideTimer);
        ShowWindow(hwnd(), SW_HIDE);
        return 0;
    }
    return std::nullopt;
}

}  // namespace atom
