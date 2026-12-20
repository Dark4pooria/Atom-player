#include "app/path_bar.h"

#include <algorithm>
#include <cmath>

namespace atom {
namespace {

using namespace ui;

constexpr float kLeft = 10, kBack = 22, kPadding = 6, kChevron = 10;

TextStyle styleOf(bool last) { return last ? TextStyle::BodyStrong : TextStyle::Body; }

}  // namespace

void PathBar::setPath(std::vector<std::wstring> names) {
    if (names == names_) return;
    names_ = std::move(names);
    layout();
    invalidate();
}

void PathBar::layout() {
    steps_.clear();
    hot_ = down_ = -1;
    if (names_.size() < 2) return;
    const Rect back{bounds_.x + 5, bounds_.y + 2, kBack, bounds_.h - 4};
    const float left = back.right() + 4;
    // As many of the last steps as fit; the open folder always shows.
    std::vector<float> widths;
    float total = 0;
    for (size_t i = names_.size(); i-- > 0;) {
        const float w = std::ceil(measureText(names_[i], styleOf(i + 1 == names_.size()))) + 2 * kPadding + (widths.empty() ? 0 : kChevron);
        if (!widths.empty() && left + total + w > bounds_.right()) break;
        widths.push_back(w);
        total += w;
    }
    steps_.push_back({back, names_.size() - 2});
    float x = left;
    for (size_t i = widths.size(); i-- > 0;) {
        const size_t depth = names_.size() - 1 - i;
        const float w = std::min(widths[i] - (i ? kChevron : 0), bounds_.right() - x);
        steps_.push_back({{x, back.y, w, back.h}, depth});
        x += widths[i];
    }
}

int PathBar::stepAt(Point p) const {
    for (size_t i = 0; i < steps_.size(); ++i)
        if (steps_[i].box.contains(p) && steps_[i].depth + 1 < names_.size()) return static_cast<int>(i);
    return -1;
}

void PathBar::paint(Painter& p) {
    if (names_.size() == 1) p.text(names_[0], {bounds_.x + kLeft, bounds_.y, bounds_.w - kLeft, bounds_.h}, TextStyle::BodyStrong, theme::text);
    for (size_t i = 0; i < steps_.size(); ++i) {
        const Rect box = steps_[i].box;
        const bool hot = hot_ == static_cast<int>(i), last = steps_[i].depth + 1 == names_.size();
        if (hot) p.fillRounded(box, theme::radius, {1, 1, 1, down_ == hot_ ? 0.06f : 0.12f});
        const Color ink = hot || last ? theme::glyphOn : theme::textSecondary;
        if (i == 0) {
            p.icon(Icon::ArrowLeft, box.centered(13, 13), hot ? theme::glyphOn : theme::glyph);
            continue;
        }
        if (!last) p.icon(Icon::ChevronRight, Rect{box.right(), box.y, kChevron, box.h}.centered(9, 9), theme::textSecondary);
        p.text(names_[steps_[i].depth], box.inset(kPadding, 0), styleOf(last), ink);
    }
}

std::wstring PathBar::tooltipAt(Point p) const { return stepAt(p) == 0 ? L"Back to " + names_[steps_[0].depth] : L""; }

void PathBar::setHot(int step) {
    if (step == hot_) return;
    hot_ = step;
    invalidate();
}

bool PathBar::onMouseDown(const MouseEvent& e) {
    const int step = stepAt(e.pos);
    if (!e.left || step < 0) return false;
    down_ = hot_ = step;
    invalidate();
    return true;
}

void PathBar::onMouseMove(const MouseEvent& e) { setHot(stepAt(e.pos)); }

void PathBar::onMouseUp(const MouseEvent& e) {
    const int pressed = std::exchange(down_, -1);
    if (!e.left || pressed < 0) return;
    invalidate();
    if (stepAt(e.pos) == pressed && onOpen) onOpen(steps_[pressed].depth);
}

void PathBar::onMouseLeave() { setHot(-1); }
void PathBar::onCaptureLost() { if (std::exchange(down_, -1) >= 0) invalidate(); }

}  // namespace atom
