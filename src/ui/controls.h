// Shared by the controls.
#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>
#include "ui/widgets.h"

namespace ui {

using theme::black, theme::white;

inline float hairline(const Painter& p) { return std::max(1.0f, std::floor(p.scale() + 0.01f)) / p.scale(); }

inline constexpr float kKnobRadius = 6, kTrackHeight = 4;

void paintKnob(Painter&, Point center, float radius, bool enabled);
void paintAccent(Painter&, Rect, float radius, bool hovered, bool down);        // the blue body with its shadow and light edge

void releaseGlows();
void useSystemFontOnly(bool);                     // tests only: as if Inter were missing

}  // namespace ui
