#include "ui/controls.h"

namespace ui {
namespace {

constexpr float kRow = theme::row, kBar = 7, kBarZone = 14, kMinThumb = 28, kDragStart = 4, kEdge = 26;
constexpr int kBarMs = 900, kAutoScrollMs = 15;

double nowMs() {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return 1000.0 * t.QuadPart / f.QuadPart;
}

}  // namespace

struct ListView::Impl {
    explicit Impl(ListView& l) : list(l) {}

    ListView& list;
    size_t count = 0;
    double scroll = 0, target = 0, frameAt = 0;                 // DIPs; scroll glides to target
    std::vector<bool> selected;
    std::optional<size_t> focus, anchor, drop;
    std::optional<size_t> pending;                              // pressed inside a multi-selection: select alone on release
    std::optional<Point> pointer;
    enum class Press { None, Row, Reorder, Thumb } press = Press::None;
    Point downAt{};
    double grab = 0;
    bool barVisible = false;

    Rect area() const { return list.bounds_; }
    double maxScroll() const { return std::max(0.0, static_cast<double>(count) * kRow - area().h); }
    double thumbLength() const { return std::max<double>(kMinThumb, area().h * area().h / (static_cast<double>(count) * kRow)); }
    Rect thumb() const {
        const double travel = area().h - 4 - thumbLength();
        return {area().right() - kBar - 2, static_cast<float>(area().y + 2 + travel * scroll / maxScroll()), kBar, static_cast<float>(thumbLength())};
    }
    bool overBar(Point p) const { return maxScroll() > 0 && area().contains(p) && p.x >= area().right() - kBarZone; }

    std::optional<size_t> rowAt(Point p) const {
        if (!area().contains(p)) return std::nullopt;
        const auto row = static_cast<size_t>((p.y - area().y + scroll) / kRow);
        return row < count ? std::optional(row) : std::nullopt;
    }
    size_t boundaryAt(float y) const {
        const double row = std::floor((y - area().y + scroll) / kRow + 0.5);
        return static_cast<size_t>(std::clamp(row, 0.0, static_cast<double>(count)));
    }

    void scrollToOffset(double v, bool glide) {
        target = std::clamp(v, 0.0, maxScroll());
        if (!glide) scroll = target;
        else if (scroll != target) frameAt = nowMs();
        showBar();
        list.invalidate();
    }
    void showBar() {
        if (maxScroll() <= 0) return;
        barVisible = true;
        if (press != Press::Reorder) list.startTimer(kBarMs);
    }
    void glide() {                                              // one step per frame, paced by the display
        if (scroll == target) return;
        // A frame may be painted in two parts, and the list lies at one place in both. The step in the first has asked for the next frame.
        if (GetUpdateRect(list.window()->hwnd(), nullptr, FALSE)) return list.invalidate();
        const double now = nowMs(), dt = std::clamp(now - std::exchange(frameAt, now), 1.0, 50.0);
        scroll += (target - scroll) * (1 - std::exp(-dt / 45));
        if (std::abs(target - scroll) < 0.3) scroll = target;
        else list.invalidate();
    }
    void reveal(size_t row) {
        if (area().h <= 0) return;                              // not laid out yet: whoever shows the list asks again
        const double top = static_cast<double>(row) * kRow, bottom = top + kRow;
        if (top < target) scrollToOffset(top, false);
        else if (bottom > target + area().h) scrollToOffset(bottom - area().h, false);
    }

    void select(size_t first, size_t last, bool keep) {
        const std::vector<bool> before = selected;
        if (!keep) selected.assign(count, false);
        for (size_t i = first; i <= last && i < count; ++i) selected[i] = true;
        changed(before);
    }
    void toggle(size_t row) {
        selected[row] = !selected[row];
        list.invalidate();
        if (list.onSelectionChanged) list.onSelectionChanged();
    }
    void clear() {
        const std::vector<bool> before = selected;
        selected.assign(count, false);
        focus = anchor = std::nullopt;
        changed(before);
    }
    void changed(const std::vector<bool>& before) {
        list.invalidate();
        if (before != selected && list.onSelectionChanged) list.onSelectionChanged();
    }
    void goTo(size_t row, bool extend) {
        if (!anchor || !extend) anchor = row;
        focus = row;
        select(std::min(*anchor, row), std::max(*anchor, row), false);
        reveal(row);
    }

    void dragTo(Point p) {
        drop = boundaryAt(std::clamp(p.y, area().y, area().bottom()));
        list.invalidate();
    }
    double autoScrollStep() const {
        if (!pointer) return 0;
        const double above = area().y + kEdge - pointer->y, below = pointer->y - (area().bottom() - kEdge);
        return above > 0 ? -std::min(above, 60.0) / 5 : below > 0 ? std::min(below, 60.0) / 5 : 0;
    }
    void finishReorder() {
        const std::vector<size_t> rows = list.selection();
        const size_t before = drop.value_or(0);
        drop.reset();
        list.invalidate();
        if (rows.empty()) return;
        const bool together = rows.back() - rows.front() + 1 == rows.size();
        if (together && before >= rows.front() && before <= rows.back() + 1) return;          // dropped where it was
        if (list.onReorder) list.onReorder(rows, before);
    }
    void paintBar(Painter& p) const {
        const bool hot = press == Press::Thumb || (pointer && overBar(*pointer));
        if (maxScroll() <= 0 || (!barVisible && !hot)) return;
        Rect t = thumb();
        if (!hot) t = {t.x + 3, t.y, t.w - 3, t.h};               // beside the rows
        p.fillRounded(t, t.w / 2, press == Press::Thumb ? theme::scrollThumbDown : hot ? theme::scrollThumbHover : theme::scrollThumb);
    }
};

ListView::ListView() : impl_(std::make_unique<Impl>(*this)) {}
ListView::~ListView() = default;

void ListView::modelChanged() {
    Impl& d = *impl_;
    const std::vector<size_t> before = selection();
    d.count = model ? model->count() : 0;
    d.selected.resize(d.count);
    if (d.focus && *d.focus >= d.count) d.focus.reset();
    if (d.anchor && *d.anchor >= d.count) d.anchor.reset();
    d.pending.reset();                                          // another file may be at that place by now
    layout();
    invalidate();
    if (!before.empty() && before.back() >= d.count && onSelectionChanged) onSelectionChanged();
}

void ListView::setSelection(std::vector<size_t> rows) {
    Impl& d = *impl_;
    d.selected.assign(d.count, false);
    for (const size_t row : rows) if (row < d.count) d.selected[row] = true;
    d.focus = d.anchor = rows.empty() || rows.front() >= d.count ? std::nullopt : std::optional(rows.front());
    d.pending.reset();
    invalidate();
}

std::vector<size_t> ListView::selection() const {
    std::vector<size_t> rows;
    for (size_t i = 0; i < impl_->selected.size(); ++i) if (impl_->selected[i]) rows.push_back(i);
    return rows;
}

void ListView::scrollTo(size_t row) { if (row < impl_->count) impl_->reveal(row); }

Rect ListView::rowBounds(size_t row) const {
    return {bounds_.x + theme::rowInset, static_cast<float>(bounds_.y + static_cast<double>(row) * kRow - impl_->scroll), bounds_.w - 2 * theme::rowInset, kRow};
}

std::optional<size_t> ListView::dropIndexAt(Point p) const {
    return bounds_.contains(p) ? std::optional(impl_->boundaryAt(p.y)) : std::nullopt;
}

void ListView::setDropMarker(std::optional<size_t> before) {
    if (before == impl_->drop) return;
    impl_->drop = before;
    invalidate();
}

void ListView::layout() {
    impl_->target = std::clamp(impl_->target, 0.0, impl_->maxScroll());
    impl_->scroll = std::clamp(impl_->scroll, 0.0, impl_->maxScroll());
}

void ListView::paint(Painter& p) {
    Impl& d = *impl_;
    d.glide();
    const auto snap = [&p](double v) { return static_cast<float>(std::floor(v * p.scale() + 0.5) / p.scale()); };
    const std::optional<size_t> hover = d.pointer && d.press == Impl::Press::None && !d.overBar(*d.pointer) ? d.rowAt(*d.pointer) : std::nullopt;
    p.pushClip(bounds_);
    p.fill(bounds_, theme::sheet);
    size_t row = static_cast<size_t>(d.scroll / kRow);
    for (float y = bounds_.y + snap(static_cast<double>(row) * kRow - d.scroll); y < bounds_.bottom() && row < d.count; y += kRow, ++row) {
        const Rect body{bounds_.x + theme::rowInset, y, bounds_.w - 2 * theme::rowInset, kRow};
        const bool selected = d.selected[row], hovered = hover == row, current = model->current(row), both = selected && current;
        if (selected || current) {
            p.fillRounded(body, theme::rowRadius, !windowActive ? theme::rowOnInactive : both ? theme::rowBoth : theme::rowOn);
            if (windowActive) p.strokeRounded(body, theme::rowRadius, both ? theme::rowBothEdge : theme::rowOnEdge);
        } else if (hovered) {
            p.fillRounded(body, theme::rowRadius, theme::rowHover);
        }
        model->paintRow(p, row, body, selected, hovered);
    }
    if (d.drop) {
        const float y = bounds_.y + snap(static_cast<double>(*d.drop) * kRow - d.scroll);
        const float at = std::clamp(y, bounds_.y + 4, bounds_.bottom() - 4);
        p.fillRounded({bounds_.x + theme::rowInset + 2, at - 1, bounds_.w - 2 * theme::rowInset - 2, 2}, 1, theme::drop);
        p.circle({bounds_.x + theme::rowInset, at}, 3, theme::drop);
    }
    d.paintBar(p);
    p.popClip();
}

bool ListView::onMouseDown(const MouseEvent& e) {
    Impl& d = *impl_;
    if (!e.left && !e.right) return false;
    d.pointer = d.downAt = e.pos;
    if (e.left && d.overBar(e.pos)) {
        const Rect thumb = d.thumb();
        d.press = Impl::Press::Thumb;
        d.grab = e.pos.y >= thumb.y && e.pos.y < thumb.bottom() ? e.pos.y - thumb.y : thumb.h / 2;
        onMouseMove(e);
        invalidate();
        return true;
    }
    const std::optional<size_t> row = d.rowAt(e.pos);
    d.pending.reset();
    if (!row) {
        if (!e.ctrl && !e.shift) d.clear();
        return true;
    }
    if (e.right) {
        if (!d.selected[*row]) d.goTo(*row, false);
        return true;
    }
    if (e.clicks == 2 && !e.ctrl && !e.shift) {
        d.goTo(*row, false);
        if (onActivate) onActivate(*row);
        return true;
    }
    d.press = Impl::Press::Row;
    if (e.shift && d.anchor) {
        d.focus = row;
        d.select(std::min(*d.anchor, *row), std::max(*d.anchor, *row), e.ctrl);
    } else if (e.ctrl) {
        d.focus = d.anchor = row;
        d.toggle(*row);
    } else if (d.selected[*row]) {
        d.pending = row;
    } else {
        d.goTo(*row, false);
    }
    return true;
}

void ListView::onMouseMove(const MouseEvent& e) {
    Impl& d = *impl_;
    const auto under = [&d] { return d.pointer ? std::pair(d.rowAt(*d.pointer), d.overBar(*d.pointer)) : std::pair(std::optional<size_t>(), false); };
    const auto before = under();
    d.pointer = e.pos;
    if (under() != before) invalidate();
    switch (d.press) {
    case Impl::Press::None:
        break;
    case Impl::Press::Thumb: {
        const double travel = bounds_.h - 4 - d.thumbLength();
        if (travel > 0) d.scrollToOffset((e.pos.y - d.grab - bounds_.y - 2) / travel * d.maxScroll(), false);
        break;
    }
    case Impl::Press::Row: {
        const std::optional<size_t> from = d.rowAt(d.downAt);
        if (!reorderable || std::abs(e.pos.y - d.downAt.y) < kDragStart || !from || !d.selected[*from]) break;
        d.press = Impl::Press::Reorder;
        d.pending.reset();
        startTimer(kAutoScrollMs);
        [[fallthrough]];
    }
    case Impl::Press::Reorder:
        d.dragTo(e.pos);
        break;
    }
}

void ListView::onMouseUp(const MouseEvent& e) {
    Impl& d = *impl_;
    if (e.right) {
        const RECT at = window()->toScreen({e.pos.x, e.pos.y, 0, 0});
        if (bounds_.contains(e.pos) && onContextMenu) onContextMenu(selection(), {at.left, at.top});
        return;
    }
    const auto press = std::exchange(d.press, Impl::Press::None);
    if (press == Impl::Press::Reorder) {
        startTimer(kBarMs);
        d.finishReorder();
    } else if (d.pending) {
        d.goTo(*std::exchange(d.pending, std::nullopt), false);
    }
    invalidate();
}

void ListView::onTimer() {
    Impl& d = *impl_;
    if (d.press == Impl::Press::Reorder) {
        const double step = d.autoScrollStep();
        if (step == 0) return;
        d.scrollToOffset(d.scroll + step, false);
        d.dragTo(*d.pointer);
        return;
    }
    if (d.press == Impl::Press::Thumb) return;
    stopTimer();
    d.barVisible = false;
    invalidate();
}

bool ListView::onWheel(const MouseEvent& e) {
    Impl& d = *impl_;
    if (d.maxScroll() <= 0) return false;
    UINT lines = 3;
    SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
    const double notch = lines == WHEEL_PAGESCROLL ? bounds_.h - kRow : lines * kRow;
    const bool wholeNotches = e.wheel == std::floor(e.wheel);   // touchpads send fractions and are smooth by themselves
    d.scrollToOffset(d.target - e.wheel * notch, wholeNotches);
    return true;
}

void ListView::onMouseLeave() {
    impl_->pointer.reset();
    invalidate();
}

void ListView::onCaptureLost() {
    impl_->press = Impl::Press::None;
    impl_->pending.reset();
    impl_->drop.reset();
    invalidate();
}

bool ListView::onKey(WPARAM vk, bool ctrl, bool shift) {
    Impl& d = *impl_;
    if (!d.count) return false;
    const size_t last = d.count - 1, page = std::max<size_t>(1, static_cast<size_t>(bounds_.h / kRow) - 1);
    const size_t at = d.focus.value_or(0);
    switch (vk) {
    case VK_UP: d.goTo(!d.focus ? last : at ? at - 1 : 0, shift); return true;
    case VK_DOWN: d.goTo(d.focus ? std::min(at + 1, last) : 0, shift); return true;
    case VK_PRIOR: d.goTo(at > page ? at - page : 0, shift); return true;
    case VK_NEXT: d.goTo(std::min(at + page, last), shift); return true;
    case VK_HOME: d.goTo(0, shift); return true;
    case VK_END: d.goTo(last, shift); return true;
    case VK_RETURN:
        if (!d.focus) return false;
        if (onActivate) onActivate(*d.focus);
        return true;
    case VK_DELETE: {
        const std::vector<size_t> rows = selection();
        if (rows.empty()) return false;
        if (onDelete) onDelete(rows);
        return true;
    }
    case 'A':
        if (!ctrl) return false;
        d.select(0, last, false);
        return true;
    }
    return false;
}

}  // namespace ui
