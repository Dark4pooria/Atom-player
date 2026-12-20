#include "app/title_bar.h"

#include <algorithm>
#include <cmath>

namespace atom {
namespace {

using namespace ui;

constexpr float kFirst = 16, kStep = 20, kRadius = 6, kReach = 10, kButtonsRight = kFirst + 2 * kStep + kReach;

struct Light { TitleBar::Button button; Icon glyph; Color color; };
constexpr Light kLights[] = {
    {TitleBar::Button::Close, Icon::Close, theme::close},
    {TitleBar::Button::Minimize, Icon::Minus, theme::minimize},
    {TitleBar::Button::Zoom, Icon::Plus, theme::zoom},
};

Color darker(Color c) { return {c.r * 0.72f, c.g * 0.72f, c.b * 0.72f, c.a}; }

}  // namespace

TitleBar::TitleBar() {
    update_ = emplace<PushButton>(L"");
    update_->isDefault = true;
    update_->setVisible(false);
    update_->onClick = [this] { if (onUpdate) onUpdate(); };
}

void TitleBar::setTitle(std::wstring title) {
    if (title == title_) return;
    title_ = std::move(title);
    invalidate();
}

void TitleBar::setActive(bool active) {
    if (active == active_) return;
    active_ = active;
    invalidate();
}

void TitleBar::setUpdate(std::wstring text, std::wstring tooltip) {
    update_->setVisible(!text.empty());
    update_->setText(std::move(text));
    update_->setTooltip(std::move(tooltip));
    layout();
}

TitleBar::Button TitleBar::buttonAt(Point p) const {
    if (!bounds_.contains(p)) return Button::None;
    for (int i = 0; i < 3; ++i)
        if (std::abs(p.x - bounds_.x - kFirst - i * kStep) < kReach) return kLights[i].button;
    return Button::None;
}

bool TitleBar::isZoomButton(Point p) const { return visible() && buttonAt(p) == Button::Zoom; }

bool TitleBar::isDragArea(Point p) const {
    return visible() && bounds_.contains(p) && buttonAt(p) == Button::None && !(update_->visible() && update_->bounds().contains(p));
}

void TitleBar::setHot(bool overButtons, Button down) {
    if (overButtons == overButtons_ && down == down_) return;
    overButtons_ = overButtons;
    down_ = down;
    invalidate();
}

void TitleBar::zoomHover(bool on) {
    zoomHovered_ = on;
    setHot(on, on ? down_ : Button::None);
}

void TitleBar::zoomPress(bool down) {
    const bool click = !down && down_ == Button::Zoom && zoomHovered_;
    setHot(overButtons_, down ? Button::Zoom : Button::None);
    if (click && onButton) onButton(Button::Zoom);
}

void TitleBar::layout() {
    const float w = update_->preferredWidth();
    update_->setBounds({bounds_.right() - w - 8, bounds_.y + 4, w, 20});
    invalidate();
}

void TitleBar::paint(Painter& p) {
    p.gradient(bounds_, 0, theme::titleTop, theme::titleBottom);
    p.line({bounds_.x, bounds_.y + 0.5f}, {bounds_.right(), bounds_.y + 0.5f}, theme::titleHighlight);
    for (int i = 0; i < 3; ++i) {
        const Point c{bounds_.x + kFirst + i * kStep, bounds_.y + 14};
        const Color base = active_ || overButtons_ ? kLights[i].color : theme::lightInactive;
        p.circle(c, kRadius, down_ == kLights[i].button ? darker(base) : base);
        if (overButtons_) p.icon(kLights[i].glyph, {c.x - 4, c.y - 4, 8, 8}, {0, 0, 0, 0.6f});
    }
    const float side = std::max(kButtonsRight, update_->visible() ? bounds_.right() - update_->bounds().x : 0.0f) + 8;
    p.text(title_, bounds_.inset(side, 0), TextStyle::Title, active_ ? theme::text : theme::textSecondary, Align::Center);
}

bool TitleBar::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    setHot(overButtons_, buttonAt(e.pos));
    return down_ != Button::None;
}

void TitleBar::onMouseMove(const MouseEvent& e) { setHot(buttonAt(e.pos) != Button::None, down_); }

void TitleBar::onMouseUp(const MouseEvent& e) {
    const Button pressed = down_;
    setHot(buttonAt(e.pos) != Button::None, Button::None);
    if (pressed != Button::None && buttonAt(e.pos) == pressed && onButton) onButton(pressed);
}

void TitleBar::onMouseLeave() { setHot(false, down_); }
void TitleBar::onCaptureLost() { setHot(overButtons_, Button::None); }

}  // namespace atom
