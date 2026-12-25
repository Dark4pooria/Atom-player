#include "ui/controls.h"

namespace ui {

CaptionButtons::CaptionButtons(bool withMaximize)
    : buttons_(withMaximize ? std::vector{Button::Minimize, Button::Maximize, Button::Close} : std::vector{Button::Minimize, Button::Close}) {}

Rect CaptionButtons::buttonBounds(Button button) const {
    for (size_t i = 0; i < buttons_.size(); ++i)
        if (buttons_[i] == button) return {bounds_.x + i * kWidth, bounds_.bottom() - kHeight, kWidth, kHeight};
    return {};
}

CaptionButtons::Button CaptionButtons::buttonAt(Point p) const {
    if (!bounds_.contains(p)) return Button::None;
    const auto i = static_cast<size_t>((p.x - bounds_.x) / kWidth);
    return buttons_[std::min(i, buttons_.size() - 1)];
}

void CaptionButtons::setMaximized(bool maximized) {
    if (maximized == maximized_) return;
    maximized_ = maximized;
    invalidate();
}

void CaptionButtons::setActive(bool active) {
    if (active == active_) return;
    active_ = active;
    invalidate();
}

void CaptionButtons::setHot(Button hot, Button down) {
    if (hot == hot_ && down == down_) return;
    hot_ = hot;
    down_ = down;
    invalidate();
}

void CaptionButtons::maximizeHover(bool on) {
    if (on) setHot(Button::Maximize, down_);
    else if (hot_ == Button::Maximize) setHot(Button::None, Button::None);
}

void CaptionButtons::maximizePress(bool down) {
    const bool click = !down && down_ == Button::Maximize && hot_ == Button::Maximize;
    setHot(hot_, down ? Button::Maximize : Button::None);
    if (click && onButton) onButton(Button::Maximize);
}

std::wstring CaptionButtons::tooltipAt(Point p) const {
    switch (buttonAt(p)) {
    case Button::Minimize: return L"Minimize";
    case Button::Maximize: return maximized_ ? L"Restore" : L"Maximize";
    case Button::Close: return L"Close";
    default: return {};
    }
}

void CaptionButtons::paint(Painter& p) {
    constexpr float kIcon = 16;
    for (const Button button : buttons_) {
        const Rect cell = buttonBounds(button);
        const bool hover = hot_ == button && (down_ == Button::None || down_ == button), close = button == Button::Close;
        if (hover) p.fillRounded(cell, theme::controlRadius, close ? (down_ == button ? withAlpha(theme::closeHover, 0.7f) : theme::closeHover)
                                                                   : down_ == button ? theme::controlDown : theme::controlHover);
        const Icon icon = close ? Icon::Close : button == Button::Minimize ? Icon::Minus : maximized_ ? Icon::Restore : Icon::Maximize;
        p.icon(icon, cell.centered(kIcon, kIcon), hover && close ? theme::onAccent : active_ || hover ? theme::glyph : theme::textQuiet);
    }
}

bool CaptionButtons::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    const Button at = buttonAt(e.pos);
    setHot(at, at);
    return at != Button::None;
}

void CaptionButtons::onMouseMove(const MouseEvent& e) { setHot(buttonAt(e.pos), down_); }

void CaptionButtons::onMouseUp(const MouseEvent& e) {
    if (!e.left) return;
    const Button pressed = down_, at = buttonAt(e.pos);
    setHot(at, Button::None);
    if (pressed != Button::None && at == pressed && onButton) onButton(pressed);
}

void CaptionButtons::onMouseLeave() { setHot(Button::None, down_); }
void CaptionButtons::onCaptureLost() { setHot(hot_, Button::None); }

}  // namespace ui
