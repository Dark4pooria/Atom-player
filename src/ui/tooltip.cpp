#include <algorithm>
#include <cmath>
#include "ui/controls.h"
#include "ui/internal.h"

namespace ui {
namespace {

constexpr float kShadow = 12, kPadX = 8, kPadY = 4, kLine = 15, kMaxText = 420;      // solid, not glass: it is gone in a second

class Tooltip : public Window {
public:
    void show(const std::wstring& text, POINT anchor, bool above) {
        const float wanted = monitorScale(anchor);
        if (hwnd() && scale() != wanted) destroy();           // a hidden window does not follow the monitor's DPI
        if (!hwnd()) {
            const RECT at{anchor.x, anchor.y, anchor.x + 1, anchor.y + 1};
            if (!create({.exStyle = WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_TRANSPARENT, .bounds = at, .transparent = true, .activates = false})) return;
        }
        if (text != text_) {
            text_ = text;
            textWidth_ = std::min(kMaxText, std::ceil(measureText(text, TextStyle::Small)));
            invalidate();
        }
        const auto px = [this](float v) { return static_cast<int>(std::lround(v * scale())); };
        const int margin = px(kShadow), w = px(textWidth_ + 2 * kPadX), h = px(kLine + 2 * kPadY);
        MONITORINFO monitor{sizeof monitor};
        GetMonitorInfoW(MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST), &monitor);
        const RECT& area = monitor.rcMonitor;
        int x = above ? anchor.x - w / 2 : anchor.x;
        int y = above ? anchor.y - h : anchor.y + px(20);
        if (!above && y + h > area.bottom) y = anchor.y - h - px(6);
        x = std::clamp<int>(x, area.left + 2, std::max<int>(area.left + 2, area.right - w - 2));
        y = std::max<int>(y, area.top + 2);
        SetWindowPos(hwnd(), HWND_TOPMOST, x - margin, y - margin, w + 2 * margin, h + 2 * margin,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOOWNERZORDER);
        paintNow();
    }
    void hide() { if (isVisible()) ShowWindow(hwnd(), SW_HIDE); }
    bool isVisible() const { return hwnd() && IsWindowVisible(hwnd()); }
protected:
    void onPaint(Painter& p, Size size) override {
        const Rect box{kShadow, kShadow, size.w - 2 * kShadow, size.h - 2 * kShadow};
        drawShadow(p, box, theme::controlRadius, kShadow * 0.8f, 0.45f);
        p.fillRounded(box, theme::controlRadius, glass::solid);
        p.strokeRounded(box, theme::controlRadius, glass::edge);
        p.text(text_, box.inset(kPadX - 1, 0), TextStyle::Small, theme::text, Align::Center);
    }
    std::optional<LRESULT> onMessage(UINT msg, WPARAM, LPARAM) override {
        if (msg == WM_NCHITTEST) return HTTRANSPARENT;
        return std::nullopt;
    }
private:
    std::wstring text_; float textWidth_ = 0;
};

std::unique_ptr<Tooltip> g_tooltip;

}  // namespace

void showTooltip(const std::wstring& text, POINT anchor, bool above) {
    if (!g_tooltip) g_tooltip = std::make_unique<Tooltip>();
    g_tooltip->show(text, anchor, above);
}

void hideTooltip() { if (g_tooltip) g_tooltip->hide(); }
bool tooltipVisible() { return g_tooltip && g_tooltip->isVisible(); }
void releaseTooltip() { g_tooltip.reset(); }

}  // namespace ui
