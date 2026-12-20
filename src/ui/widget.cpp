#include <algorithm>
#include "ui/window_impl.h"

namespace ui {

Window* Widget::window() const {
    const Widget* w = this;
    while (w->parent_) w = w->parent_;
    return w->window_;
}

void Widget::invalidate() {
    for (const Widget* w = this; w; w = w->parent_) {
        if (!w->visible_) return;
        if (w->window_) w->window_->impl_->invalidate(bounds_);
    }
}

void Widget::setBounds(Rect r) {
    if (r.x == bounds_.x && r.y == bounds_.y && r.w == bounds_.w && r.h == bounds_.h) {
        layout();
        return;
    }
    invalidate();
    bounds_ = r;
    layout();
    invalidate();
}

void Widget::setVisible(bool visible) {
    if (visible == visible_) return;
    invalidate();                                 // one of the two calls sees the widget visible
    visible_ = visible;
    invalidate();
}

void Widget::setEnabled(bool enabled) {
    if (enabled == enabled_) return;
    enabled_ = enabled;
    invalidate();
}

void Widget::adopt(std::unique_ptr<Widget> child) {
    child->parent_ = this;
    children_.push_back(std::move(child));
    if (Window* w = window()) {
        w->impl_->layoutPending = true;
        w->impl_->invalidateAll();
    }
}

void Widget::removeAllChildren() {
    Window* w = window();
    if (w) w->impl_->forget(*this);
    for (auto& child : children_) {
        child->parent_ = nullptr;
        if (w) w->impl_->graveyard.push_back(std::move(child));
    }
    children_.clear();
    invalidate();
}

void Widget::startTimer(int ms) {
    Window* w = window();
    if (!w || !w->hwnd_) return;
    auto& timers = w->impl_->timers;
    if (std::find(timers.begin(), timers.end(), this) == timers.end()) timers.push_back(this);
    SetTimer(w->hwnd_, reinterpret_cast<UINT_PTR>(this), ms, nullptr);
}

void Widget::stopTimer() {
    Window* w = window();
    if (!w) return;
    if (std::erase(w->impl_->timers, this)) KillTimer(w->hwnd_, reinterpret_cast<UINT_PTR>(this));
}

}  // namespace ui
