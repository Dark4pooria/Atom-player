#include "app/library_notices.h"

#include <cmath>

namespace atom {
namespace {

using namespace ui;

constexpr float kSquare = 100, kTitleGap = 18, kTitle = 24, kButtonGap = 18, kButton = 23;

// Whole DIPs, so that the dashes and the button edges stay sharp.
Rect block(Rect area, float w, float h) { return {std::floor(area.x + (area.w - w) / 2), std::floor(area.y + (area.h - h) / 2), w, h}; }

}  // namespace

DropArea::DropArea(std::function<void()> openMedia) : open_(emplace<PushButton>(L"Open media\u2026")) { open_->onClick = std::move(openMedia); }

void DropArea::setActive(bool active) {
    if (active == active_) return;
    active_ = active;
    invalidate();
}

void DropArea::layout() {
    const float w = open_->preferredWidth(), h = kSquare + kTitleGap + kTitle + kButtonGap + kButton;
    const Rect b = block(bounds_, w, h);
    open_->setBounds({b.x, b.bottom() - kButton, w, kButton});
}

void DropArea::paint(Painter& p) {
    p.fill(bounds_, theme::list);
    const Rect b = block(bounds_, kSquare, kSquare + kTitleGap + kTitle + kButtonGap + kButton), square{b.x, b.y, kSquare, kSquare};
    const Color ink = active_ ? theme::dropActive : theme::dropOutline;
    if (active_) p.fillRounded(square, 18, {1, 1, 1, 0.06f});
    p.strokeRounded(square, 18, ink, 2.5f, true);
    p.icon(Icon::ArrowDown, square.inset(16, 16), ink);
    p.text(L"Drop media here", {bounds_.x, square.bottom() + kTitleGap, bounds_.w, kTitle}, TextStyle::Large, active_ ? theme::text : theme::textSecondary, Align::Center);
}

void LibraryNotice::set(Content content) {
    if (content == content_) return;
    content_ = std::move(content);
    invalidate();
}

void LibraryNotice::paint(Painter& p) {
    p.fill(bounds_, theme::list);
    if (content_.title.empty()) return;
    const Rect b = block(bounds_, 40, 92);
    p.icon(content_.icon, {b.x, b.y, 40, 40}, rgb(0x5C5C5C));
    p.text(content_.title, {bounds_.x + 12, b.y + 48, bounds_.w - 24, 24}, TextStyle::Large, theme::textSecondary, Align::Center);
    p.text(content_.detail, {bounds_.x + 12, b.y + 74, bounds_.w - 24, 18}, TextStyle::Body, theme::textSecondary, Align::Center);
}

}  // namespace atom
