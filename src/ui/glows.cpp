// Soft coloured light: the glows on the ground of a window. Each keeps its size, only its place follows the window.
#include <array>
#include "ui/controls.h"
#include "ui/internal.h"

namespace ui {
namespace {

struct Glow { Color color; float left, top; Point center; Size radius; };       // center + (left, top) * size of the window
constexpr Glow kGlows[] = {
    {theme::glowBrown, 0, 0.60f, {165, 0}, {150, 110}},
    {theme::glowBlue, 0, 0.66f, {0, 0}, {150, 170}},
    {theme::glowRed, 0, 0, {50, -10}, {330, 270}},
};

struct Brushes { unsigned generation = 0; std::array<ComPtr<ID2D1RadialGradientBrush>, std::size(kGlows)> all; };
Brushes g_brushes;

ID2D1RadialGradientBrush* brushOf(size_t i) {
    Devices* d = devices();
    if (!d) return nullptr;
    if (g_brushes.generation != d->generation) g_brushes = {d->generation, {}};
    auto& brush = g_brushes.all[i];
    if (!brush) {
        const Color c = kGlows[i].color;
        const D2D1_GRADIENT_STOP stops[] = {{0, {c.r, c.g, c.b, 1}}, {1, {c.r, c.g, c.b, 0}}};
        ComPtr<ID2D1GradientStopCollection> fade;
        if (SUCCEEDED(d->context->CreateGradientStopCollection(stops, 2, &fade)))
            d->context->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({}, {}, 1, 1), fade.Get(), &brush);
    }
    return brush.Get();
}

}  // namespace

void releaseGlows() { g_brushes = {}; }

void drawGlows(Painter& p, Size window) {
    for (size_t i = 0; i < std::size(kGlows); ++i) {
        const Glow& g = kGlows[i];
        ID2D1RadialGradientBrush* brush = brushOf(i);
        if (!brush) return;
        const D2D1_POINT_2F c{g.center.x + g.left * window.w, g.center.y + g.top * window.h};
        brush->SetCenter(c);
        brush->SetRadiusX(g.radius.w);
        brush->SetRadiusY(g.radius.h);
        p.raw()->FillRectangle({std::max(0.0f, c.x - g.radius.w), std::max(0.0f, c.y - g.radius.h), std::min(window.w, c.x + g.radius.w),
                                std::min(window.h, c.y + g.radius.h)}, brush);
    }
}

}  // namespace ui
