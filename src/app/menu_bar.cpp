#include "app/menu_bar.h"

#include <cmath>
#include <cwctype>

namespace atom {
namespace {

using namespace ui;

constexpr float kLeft = 8, kPadding = 9;
constexpr Color kBack = rgb(0x242424), kOpen = rgb(0x4A4A4A), kHover = rgb(0x383838);

}  // namespace

void MenuBar::setTitles(const std::vector<MenuGroup>& all) {
    float x = kLeft;
    for (const MenuGroup& group : all) {
        const float width = std::ceil(measureText(group.title, TextStyle::Body)) + 2 * kPadding;
        items_.push_back({group.title, x, width});
        x += width;
    }
}

void MenuBar::light(size_t& which, size_t index) {
    if (which == index) return;
    which = index;
    invalidate();
}

void MenuBar::focus(bool on) {
    if (on == focused_) return;
    focused_ = on;
    invalidate();
}

Rect MenuBar::itemRect(size_t i) const { return {bounds_.x + items_[i].x, bounds_.y, items_[i].width, bounds_.h - 1}; }

size_t MenuBar::itemAt(Point p) const {
    for (size_t i = 0; i < items_.size(); ++i) if (itemRect(i).contains(p)) return i;
    return npos;
}

std::optional<size_t> MenuBar::byLetter(wchar_t letter) const {
    for (size_t i = 0; i < items_.size(); ++i) if (std::towupper(items_[i].title[0]) == letter) return i;
    return std::nullopt;
}

void MenuBar::open(size_t index) {
    MenuResult result;
    while (index < items_.size()) {
        light(open_, index);
        const HWND hwnd = window()->hwnd();
        const RECT at = window()->toScreen(itemRect(index));
        size_t pointed = npos;                              // the pointer may skip a menu on its way
        const auto neighbour = [&](POINT p) {
            ScreenToClient(hwnd, &p);
            const size_t i = itemAt({p.x / window()->scale(), p.y / window()->scale()});
            if (i == npos || i == index) return 0;
            pointed = i;
            return i > index ? 1 : -1;
        };
        result = trackMenu(hwnd, {at.left, at.bottom}, groups()[index].items, neighbour);
        if (!IsWindow(hwnd)) return;
        if (!result.move) break;
        index = pointed != npos ? pointed : (index + items_.size() + result.move) % items_.size();
    }
    light(open_, npos);
    focus(false);
    if (result.id) onCommand(static_cast<Cmd>(result.id));
    if (onClosed) onClosed();
}

void MenuBar::paint(Painter& p) {
    p.fill(bounds_, kBack);
    p.line({bounds_.x, bounds_.bottom() - 0.5f}, {bounds_.right(), bounds_.bottom() - 0.5f}, theme::divider);
    for (size_t i = 0; i < items_.size(); ++i) {
        const bool open = i == open_ || (focused_ && i == 0 && open_ == npos);
        if (open || i == hot_) p.fillRounded(itemRect(i).inset(0, 2), 4, open ? kOpen : kHover);
        p.text(items_[i].title, itemRect(i), TextStyle::Body, open ? theme::glyphOn : theme::text, Align::Center);
    }
}

bool MenuBar::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    const size_t i = itemAt(e.pos);
    if (i == npos) return false;
    open(i);
    return true;
}

void MenuBar::onMouseMove(const MouseEvent& e) { light(hot_, itemAt(e.pos)); }
void MenuBar::onMouseLeave() { light(hot_, npos); }

}  // namespace atom
