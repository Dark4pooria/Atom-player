#include <algorithm>
#include <cmath>
#include "ui/controls.h"
#include "ui/internal.h"
#include "ui/panel.h"

namespace ui {
namespace {

constexpr float kShadow = 20, kTitle = 22;
constexpr int kFadeMs = 120;

class CloseButton : public Widget {
public:
    explicit CloseButton(Panel& panel) : panel_(panel) {}
    void paint(Painter& p) override {
        const Point c{bounds_.x + bounds_.w / 2, bounds_.y + bounds_.h / 2};
        p.circle(c, 6, down_ ? rgb(0x8A8A8A) : hovered() ? theme::glyphOn : rgb(0xB9B9B9));
        p.icon(Icon::Close, bounds_.centered(8.5f, 8.5f), theme::panelTitle);
    }
    bool onMouseDown(const MouseEvent& e) override {
        if (!e.left) return false;
        down_ = true;
        invalidate();
        return true;
    }
    void onMouseUp(const MouseEvent& e) override {
        if (!std::exchange(down_, false)) return;
        invalidate();
        if (bounds_.contains(e.pos)) panel_.hide();
    }
    void onMouseEnter() override { invalidate(); }
    void onMouseLeave() override { invalidate(); }
    void onCaptureLost() override { down_ = false; invalidate(); }
private:
    Panel& panel_; bool down_ = false;
};

}  // namespace

Rect Panel::content() const { return {kShadow, kShadow + kTitle, content_.w, content_.h}; }

bool Panel::createPanel(HWND owner, std::wstring title, Size content) {
    title_ = std::move(title);
    content_ = content;
    RECT at{};
    GetWindowRect(owner, &at);
    const float s = monitorScale({(at.left + at.right) / 2, (at.top + at.bottom) / 2});
    const RECT bounds{at.left, at.top, at.left + std::lround((content.w + 2 * kShadow) * s), at.top + std::lround((content.h + kTitle + 2 * kShadow) * s)};
    if (!create({.title = title_, .exStyle = WS_EX_TOOLWINDOW, .owner = owner, .bounds = bounds, .transparent = true})) return false;
    root().emplace<CloseButton>(*this)->setBounds({kShadow + 2, kShadow + 1, kTitle - 2, kTitle - 2});
    return true;
}

void Panel::place() {
    // Only the visible box counts: its shadow may hang over the edge of the screen.
    RECT window, owner;
    GetWindowRect(hwnd(), &window);
    const HWND above = GetWindow(hwnd(), GW_OWNER);
    GetWindowRect(above, &owner);
    const int margin = static_cast<int>(std::lround(kShadow * scale())), gap = static_cast<int>(std::lround(10 * scale()));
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
    const Rect box{kShadow, kShadow, content_.w, content_.h + kTitle}, title{box.x, box.y, box.w, kTitle};
    drawShadow(p, box, theme::panelRadius, kShadow * 0.8f, 0.5f);
    p.fillRounded(box, theme::panelRadius, theme::panel);
    p.pushClip(title);
    p.gradient(box, theme::panelRadius, rgb(0x2B2B2B), theme::panelTitle);
    p.popClip();
    p.line({title.x, title.bottom() - hairline(p) / 2}, {title.right(), title.bottom() - hairline(p) / 2}, rgb(0x1C1C1C));
    p.strokeRounded(box, theme::panelRadius, rgb(0x101010));
    p.strokeRounded(box.inset(hairline(p), hairline(p)), theme::panelRadius - 1, white(0.09f));
    p.text(title_, title.inset(kTitle + 4, 0), TextStyle::Body, theme::text, Align::Center);
}

std::optional<LRESULT> Panel::onMessage(UINT msg, WPARAM, LPARAM l) {
    if (msg == WM_NCHITTEST) {
        POINT p{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))};
        ScreenToClient(hwnd(), &p);
        const Point at{p.x / scale(), p.y / scale()};
        const Rect box{kShadow, kShadow, content_.w, content_.h + kTitle};
        if (!box.contains(at)) return HTTRANSPARENT;                       // the shadow is not part of the panel
        return at.y < kShadow + kTitle && at.x > kShadow + kTitle ? HTCAPTION : HTCLIENT;
    }
    if (msg == WM_CLOSE) {
        hide();
        return 0;
    }
    return std::nullopt;
}

}  // namespace ui
