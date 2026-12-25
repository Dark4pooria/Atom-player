#include "ui/controls.h"

namespace ui {
namespace {

constexpr float kVerticalKnob = 5;               // equalizer bands stand close together
constexpr double kSnap = 0.015;                  // of the whole range

}  // namespace

Slider::Slider(double min, double max, double def, double wheelStep, bool vertical)
    : min_(min), max_(max), def_(def), step_(wheelStep), value_(def), vertical_(vertical) {}

void Slider::setValue(double v) {
    v = std::clamp(v, min_, max_);
    if (dragging_ || v == value_) return;
    value_ = v;
    invalidate();
}

Point Slider::pointAt(double v) const {
    const double f = (v - min_) / (max_ - min_);
    if (vertical_) return {bounds_.x + bounds_.w / 2, static_cast<float>(bounds_.bottom() - kVerticalKnob - f * (bounds_.h - 2 * kVerticalKnob))};
    return {static_cast<float>(bounds_.x + kKnobRadius + f * (bounds_.w - 2 * kKnobRadius)), bounds_.y + bounds_.h / 2};
}

void Slider::change(double v) {
    v = std::clamp(v, min_, max_);
    if (v == value_) return;
    value_ = v;
    invalidate();
    if (onChange) onChange(v);
}

void Slider::setFrom(Point p) {
    const double f = vertical_ ? (bounds_.bottom() - kVerticalKnob - p.y) / (bounds_.h - 2 * kVerticalKnob)
                               : (p.x - bounds_.x - kKnobRadius) / (bounds_.w - 2 * kKnobRadius);
    const double v = min_ + std::clamp(f, 0.0, 1.0) * (max_ - min_);
    change(notch && std::abs(v - *notch) <= kSnap * (max_ - min_) ? *notch : v);
}

void Slider::paint(Painter& p) {
    const Point knob = pointAt(value_);
    const bool active = enabled_ && (hovered() || dragging_);
    const Color track = onGlass ? theme::trackOnGlass : theme::track;
    const Color fill = !enabled_ ? theme::glyphDisabled : !quiet ? theme::accentBar : onGlass ? theme::volumeFillOnGlass : theme::volumeFill;
    constexpr float radius = kTrackHeight / 2;
    if (vertical_) {
        const Rect whole = bounds_.centered(kTrackHeight, bounds_.h);
        p.fillRounded(whole, radius, track);
        p.fillRounded({whole.x, knob.y, whole.w, whole.bottom() - knob.y}, radius, fill);
        if (notch)
            for (const float side : {-9.0f, 6.0f})              // the same gaps across a track and between two equalizer bands
                p.line({knob.x + side, pointAt(*notch).y}, {knob.x + side + 3, pointAt(*notch).y}, theme::glyphDisabled);
        paintKnob(p, knob, kVerticalKnob + (active ? 0.5f : 0.0f), enabled_);
        return;
    }
    const Rect whole = bounds_.centered(bounds_.w, kTrackHeight);
    p.fillRounded(whole, radius, track);
    const auto done = static_cast<float>((value_ - min_) / (max_ - min_) * whole.w);           // the knob covers the small difference
    if (done > 0.5f) p.fillRounded({whole.x, whole.y, std::max(done, whole.h), whole.h}, radius, fill);
    const bool withKnob = !quiet || active;
    const float mark = notch ? pointAt(*notch).x : 0;
    if (notch && !(withKnob && std::abs(mark - knob.x) < kKnobRadius))                          // only its foot would look out below the knob
        p.line({mark, whole.bottom() + 3}, {mark, whole.bottom() + 6}, theme::textQuiet);
    if (withKnob) paintKnob(p, knob, kKnobRadius, enabled_);
}

std::wstring Slider::tooltipAt(Point) const { return dragging_ && valueText ? valueText(value_) : tooltip_; }

std::optional<Point> Slider::bubbleAt(Point) const {
    if (!dragging_) return std::nullopt;
    const Point knob = pointAt(value_);
    return Point{knob.x, knob.y - kKnobRadius - 4};
}

bool Slider::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    if (e.clicks == 2) {
        change(def_);
        return true;
    }
    dragging_ = true;
    setFrom(e.pos);
    invalidate();
    return true;
}

void Slider::onMouseMove(const MouseEvent& e) { if (dragging_) setFrom(e.pos); }
void Slider::onMouseUp(const MouseEvent& e) { if (e.left) onCaptureLost(); }

bool Slider::onWheel(const MouseEvent& e) {
    wheelRest_ += step_ * e.wheel;                // touchpads send small parts of a notch, while most owners keep whole numbers only
    const double whole = std::trunc(wheelRest_);
    wheelRest_ -= whole;
    if (whole != 0) change(value_ + whole);
    return true;
}

void Slider::onMouseEnter() { invalidate(); }
void Slider::onMouseLeave() {
    wheelRest_ = 0;
    invalidate();
}
void Slider::onCaptureLost() { if (std::exchange(dragging_, false)) invalidate(); }

}  // namespace ui
