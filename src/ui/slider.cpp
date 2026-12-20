#include "ui/controls.h"

namespace ui {
namespace {

constexpr float kKnob = 5, kTrack = 4, kVerticalKnob = 6, kVerticalTrack = 6;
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

Point Slider::knobCenter() const {
    const double f = (value_ - min_) / (max_ - min_);
    if (vertical_) return {bounds_.x + bounds_.w / 2, static_cast<float>(bounds_.bottom() - kVerticalKnob - f * (bounds_.h - 2 * kVerticalKnob))};
    return {static_cast<float>(bounds_.x + kKnob + f * (bounds_.w - 2 * kKnob)), bounds_.y + bounds_.h / 2};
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
                               : (p.x - bounds_.x - kKnob) / (bounds_.w - 2 * kKnob);
    const double v = min_ + std::clamp(f, 0.0, 1.0) * (max_ - min_);
    change(notch && std::abs(v - *notch) <= kSnap * (max_ - min_) ? *notch : v);
}

void Slider::paint(Painter& p) {
    const Point knob = knobCenter();
    const auto along = [&](double v) {
        const double f = (v - min_) / (max_ - min_);
        return static_cast<float>(vertical_ ? bounds_.bottom() - kVerticalKnob - f * (bounds_.h - 2 * kVerticalKnob)
                                            : bounds_.x + kKnob + f * (bounds_.w - 2 * kKnob));
    };
    const Color edge = enabled_ ? theme::tabEdge : rgb(0x4E4E50), done = enabled_ ? rgb(0x9A9A9C) : rgb(0x4E4E50);
    if (vertical_) {
        const Rect track = bounds_.centered(kVerticalTrack, bounds_.h);
        p.fillRounded(track, kVerticalTrack / 2, rgb(0x2A2A2C));
        const float from = notch ? along(*notch) : track.bottom() - 1;                // an equalizer band fills from 0 dB
        p.fill({track.x + 1, std::min(from, knob.y), track.w - 2, std::abs(from - knob.y)}, done);
        p.strokeRounded(track, kVerticalTrack / 2, edge);
        if (notch)
            for (const float side : {-9.0f, 6.0f})
                p.line({knob.x + side, along(*notch)}, {knob.x + side + 3, along(*notch)}, theme::glyphDisabled);
        paintKnob(p, knob, kVerticalKnob - (hovered() || dragging_ ? 0.0f : 0.5f), enabled_);
        return;
    }
    const Rect track{bounds_.x + 1, bounds_.y + (bounds_.h - kTrack) / 2, bounds_.w - 2, kTrack};
    p.fillRounded(track, kTrack / 2, theme::trough);
    p.strokeRounded(track, kTrack / 2, rgb(0x474747));
    p.fillRounded({track.x, track.y, knob.x - track.x, track.h}, kTrack / 2, done);
    if (notch) p.line({along(*notch), track.bottom() + 2}, {along(*notch), track.bottom() + 5}, theme::glyphDisabled);
    paintKnob(p, knob, kKnob, enabled_);
}

std::wstring Slider::tooltipAt(Point) const { return dragging_ && valueText ? valueText(value_) : tooltip_; }

std::optional<Point> Slider::bubbleAt(Point) const {
    if (!dragging_) return std::nullopt;
    const Point knob = knobCenter();
    return Point{knob.x, knob.y - kVerticalKnob - 4};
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
