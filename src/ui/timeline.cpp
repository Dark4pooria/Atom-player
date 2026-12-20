#include "ui/controls.h"

namespace ui {
namespace {

constexpr float kTrough = 12, kKnob = 5.5f, kFlag = 10;
enum Drag { kNone, kSeek, kMarkerA, kMarkerB };

Rect troughOf(Rect bounds) { return bounds.centered(bounds.w, std::min(bounds.h, kTrough)); }
float xOf(Rect trough, double fraction) { return static_cast<float>(trough.x + kKnob + fraction * std::max(0.0f, trough.w - 2 * kKnob)); }

// The flag flies away from the repeated section: A to the left, B to the right, or inwards at the ends of the trough.
Rect flagOf(Rect trough, double fraction, bool isA) {
    const float x = xOf(trough, fraction);
    const bool left = isA ? x - kFlag >= trough.x : x + kFlag > trough.right();
    return {left ? x - kFlag : x, trough.y, kFlag, trough.h};
}

void paintFlag(Painter& p, Rect trough, double fraction, bool isA) {
    const Rect flag = flagOf(trough, fraction, isA);
    p.fillRounded(flag.inset(-1, -1), 3, black(0.45f));
    p.fillRounded(flag, 2, theme::marker);
    p.text(isA ? L"A" : L"B", flag, TextStyle::Heading, rgb(0x1C1C1C), Align::Center);
}

}  // namespace

void Timeline::setValue(double fraction) {
    fraction = std::clamp(fraction, 0.0, 1.0);
    if (drag_ == kSeek || fraction == value_) return;
    const Window* w = window();
    const double movedPx = std::abs(fraction - value_) * (bounds_.w - 2 * kKnob) * (w ? w->scale() : 1);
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
    const Rect trough = troughOf(bounds_);
    const float usable = trough.w - 2 * kKnob;
    return usable <= 0 ? 0 : std::clamp<double>((p.x - trough.x - kKnob) / usable, 0.0, 1.0);
}

void Timeline::paint(Painter& p) {
    const Rect trough = troughOf(bounds_);
    const float h = hairline(p), radius = 3;
    const Rect inner = trough.inset(h, h);
    p.fillRounded(trough, radius, theme::troughEdge);
    p.gradient(inner, radius - h, rgb(0x0F0F0F), rgb(0x191919));
    if (!seekable_) return;

    const float knob = xOf(trough, value_);
    p.pushClip({inner.x, inner.y, knob - inner.x, inner.h});
    p.gradient(inner, radius - h, rgb(0x646464), rgb(0x4C4C4C));
    p.popClip();
    if (a_ && b_ && *b_ > *a_) {
        const float from = xOf(trough, *a_), to = xOf(trough, *b_);
        p.fill({from, inner.y, to - from, inner.h}, {theme::loopFill.r, theme::loopFill.g, theme::loopFill.b, 0.55f});
        if (knob > from) p.fill({from, inner.y, std::min(knob, to) - from, inner.h}, theme::loopFill);
    }
    if (hoverX_ && drag_ == kNone) p.line({*hoverX_, inner.y}, {*hoverX_, inner.bottom()}, white(0.5f));
    if (a_) paintFlag(p, trough, *a_, true);
    if (b_) paintFlag(p, trough, *b_, false);
    paintKnob(p, {knob, trough.y + trough.h / 2}, kKnob, enabled_);
}

std::wstring Timeline::tooltipAt(Point p) const {
    if (!seekable_ || !timeText || (!hoverX_ && !drag_)) return {};
    const double at = drag_ == kMarkerA && a_ ? *a_ : drag_ == kMarkerB && b_ ? *b_ : fractionAt(p);
    return timeText(at);
}

std::optional<Point> Timeline::bubbleAt(Point p) const {
    const Rect trough = troughOf(bounds_);
    const double at = drag_ == kMarkerA && a_ ? *a_ : drag_ == kMarkerB && b_ ? *b_ : fractionAt(p);
    return Point{xOf(trough, at), trough.y - 5};
}

bool Timeline::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    if (!seekable_) return true;
    const Rect trough = troughOf(bounds_);
    const auto grabbed = [&](const std::optional<double>& marker, bool isA) {
        return marker && flagOf(trough, *marker, isA).inset(-2, -4).contains(e.pos);
    };
    const bool onA = grabbed(a_, true), onB = grabbed(b_, false);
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
    if (seekable_) hoverX_ = xOf(troughOf(bounds_), fractionAt(e.pos));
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
