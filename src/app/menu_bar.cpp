#include "app/menu_bar.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <string>

namespace atom {
namespace {

using namespace ui;

constexpr float kEdge = 4, kPadding = 10, kMenuGap = 4;

}  // namespace

void MenuBar::setTitles(const std::vector<MenuGroup>& all) {
    items_.clear();
    float x = kEdge;
    for (const MenuGroup& group : all) {
        const float width = std::ceil(measureText(group.title, TextStyle::Medium)) + 2 * kPadding;
        items_.push_back({group.title, x, width});
        x += width;
    }
    width_ = x + kEdge;
}

void MenuBar::setBounds(Rect r) { Layer::setBounds({r.x, r.y, std::min(r.w, width_), r.h}); }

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

Rect MenuBar::itemRect(size_t i) const { return Rect{bounds_.x + items_[i].x, bounds_.y, items_[i].width, bounds_.h}.inset(0, kEdge); }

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
        const Rect title = itemRect(index);
        const RECT at = window()->toScreen({title.x, bounds_.y, title.w, bounds_.h + kMenuGap});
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

void MenuBar::places(const PlaceSink& say) const {
    if (!shown()) return;
    for (size_t i = 0; i < items_.size(); ++i) say("menu" + std::to_string(i), itemRect(i));
}

void MenuBar::paint(Painter& p) {
    Layer::paint(p);
    for (size_t i = 0; i < items_.size(); ++i) {
        const bool open = i == open_ || (focused_ && i == 0 && open_ == npos);
        if (open || i == hot_) p.fillRounded(itemRect(i), theme::controlRadius, open ? theme::accentPill : theme::segmentHover);
        p.text(items_[i].title, itemRect(i), TextStyle::Medium, theme::text, Align::Center);
    }
}

bool MenuBar::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    if (const size_t i = itemAt(e.pos); i != npos) open(i);
    return true;                                            // also on the bare glass: not for what lies below
}

void MenuBar::onMouseMove(const MouseEvent& e) { light(hot_, itemAt(e.pos)); }
void MenuBar::onMouseLeave() { light(hot_, npos); }

}  // namespace atom
