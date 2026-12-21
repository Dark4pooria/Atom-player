#include <algorithm>
#include <cmath>
#include "ui/internal.h"

namespace ui {
namespace {

D2D1_COLOR_F toD2D(Color c) { return {c.r, c.g, c.b, c.a}; }
bool same(Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }

ID2D1LinearGradientBrush* gradientBrush(Devices& d, Color top, Color bottom) {
    for (const auto& g : d.gradients)
        if (same(g.top, top) && same(g.bottom, bottom)) return g.brush.Get();
    const D2D1_GRADIENT_STOP stops[] = {{0, toD2D(top)}, {1, toD2D(bottom)}};
    ComPtr<ID2D1GradientStopCollection> collection;
    Devices::Gradient g{top, bottom, nullptr};
    if (FAILED(d.context->CreateGradientStopCollection(stops, 2, &collection)) ||
        FAILED(d.context->CreateLinearGradientBrush({}, collection.Get(), &g.brush)))
        return nullptr;
    d.gradients.push_back(std::move(g));
    return d.gradients.back().brush.Get();
}

ComPtr<ID2D1StrokeStyle> g_dashes;

ID2D1StrokeStyle* dashedStroke() {
    if (!g_dashes) {
        constexpr float dashes[] = {4.5f, 3.5f};
        const auto props = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                                                       D2D1_LINE_JOIN_MITER, 10, D2D1_DASH_STYLE_CUSTOM, 0);
        direct2d()->CreateStrokeStyle(props, dashes, ARRAYSIZE(dashes), &g_dashes);
    }
    return g_dashes.Get();
}

}  // namespace

void releaseDashes() { g_dashes.Reset(); }

ID2D1Brush* Canvas::solid(Color c) {
    devices_.brush->SetColor(toD2D(c));
    return devices_.brush.Get();
}

float Canvas::snap(float v) const { return std::floor(v * scale_ + 0.5f) / scale_; }
D2D1_RECT_F Canvas::snap(Rect r) const { return {snap(r.x), snap(r.y), snap(r.right()), snap(r.bottom())}; }
float Canvas::hairline(float width) const { return std::max(1.0f, std::floor(width * scale_ + 0.01f)) / scale_; }

void Canvas::fill(Rect r, Color c) {
    if (!hidden(r)) context_->FillRectangle(snap(r), solid(c));
}

void Canvas::fillRounded(Rect r, float radius, Color c) {
    if (!hidden(r)) context_->FillRoundedRectangle({snap(r), radius, radius}, solid(c));
}

void Canvas::gradient(Rect r, float radius, Color top, Color bottom) {
    if (hidden(r)) return;
    ID2D1LinearGradientBrush* brush = gradientBrush(devices_, top, bottom);
    if (!brush) return;
    brush->SetStartPoint({0, r.y});
    brush->SetEndPoint({0, r.bottom()});
    if (radius > 0) context_->FillRoundedRectangle({snap(r), radius, radius}, brush);
    else context_->FillRectangle(snap(r), brush);
}

void Canvas::strokeRounded(Rect r, float radius, Color c, float width, bool dashed) {
    if (hidden(r)) return;
    const float w = hairline(width), half = w / 2;       // drawn inside the rectangle
    D2D1_RECT_F box = snap(r);
    box = {box.left + half, box.top + half, box.right - half, box.bottom - half};
    const float corner = std::max(0.0f, radius - half);
    context_->DrawRoundedRectangle({box, corner, corner}, solid(c), w, dashed ? dashedStroke() : nullptr);
}

void Canvas::line(Point a, Point b, Color c, float width) {
    const float w = hairline(width);
    if (a.y == b.y) {
        const float y = snap(a.y - w / 2);
        context_->FillRectangle({snap(std::min(a.x, b.x)), y, snap(std::max(a.x, b.x)), y + w}, solid(c));
    } else if (a.x == b.x) {
        const float x = snap(a.x - w / 2);
        context_->FillRectangle({x, snap(std::min(a.y, b.y)), x + w, snap(std::max(a.y, b.y))}, solid(c));
    } else {
        context_->DrawLine({a.x, a.y}, {b.x, b.y}, solid(c), width);
    }
}

void Canvas::circle(Point center, float radius, Color c) { context_->FillEllipse({{center.x, center.y}, radius, radius}, solid(c)); }

void Canvas::icon(Icon i, Rect box, Color c) {
    if (!hidden(box)) drawIcon(context_, solid(c), i, box, scale_);
}

void Canvas::text(std::wstring_view text, Rect r, TextStyle style, Color c, Align align) {
    if (text.empty() || r.w <= 0 || hidden(r)) return;
    const auto layout = textLayout(text, style, false, {r.w, r.h}, align);
    DWRITE_LINE_METRICS line{};
    UINT32 lines = 0;
    if (!layout || FAILED(layout->GetLineMetrics(&line, 1, &lines))) return;
    const float baseline = snap(r.y + (r.h + font(style).capHeight) / 2);   // capitals sit in the optical centre
    context_->DrawTextLayout({r.x, baseline - line.baseline}, layout.Get(), solid(c), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}

void Canvas::textWrapped(std::wstring_view text, Rect r, TextStyle style, Color c, Align align) {
    if (text.empty() || r.w <= 0 || hidden(r)) return;
    if (const auto layout = textLayout(text, style, true, {r.w, r.h}, align))
        context_->DrawTextLayout({r.x, snap(r.y)}, layout.Get(), solid(c), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT | D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Canvas::pushClip(Rect r) { context_->PushAxisAlignedClip(snap(r), D2D1_ANTIALIAS_MODE_ALIASED); }
void Canvas::popClip() { context_->PopAxisAlignedClip(); }

void drawShadow(Painter& p, Rect box, float radius, float blur, float opacity) {
    // Nested translucent shapes whose alphas add up to a smooth falloff: no effect graph, no extra surfaces.
    const int steps = std::max(8, static_cast<int>(blur * p.scale() / 1.5f));
    float covered = 0;
    for (int i = 1; i <= steps; ++i) {
        const float t = static_cast<float>(i) / steps;                   // 0 = outer rim, 1 = at the box
        const float target = opacity * t * t;
        const float grow = blur * (1 - t);
        const Rect ring{box.x - grow, box.y - grow + blur / 4, box.w + 2 * grow, box.h + 2 * grow};
        p.fillRounded(ring, radius + grow, {0, 0, 0, 1 - (1 - target) / (1 - covered)});
        covered = target;
    }
}

}  // namespace ui
