#include <algorithm>
#include "ui/window_impl.h"

namespace ui {

Window* Widget::window() const {
    const Widget* w = this;
    while (w->parent_) w = w->parent_;
    return w->window_;
}

void Widget::invalidate(Rect area) {
    Layer* layer = nullptr;                       // whose pixels these are
    for (Widget* w = this; w; w = w->parent_) {
        if (!layer) layer = w->asLayer();
        if (!w->visible_ && w != layer) return;   // a hidden layer remembers
        if (w->window_) w->window_->impl_->invalidate(area, layer);
    }
}

// Also what reaches out of it: the shadow of a button belongs to a child that is larger than the button.
void Widget::invalidateBranch() {
    invalidate();
    for (auto& child : children_)
        if (!child->asLayer()) child->invalidateBranch();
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
    if (Layer* layer = asLayer()) return visible ? layer->show() : layer->hide(0);
    if (visible == visible_) return;
    invalidateBranch();                           // one of the two calls sees the widget visible
    visible_ = visible;
    invalidateBranch();
    Window* w = window();
    if (!w) return;
    if (!visible) {
        if (w->impl_->releaseLayers(*this)) w->impl_->sync();
        return;
    }
    w->impl_->layersStale = true;
    if (w->hwnd_) InvalidateRect(w->hwnd_, nullptr, FALSE);   // for layers in it: invalidate() asks for nothing while the base is off
}

void Widget::setEnabled(bool enabled) {
    if (enabled == enabled_) return;
    enabled_ = enabled;
    invalidateBranch();
    Window* w = window();
    if (w && !enabled && w->impl_->captured == this) w->releaseCapture();         // the release would not reach it
}

void Widget::adopt(std::unique_ptr<Widget> child) {
    child->parent_ = this;
    children_.push_back(std::move(child));
    if (Window* w = window()) {
        w->impl_->layersStale = w->impl_->layoutPending = true;
        w->impl_->invalidateAll();
    }
}

void Widget::removeAllChildren() {
    Window* w = window();
    invalidateBranch();
    if (w) w->impl_->forget(*this);
    const bool layers = w && w->impl_->releaseLayers(*this);
    for (auto& child : children_) {
        child->parent_ = nullptr;
        if (w) w->impl_->graveyard.push_back(std::move(child));
    }
    children_.clear();
    if (layers) w->impl_->sync();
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
