// Drawing shared by the controls.
#pragma once
#include <algorithm>
#include <cmath>
#include "ui/widgets.h"

namespace ui {

constexpr Color white(float alpha) { return {1, 1, 1, alpha}; }
constexpr Color black(float alpha) { return {0, 0, 0, alpha}; }

inline float hairline(const Painter& p) { return std::max(1.0f, std::floor(p.scale() + 0.01f)) / p.scale(); }

// Raised grey body: dark rim, vertical gradient, light hairline along the top edge.
void paintRaised(Painter&, Rect, float radius, Color top, Color bottom);
// White round knob with a soft rim.
void paintKnob(Painter&, Point center, float radius, bool enabled);

}  // namespace ui
