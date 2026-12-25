#include <algorithm>
#include <cmath>
#include "ui/internal.h"
#include "ui/panel.h"
#include "ui/widgets.h"

namespace ui {
namespace {

constexpr float kMargin = glass::panelShadow, kTitle = 38, kSide = 14, kClose = 28, kCross = 14;
constexpr int kFadeMs = 120;

// Its drawing ends where the content does; the body that shows under the pointer reaches beyond it.
Rect closePlace(float width) { return {kMargin + width - kSide - (kClose + kCross) / 2, kMargin + (kTitle - kClose) / 2, kClose, kClose}; }

}  // namespace

Rect Panel::content() const { return {kMargin, kMargin + kTitle, content_.w, content_.h}; }

bool Panel::createPanel(HWND owner, std::wstring title, Size content) {
    title_ = std::move(title);
    content_ = content;
    RECT at{};
    GetWindowRect(owner, &at);
    const float s = monitorScale({(at.left + at.right) / 2, (at.top + at.bottom) / 2});
    const RECT bounds{at.left, at.top, at.left + std::lround((content.w + 2 * kMargin) * s), at.top + std::lround((content.h + kTitle + 2 * kMargin) * s)};
    if (!create({.title = title_, .exStyle = WS_EX_TOOLWINDOW, .owner = owner, .bounds = bounds, .glassMargin = kMargin})) return false;
    auto* close = root().emplace<IconButton>(Icon::Close, kCross);
    close->setBounds(closePlace(content.w));
    close->setTooltip(L"Close");
    close->onClick = [this] { hide(); };
    return true;
}

void Panel::place() {
    // Only the visible box counts: its shadow may hang over the edge of the screen.
    RECT window, owner;
    GetWindowRect(hwnd(), &window);
    const HWND above = GetWindow(hwnd(), GW_OWNER);
    GetWindowRect(above, &owner);
    const int margin = static_cast<int>(std::lround(kMargin * scale())), gap = static_cast<int>(std::lround(10 * scale()));
    const int w = window.right - window.left - 2 * margin, h = window.bottom - window.top - 2 * margin;
    MONITORINFO monitor{sizeof monitor};
    GetMonitorInfoW(placed_ ? MonitorFromRect(&window, MONITOR_DEFAULTTONEAREST) : MonitorFromWindow(above, MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT& work = monitor.rcWork;
    int x = window.left + margin, y = window.top + margin;
    if (!placed_) {
        x = owner.right + gap + w <= work.right ? owner.right + gap : owner.left - gap - w >= work.left ? owner.left - gap - w : owner.right - gap - w;
        y = owner.bottom - h;
    }
    x = std::clamp<int>(x, work.left, std::max<int>(work.left, work.right - w));
    y = std::clamp<int>(y, work.top, std::max<int>(work.top, work.bottom - h));
    SetWindowPos(hwnd(), nullptr, x - margin, y - margin, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    placed_ = true;
}

void Panel::show() {
    if (shown_ || !hwnd()) return;
    shown_ = true;
    place();
    fadeTo(0, 0);
    ShowWindow(hwnd(), SW_SHOW);
    fadeTo(1, kFadeMs);
    if (onVisibility) onVisibility();
}

void Panel::hide() {
    if (!shown_) return;
    shown_ = false;
    ShowWindow(hwnd(), SW_HIDE);
    if (onVisibility) onVisibility();
}

void Panel::onPaint(Painter& p, Size) {
    p.text(title_, {kMargin + kSide, kMargin, content_.w - 2 * kSide - kClose, kTitle}, TextStyle::Title, theme::text);
}

std::optional<LRESULT> Panel::onMessage(UINT msg, WPARAM, LPARAM l) {
    if (msg == WM_NCHITTEST) {
        POINT p{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))};
        ScreenToClient(hwnd(), &p);
        const Point at{p.x / scale(), p.y / scale()};
        const Rect box{kMargin, kMargin, content_.w, content_.h + kTitle};
        if (!box.contains(at)) return HTTRANSPARENT;                       // the shadow is not part of the panel
        return at.y < kMargin + kTitle && !closePlace(content_.w).contains(at) ? HTCAPTION : HTCLIENT;
    }
    if (msg == WM_CLOSE) {
        hide();
        return 0;
    }
    return std::nullopt;
}

}  // namespace ui
