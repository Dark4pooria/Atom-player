#include "ui/controls.h"

namespace ui {
namespace {

constexpr float kSection = 10, kEdge = 2, kGrip = 10, kGripHeight = 14, kHeight = 22;
enum Drag { kNone, kSeek, kMarkerA, kMarkerB };

float xOf(Rect bounds, double fraction) {
    return static_cast<float>(bounds.x + kKnobRadius + fraction * std::max(0.0f, bounds.w - 2 * kKnobRadius));
}

// The repeated section, or only its first edge: both ends of the full height, the middle see-through.
void paintSection(Painter& p, Rect section, bool open) {
    constexpr float radius = 3;
    const auto part = [&](float from, float to, Color c) {
        p.pushClip({from, section.y, to - from, section.h});
        p.fillRounded(section, radius, c);
        p.popClip();
    };
    const float left = std::min(section.x + kEdge, section.right()), right = std::max(section.right() - kEdge, left);
    part(section.x, left, theme::loop);
    if (open) return;
    part(left, right, theme::loopFill);
    part(right, section.right(), theme::loop);
}

}  // namespace

Point Timeline::pointAt(double fraction) const { return {xOf(bounds_, fraction), bounds_.y + bounds_.h / 2}; }

// The grip lies outside the section: A to the left, B to the right, or inwards at the ends of the track.
Rect Timeline::gripBounds(bool isA) const {
    const std::optional<double>& marker = isA ? a_ : b_;
    if (!marker) return {};
    const Point at = pointAt(*marker);
    const bool left = isA ? at.x - kGrip >= bounds_.x : at.x + kGrip > bounds_.right();
    return {left ? at.x - kGrip : at.x, at.y - kGripHeight / 2, kGrip, kGripHeight};
}

void Timeline::setValue(double fraction) {
    fraction = std::clamp(fraction, 0.0, 1.0);
    if (drag_ == kSeek || fraction == value_) return;
    const Window* w = window();
    const double movedPx = std::abs(fraction - value_) * (bounds_.w - 2 * kKnobRadius) * (w ? w->scale() : 1);
    if (bounds_.w > 0 && movedPx < 0.5 && fraction != 0 && fraction != 1) return;
    value_ = fraction;
    invalidate();
}

void Timeline::setMarkers(std::optional<double> a, std::optional<double> b) {
    if (a == a_ && b == b_) return;
    a_ = a;
    b_ = b;
    invalidate();
}

void Timeline::setSeekable(bool seekable) {
    if (seekable == seekable_) return;
    seekable_ = seekable;
    if (!seekable) {
        drag_ = kNone;
        hoverX_.reset();
    }
    invalidate();
}

double Timeline::fractionAt(Point p) const {
    const float usable = bounds_.w - 2 * kKnobRadius;
    return usable <= 0 ? 0 : std::clamp<double>((p.x - bounds_.x - kKnobRadius) / usable, 0.0, 1.0);
}

void Timeline::paint(Painter& p) {
    constexpr float radius = kTrackHeight / 2;
    const Rect track = bounds_.centered(bounds_.w, kTrackHeight), section = bounds_.centered(bounds_.w, kSection);
    p.fillRounded(track, radius, onGlass ? theme::trackOnGlass : theme::track);
    if (!seekable_) return;

    const Point knob = pointAt(value_);
    if (a_) {
        const bool closed = b_ && *b_ > *a_;
        const float from = pointAt(*a_).x, to = closed ? pointAt(*b_).x : from + 2 * kEdge;
        paintSection(p, {from, section.y, to - from, section.h}, !closed);
    }
    const auto done = static_cast<float>(value_ * track.w);                                     // the knob covers the small difference
    if (done > 0.5f) p.fillRounded({track.x, track.y, std::max(done, track.h), track.h}, radius, enabled_ ? theme::accentBar : theme::glyphDisabled);
    if (hoverX_ && drag_ == kNone) p.line({*hoverX_, section.y}, {*hoverX_, section.bottom()}, theme::hoverMark);
    paintKnob(p, knob, kKnobRadius, enabled_);
    if (!hoverX_ && drag_ == kNone) return;
    for (const bool isA : {true, false}) {
        const Rect grip = gripBounds(isA);
        if (grip.w <= 0) continue;
        p.fillRounded(grip.inset(-1, -1), 4, theme::gripRim);
        p.fillRounded(grip, 3, theme::loop);
        p.text(isA ? L"A" : L"B", grip, TextStyle::Heading, theme::onLoop, Align::Center);
    }
}

std::wstring Timeline::tooltipAt(Point p) const {
    if (!seekable_ || !timeText || (!hoverX_ && !drag_)) return {};
    const double at = drag_ == kMarkerA && a_ ? *a_ : drag_ == kMarkerB && b_ ? *b_ : fractionAt(p);
    return timeText(at);
}

std::optional<Point> Timeline::bubbleAt(Point p) const {
    const double at = drag_ == kMarkerA && a_ ? *a_ : drag_ == kMarkerB && b_ ? *b_ : fractionAt(p);
    const Point point = pointAt(at);
    return Point{point.x, point.y - kKnobRadius - 5};
}

bool Timeline::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    if (!seekable_) return true;
    const auto grabbed = [&](bool isA) {
        const Rect grip = gripBounds(isA);
        return grip.w > 0 && grip.inset(-2, -(kHeight - kGripHeight) / 2).contains(e.pos);
    };
    const bool onA = grabbed(true), onB = grabbed(false);
    if (onA || onB) {
        drag_ = onA ? kMarkerA : kMarkerB;
        if (onMarker) onMarker(onA, onA ? *a_ : *b_, Phase::Begin);
    } else {
        drag_ = kSeek;
        value_ = fractionAt(e.pos);
        if (onSeek) onSeek(value_, Phase::Begin);
    }
    invalidate();
    return true;
}

void Timeline::onMouseMove(const MouseEvent& e) {
    if (seekable_) hoverX_ = xOf(bounds_, fractionAt(e.pos));
    invalidate();
    if (drag_ == kNone) return;
    const double at = fractionAt(e.pos);
    if (drag_ == kSeek) {
        if (at == value_) return;
        value_ = at;
        if (onSeek) onSeek(at, Phase::Drag);
    } else {
        (drag_ == kMarkerA ? a_ : b_) = at;
        if (onMarker) onMarker(drag_ == kMarkerA, at, Phase::Drag);
    }
}

void Timeline::onMouseUp(const MouseEvent& e) {
    if (e.left) onCaptureLost();
}

void Timeline::onMouseEnter() {}

void Timeline::onMouseLeave() {
    hoverX_.reset();
    invalidate();
}

void Timeline::onCaptureLost() {
    const int ended = std::exchange(drag_, static_cast<int>(kNone));
    invalidate();
    if (ended == kSeek && onSeek) onSeek(value_, Phase::End);
    if (ended == kMarkerA && a_ && onMarker) onMarker(true, *a_, Phase::End);
    if (ended == kMarkerB && b_ && onMarker) onMarker(false, *b_, Phase::End);
}

}  // namespace ui
