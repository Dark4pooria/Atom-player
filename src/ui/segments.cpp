#include "ui/controls.h"

namespace ui {
namespace {

constexpr float kEdge = 3, kPadding = 9, kRadius = 9, kInnerRadius = 7;

float cellWidth(const std::wstring& name) { return std::ceil(measureText(name, TextStyle::SmallMedium)) + 2 * kPadding; }

}  // namespace

void Segments::select(int i) {
    if (i == selected_ || i < 0 || i >= static_cast<int>(names_.size())) return;
    selected_ = i;
    invalidate();
}

float Segments::preferredWidth() const {
    float w = 2 * kEdge;
    for (const auto& name : names_) w += cellWidth(name);
    return w;
}

Rect Segments::segmentBounds(int i) const {
    const float spare = names_.empty() ? 0 : (bounds_.w - preferredWidth()) / names_.size();      // shared equally
    float x = bounds_.x + kEdge;
    for (int before = 0; before < i; ++before) x += cellWidth(names_[before]) + spare;
    return {x, bounds_.y + kEdge, cellWidth(names_[i]) + spare, bounds_.h - 2 * kEdge};
}

int Segments::indexAt(Point p) const {
    if (!bounds_.contains(p)) return -1;
    const int last = static_cast<int>(names_.size()) - 1;
    for (int i = 0; i < last; ++i)
        if (p.x < segmentBounds(i).right()) return i;
    return last;
}

void Segments::paint(Painter& p) {
    p.fillRounded(bounds_, kRadius, theme::segments);
    for (int i = 0; i < static_cast<int>(names_.size()); ++i) {
        const Rect cell = segmentBounds(i);
        const bool hover = enabled_ && i == hot_ && (down_ < 0 || down_ == i);
        if (i == selected_) p.fillRounded(cell, kInnerRadius, theme::segmentOn);
        else if (hover) p.fillRounded(cell, kInnerRadius, down_ == i ? theme::controlHover : theme::segmentHover);
        p.text(names_[i], cell, TextStyle::SmallMedium, enabled_ ? theme::text : theme::textDisabled, Align::Center);
    }
}

bool Segments::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    hot_ = down_ = indexAt(e.pos);
    invalidate();
    return true;
}

void Segments::onMouseMove(const MouseEvent& e) {
    const int i = indexAt(e.pos);
    if (i == hot_) return;
    hot_ = i;
    invalidate();
}

void Segments::onMouseUp(const MouseEvent& e) {
    if (!e.left) return;
    const int pressed = std::exchange(down_, -1);
    hot_ = indexAt(e.pos);
    invalidate();
    if (pressed < 0 || pressed != hot_ || pressed == selected_) return;
    select(pressed);
    if (onSelect) onSelect(pressed);
}

void Segments::onMouseLeave() { hot_ = -1; invalidate(); }
void Segments::onCaptureLost() { down_ = -1; invalidate(); }

void Segments::setEnabled(bool enabled) {
    if (enabled == enabled_) return;
    onCaptureLost();                              // while disabled the release never arrives
    Widget::setEnabled(enabled);
}

}  // namespace ui
