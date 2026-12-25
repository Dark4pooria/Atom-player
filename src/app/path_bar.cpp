#include "app/path_bar.h"

#include <algorithm>
#include <cmath>

namespace atom {
namespace {

using namespace ui;

constexpr float kLeft = 14, kTitleTop = 10, kTitle = 20, kDetailTop = 30, kDetail = 15;
constexpr float kBack = 28, kBackLeft = 7, kBackTop = 14, kBackGap = 6, kStepPadding = 5, kStepHeight = 19, kChevron = 9;

}  // namespace

void PathBar::setPath(std::vector<std::wstring> names) {
    if (names == names_) return;
    names_ = std::move(names);
    detail_.clear();
    layout();
    invalidate();
}

void PathBar::setDetail(std::wstring detail) {
    if (detail == detail_) return;
    detail_ = std::move(detail);
    invalidate();
}

Rect PathBar::backBounds() const { return steps_.empty() ? Rect{} : steps_[0].box; }

Rect PathBar::titleBounds() const {
    const float left = steps_.empty() ? bounds_.x + kLeft : steps_[0].box.right() + kBackGap;
    return {left, bounds_.y + kTitleTop, std::max(0.0f, bounds_.right() - left), kTitle};
}

Rect PathBar::detailBounds() const {
    const Rect title = titleBounds();
    return {title.x, bounds_.y + kDetailTop, title.w, kDetail};
}

void PathBar::layout() {
    steps_.clear();
    hot_ = down_ = -1;
    if (names_.size() < 2) return;
    const size_t above = names_.size() - 1;                    // the open folder itself is the title
    steps_.push_back({{bounds_.x + kBackLeft, bounds_.y + kBackTop, kBack, kBack}, above - 1});
    const Rect line = detailBounds();
    // As many of the last steps as fit; the folder right above always shows.
    std::vector<float> widths;
    float total = 0;
    for (size_t i = above; i-- > 0;) {
        const float w = std::ceil(measureText(names_[i], TextStyle::Small)) + 2 * kStepPadding + (widths.empty() ? 0 : kChevron);
        if (!widths.empty() && total + w > line.w + kStepPadding) break;
        widths.push_back(w);
        total += w;
    }
    float x = line.x - kStepPadding;                           // the words stand below the title, not their boxes
    for (size_t i = widths.size(); i-- > 0;) {
        const float w = std::min(widths[i] - (i ? kChevron : 0), bounds_.right() - x);
        steps_.push_back({Rect{x, line.y, w, line.h}.inset(0, (line.h - kStepHeight) / 2), above - 1 - i});
        x += widths[i];
    }
}

int PathBar::stepAt(Point p) const {
    for (size_t i = 0; i < steps_.size(); ++i) if (steps_[i].box.contains(p)) return static_cast<int>(i);
    return -1;
}

void PathBar::paint(Painter& p) {
    if (names_.empty()) return;
    p.text(names_.back(), titleBounds(), TextStyle::Page, theme::text);
    if (steps_.empty()) return p.text(detail_, detailBounds(), TextStyle::Small, theme::textQuiet);
    for (size_t i = 0; i < steps_.size(); ++i) {
        const Rect box = steps_[i].box;
        const bool hot = hot_ == static_cast<int>(i);
        if (hot) p.fillRounded(box, i ? box.h / 4 : theme::controlRadius, down_ == hot_ ? theme::controlDown : theme::controlHover);
        if (i == 0) {
            p.icon(Icon::ArrowLeft, box.centered(16, 16), theme::glyph);
            continue;
        }
        p.text(names_[steps_[i].depth], box.inset(kStepPadding, 0), TextStyle::Small, hot ? theme::text : theme::textQuiet);
        if (i + 1 < steps_.size()) p.icon(Icon::ChevronRight, Rect{box.right(), box.y, kChevron, box.h}.centered(kChevron, kChevron), theme::textQuiet);
    }
}

std::wstring PathBar::tooltipAt(Point p) const {
    const int step = stepAt(p);
    if (step == 0) return L"Back to " + names_[steps_[0].depth] + L" (Backspace)";
    if (step > 0) {
        const std::wstring& name = names_[steps_[step].depth];
        return std::ceil(measureText(name, TextStyle::Small)) + 2 * kStepPadding > steps_[step].box.w ? name : L"";
    }
    const Rect title = titleBounds();
    return !names_.empty() && title.contains(p) && measureText(names_.back(), TextStyle::Page) > title.w ? names_.back() : L"";
}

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
