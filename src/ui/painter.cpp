#include "ui/controls.h"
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

D2D1_RECT_F snapped(const Painter& p, Rect r) {
    const auto snap = [s = p.scale()](float v) { return std::floor(v * s + 0.5f) / s; };
    return {snap(r.x), snap(r.y), snap(r.right()), snap(r.bottom())};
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

void releaseDashes() {
    g_dashes.Reset();
    releaseGlows();
}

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

void drawAccentShadow(Painter& p, Rect box, float radius) {
    // As a shadow of 0 5px 14px -4px in CSS: 4 smaller, 5 lower, and a fall-off with a deviation of half the 14.
    constexpr float smaller = 4, lower = 5, deviation = 7, reach = 2 * deviation;
    static_assert(reach - smaller + lower <= shadowReach);
    const Rect source = Rect{box.x, box.y + lower, box.w, box.h}.inset(smaller, smaller);
    const float height = std::min(source.w, source.h) / 2;                 // small boxes throw a weaker shadow
    const float strength = theme::accentShadow.a * std::erf(height / (deviation * std::numbers::sqrt2_v<float>));
    const float step = 1 / p.scale();
    float covered = 0;
    for (float away = reach; away > -std::min(reach, height); away -= step) {
        const float target = strength * std::erfc(away / (deviation * std::numbers::sqrt2_v<float>)) / 2;
        p.fillRounded(source.inset(-away, -away), std::max(0.0f, std::min(radius - smaller, height) + away),
                      withAlpha(theme::accentShadow, 1 - (1 - target) / (1 - covered)));
        covered = target;
    }
}

void fillTopLight(Painter& p, Rect r, float radius, Color c) {
    // What the shape covers and the same shape one pixel lower does not.
    const float w = hairline(p);
    const D2D1_RECT_F box = snapped(p, r);
    ComPtr<ID2D1RoundedRectangleGeometry> shape, lowered;
    ComPtr<ID2D1PathGeometry> light;
    ComPtr<ID2D1GeometrySink> sink;
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(direct2d()->CreateRoundedRectangleGeometry({box, radius, radius}, &shape)) ||
        FAILED(direct2d()->CreateRoundedRectangleGeometry({{box.left, box.top + w, box.right, box.bottom + w}, radius, radius}, &lowered)) ||
        FAILED(direct2d()->CreatePathGeometry(&light)) || FAILED(light->Open(&sink)) ||
        FAILED(shape->CombineWithGeometry(lowered.Get(), D2D1_COMBINE_MODE_EXCLUDE, nullptr, 0.05f, sink.Get())) || FAILED(sink->Close()) ||
        FAILED(p.raw()->CreateSolidColorBrush(toD2D(c), &brush)))
        return;
    p.raw()->FillGeometry(light.Get(), brush.Get());
}

void punchHole(Painter& p, Rect r, float radius) {
    ComPtr<ID2D1SolidColorBrush> nothing;
    if (FAILED(p.raw()->CreateSolidColorBrush({0, 0, 0, 0}, &nothing))) return;
    const D2D1_PRIMITIVE_BLEND before = p.raw()->GetPrimitiveBlend();
    p.raw()->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_COPY);
    p.raw()->FillRoundedRectangle({snapped(p, r), radius, radius}, nothing.Get());
    p.raw()->SetPrimitiveBlend(before);
}

void drawAppTile(Painter& p, Rect r) {
    constexpr float kRadius = 8, kIcon = 14, kAcross = 0.5f, kDown = 0.8660254f;     // 150 degrees, clockwise from upwards
    Devices* d = devices();
    ID2D1LinearGradientBrush* brush = d ? gradientBrush(*d, theme::appTileTop, theme::appTileBottom) : nullptr;
    if (!brush) return;
    const Point c{r.x + r.w / 2, r.y + r.h / 2};
    const float half = (r.w * kAcross + r.h * kDown) / 2, radius = kRadius * r.w / 26;
    brush->SetStartPoint({c.x - kAcross * half, c.y - kDown * half});
    brush->SetEndPoint({c.x + kAcross * half, c.y + kDown * half});
    p.raw()->FillRoundedRectangle({snapped(p, r), radius, radius}, brush);
    fillTopLight(p, r, radius, theme::appTileEdge);
    const float icon = kIcon * r.w / 26;
    p.icon(Icon::Play, r.centered(icon, icon), theme::glyph);
}

}  // namespace ui
