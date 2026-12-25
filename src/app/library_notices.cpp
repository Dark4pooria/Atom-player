#include "app/library_notices.h"

#include <algorithm>
#include <cmath>

namespace atom {
namespace {

using namespace ui;

constexpr float kSquare = 100, kSmallestSquare = 40, kTitleGap = 14, kTitle = 24, kButtonGap = 14, kButton = 28, kAround = 8;

// Whole DIPs, so that the dashes and the button edges stay sharp.
Rect block(Rect area, float w, float h) { return {std::floor(area.x + (area.w - w) / 2), std::floor(area.y + (area.h - h) / 2), w, h}; }

// The square above the words shrinks in a low window, and goes in the end.
float squareIn(Rect area) {
    const float room = std::floor(area.h - 2 * kAround - kTitleGap - kTitle - kButtonGap - kButton);
    return room < kSmallestSquare ? 0 : std::min(room, kSquare);
}
float heightIn(Rect area) { return squareIn(area) + kTitleGap + kTitle + kButtonGap + kButton; }

}  // namespace

DropArea::DropArea(std::function<void()> openMedia) : open_(emplace<PushButton>(L"Open media\u2026")) {
    open_->isDefault = true;
    open_->setTooltip(L"Open files (Ctrl+O)");
    open_->onClick = std::move(openMedia);
}

void DropArea::setActive(bool active) {
    if (active == active_) return;
    active_ = active;
    invalidate();
}

void DropArea::layout() {
    const float w = open_->preferredWidth();
    const Rect b = block(bounds_, w, heightIn(bounds_));
    open_->setBounds({b.x, b.bottom() - kButton, w, kButton});
}

void DropArea::paint(Painter& p) {
    p.fill(bounds_, theme::sheet);
    const float side = squareIn(bounds_);
    const Rect b = block(bounds_, side, heightIn(bounds_)), square{b.x, b.y, side, side};
    if (side > 0) {
        if (active_) p.fillRounded(square, side * 0.18f, theme::tileVideo);
        p.strokeRounded(square, side * 0.18f, theme::drop, 2, true);
        p.icon(Icon::ArrowDown, square.centered(side * 0.4f, side * 0.4f), theme::drop);
    }
    p.text(L"Drop media here", {bounds_.x, square.bottom() + kTitleGap, bounds_.w, kTitle}, TextStyle::Large, theme::text, Align::Center);
}

void LibraryNotice::set(Content content) {
    if (content == content_) return;
    content_ = std::move(content);
    invalidate();
}

void LibraryNotice::paint(Painter& p) {
    p.fill(bounds_, theme::sheet);
    if (content_.title.empty()) return;
    constexpr float kIcon = 40, kSide = 14;
    const Rect b = block(bounds_, kIcon, content_.detail.empty() ? 74.0f : 96.0f);
    p.icon(content_.icon, {b.x, b.y, kIcon, kIcon}, theme::textQuiet);
    p.text(content_.title, {bounds_.x + kSide, b.y + 50, bounds_.w - 2 * kSide, 24}, TextStyle::Large, theme::text, Align::Center);
    p.text(content_.detail, {bounds_.x + kSide, b.y + 78, bounds_.w - 2 * kSide, 18}, TextStyle::Body, theme::textQuiet, Align::Center);
}

}  // namespace atom
