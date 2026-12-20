// Our own icons on a 16 x 16 grid. Upright bars snap to whole pixels, symmetrically, so they stay crisp at every scale.
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <initializer_list>
#include "ui/internal.h"

namespace ui {
namespace {

struct Glyph {
    const char* fill = "";                        // absolute M L H V C A Z, even-odd
    const char* stroke = "";
    float width = 1.5f;                           // of `stroke`
    float soften = 0;                             // rounds the corners of `fill`
    std::array<Rect, 6> bars{};
    bool blocks = false;                          // `bars` are big: their edges snap. Otherwise they are lines: their centres snap
    bool mirrored = false;                        // flipped left to right
};

constexpr char kLoopArrows[] = "M10.75 1.75 L14.5 4.5 L10.75 7.25 Z M5.25 8.75 L1.5 11.5 L5.25 14.25 Z";
constexpr char kLoopPath[] = "M2.75 8 V7 A2.5 2.5 0 0 1 5.25 4.5 H10.75 M13.25 8 V9 A2.5 2.5 0 0 1 10.75 11.5 H5.25";
constexpr char kLoopArrowsOne[] = "M10.75 1.75 L14.5 4.5 L10.75 7.25 Z M5.25 8.75 L1.5 11.5 L5.25 14.25 Z M8 5.75 V7.25 L6.5 8.2 V6.75 Z";
constexpr char kSpeaker[] = "M1.25 6 H3.5 L7 3 V13 L3.5 10 H1.25 Z";
constexpr char kTurnArrow[] = "M13.5 7.3 L9.25 6.25 L13.25 2.9 Z";
constexpr char kTurnArc[] = "M12.7 10.2 A5 5 0 1 1 11.4 4.85";
constexpr char kDouble[] = "M1.25 3.9 L8 8 L1.25 12.1 Z M8.25 3.9 L15 8 L8.25 12.1 Z";

Glyph describe(Icon icon) {
    switch (icon) {
    case Icon::Previous: return {.fill = kDouble, .mirrored = true};
    case Icon::Next: return {.fill = kDouble};
    case Icon::Play: return {.fill = "M4.5 3.4 L12.75 8 L4.5 12.6 Z"};
    case Icon::Pause: return {.bars = {{{4, 3.5f, 3, 9}, {9, 3.5f, 3, 9}}}, .blocks = true};
    case Icon::Stop: return {.bars = {{{4.75f, 4.75f, 6.5f, 6.5f}}}, .blocks = true};
    case Icon::List: return {.bars = {{{3, 4.25f, 10, 1}, {3, 7.5f, 10, 1}, {3, 10.75f, 10, 1}}}};
    case Icon::Repeat: return {.fill = kLoopArrows, .stroke = kLoopPath};
    case Icon::RepeatOne: return {.fill = kLoopArrowsOne, .stroke = kLoopPath, .bars = {{{7.4f, 5.75f, 1.2f, 4.5f}}}};
    case Icon::VolumeMute: return {.fill = kSpeaker, .stroke = "M10 5.9 L14.2 10.1 M14.2 5.9 L10 10.1", .width = 1.4f};
    case Icon::VolumeLow: return {.fill = kSpeaker, .stroke = "M9.1 5.9 A3 3 0 0 1 9.1 10.1", .width = 1.3f};
    case Icon::VolumeHigh: return {.fill = kSpeaker, .stroke = "M9.1 5.9 A3 3 0 0 1 9.1 10.1 M11 3.9 A5.8 5.8 0 0 1 11 12.1 M12.9 2 A8.5 8.5 0 0 1 12.9 14", .width = 1.3f};
    case Icon::Sliders: return {.bars = {{{3.25f, 2.5f, 1, 11}, {7.5f, 2.5f, 1, 11}, {11.75f, 2.5f, 1, 11}, {1.55f, 9.5f, 4.4f, 2}, {5.8f, 4, 4.4f, 2}, {10.05f, 8, 4.4f, 2}}}};
    case Icon::FullscreenEnter: return {.fill = "M8.5 2.25 H13.75 V7.5 Z M7.5 13.75 H2.25 V8.5 Z", .stroke = "M11.75 4.25 L9.25 6.75 M4.25 11.75 L6.75 9.25", .width = 1.8f};
    case Icon::FullscreenExit: return {.fill = "M8.75 2 V7.25 H14 Z M7.25 14 V8.75 H2 Z", .stroke = "M10.75 5.25 L13.25 2.75 M5.25 10.75 L2.75 13.25", .width = 1.8f};
    case Icon::RotateRight: return {.fill = kTurnArrow, .stroke = kTurnArc, .width = 1.6f};
    case Icon::RotateLeft: return {.fill = kTurnArrow, .stroke = kTurnArc, .width = 1.6f, .mirrored = true};
    case Icon::MirrorHorizontal: return {.fill = "M6 3.5 V12.5 H1.25 Z", .stroke = "M10 3.9 V12.2 H14.3 Z", .width = 1.1f, .bars = {{{7.5f, 1.5f, 1, 13}}}};
    case Icon::MirrorVertical: return {.fill = "M3.5 6 H12.5 V1.25 Z", .stroke = "M3.9 10 H12.2 V14.3 Z", .width = 1.1f, .bars = {{{1.5f, 7.5f, 13, 1}}}};
    case Icon::Close: return {.stroke = "M4 4 L12 12 M12 4 L4 12", .width = 1.8f};
    case Icon::Minus: return {.bars = {{{3, 7.25f, 10, 1.5f}}}};
    case Icon::Plus: return {.bars = {{{3, 7.25f, 10, 1.5f}, {7.25f, 3, 1.5f, 10}}}};
    case Icon::Search: return {.stroke = "M11 6.75 A4.25 4.25 0 1 1 2.5 6.75 A4.25 4.25 0 1 1 11 6.75 Z M9.9 9.9 L13.75 13.75", .width = 1.5f};
    case Icon::ChevronRight: return {.fill = "M5.5 3.75 L11 8 L5.5 12.25 Z"};
    case Icon::ChevronUpDown: return {.fill = "M8 2.5 L11 6.75 H5 Z M8 13.5 L5 9.25 H11 Z"};
    case Icon::Check: return {.stroke = "M3.25 8.5 L6.5 11.9 L12.75 4.1", .width = 1.8f};
    case Icon::Bullet: return {.fill = "M10.75 8 A2.75 2.75 0 1 1 5.25 8 A2.75 2.75 0 1 1 10.75 8 Z"};
    case Icon::ArrowDown: return {.fill = "M5.5 1.5 H10.5 V9.25 H13 L8 14.5 L3 9.25 H5.5 Z"};
    case Icon::ArrowLeft: return {.fill = "M1.75 8 L7.5 2.75 V6.25 H14.25 V9.75 H7.5 V13.25 Z"};
    case Icon::PlaylistFile: return {.fill = "M7.4 11.2 A1.35 1.15 0 1 1 4.7 11.2 A1.35 1.15 0 1 1 7.4 11.2 Z M11.1 10.4 A1.35 1.15 0 1 1 8.4 10.4 A1.35 1.15 0 1 1 11.1 10.4 Z M6.5 7.2 L11.1 6.2 V7.6 L6.5 8.6 Z",
                                     .stroke = "M9 1.5 H2.75 V14.5 H13.25 V5.5 Z M9 1.75 V5.5 H13 M6.9 8 V11 M10.6 7 V10.3", .width = 1.0f};
    case Icon::Film: return {.fill = "M1.5 2 H14.5 V14 H1.5 Z M4.75 3 V7.5 H11.25 V3 Z M4.75 8.5 V13 H11.25 V8.5 Z "
                                     "M2.4 3.2 V4.6 H3.8 V3.2 Z M2.4 5.95 V7.35 H3.8 V5.95 Z M2.4 8.65 V10.05 H3.8 V8.65 Z M2.4 11.4 V12.8 H3.8 V11.4 Z "
                                     "M12.2 3.2 V4.6 H13.6 V3.2 Z M12.2 5.95 V7.35 H13.6 V5.95 Z M12.2 8.65 V10.05 H13.6 V8.65 Z M12.2 11.4 V12.8 H13.6 V11.4 Z"};
    case Icon::Music: return {.fill = "M6.2 12.4 A2.1 1.75 0 1 1 2 12.4 A2.1 1.75 0 1 1 6.2 12.4 Z M14 10.9 A2.1 1.75 0 1 1 9.8 10.9 A2.1 1.75 0 1 1 14 10.9 Z "
                                      "M5 3.2 L14 1.5 V4.6 L5 6.3 Z", .stroke = "M5.6 5 V12.2 M13.4 3.5 V10.7", .width = 1.2f};
    case Icon::Download: return {.fill = "M6.6 1.75 H9.4 V6.5 H12.25 L8 11 L3.75 6.5 H6.6 Z", .stroke = "M2.5 10.75 V13.5 H13.5 V10.75", .width = 1.5f};
    case Icon::Folder: return {.fill = "M2 4 H6.25 L7.6 5.5 H14 V12.75 H2 Z", .soften = 1};
    case Icon::Trash: return {.fill = "M4 5.75 H12 L11.4 14 H4.6 Z M6.1 7.2 V12.6 H7 V7.2 Z M9 7.2 V12.6 H9.9 V7.2 Z", .stroke = "M6 3.2 V1.9 H10 V3.2", .width = 1.1f, .soften = 0.5f, .bars = {{{2.5f, 3.25f, 11, 1.25f}}}};
    case Icon::Warning: return {.fill = "M8 2 L14.5 13.5 H1.5 Z M6.8 5.6 V10.2 H9.2 V5.6 Z M6.8 10.8 V13 H9.2 V10.8 Z", .soften = 0.8f};
    }
    return {};
}

class PathReader {
public:
    PathReader(const char* text, ID2D1GeometrySink* sink, bool filled) : at_(text), end_(text + std::char_traits<char>::length(text)), sink_(sink), filled_(filled) {}
    void run() {
        char command = 0;
        while (skipSpace(), at_ != end_) {
            if (*at_ >= 'A' && *at_ <= 'Z') command = *at_++;
            step(command);
        }
        close(D2D1_FIGURE_END_OPEN);
    }
private:
    void step(char command) {
        switch (command) {
        case 'M': close(D2D1_FIGURE_END_OPEN); pen_ = point(); sink_->BeginFigure(pen_, filled_ ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW); open_ = true; break;
        case 'L': pen_ = point(); sink_->AddLine(pen_); break;
        case 'H': pen_.x = number(); sink_->AddLine(pen_); break;
        case 'V': pen_.y = number(); sink_->AddLine(pen_); break;
        case 'A': {
            const float rx = number(), ry = number(), angle = number();
            const bool large = number() != 0, clockwise = number() != 0;
            pen_ = point();
            sink_->AddArc({pen_, {rx, ry}, angle, clockwise ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                           large ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL});
            break;
        }
        case 'Z': close(D2D1_FIGURE_END_CLOSED); break;
        default: at_ = end_;
        }
    }
    void close(D2D1_FIGURE_END how) { if (std::exchange(open_, false)) sink_->EndFigure(how); }
    void skipSpace() { while (at_ != end_ && *at_ == ' ') ++at_; }
    float number() { skipSpace(); float v = 0; at_ = std::from_chars(at_, end_, v).ptr; return v; }
    D2D1_POINT_2F point() { const float x = number(); return {x, number()}; }
    const char *at_, *end_; ID2D1GeometrySink* sink_; D2D1_POINT_2F pen_{}; bool filled_, open_ = false;
};

ComPtr<ID2D1PathGeometry> geometry(const char* path, bool filled) {
    ComPtr<ID2D1PathGeometry> shape;
    ComPtr<ID2D1GeometrySink> sink;
    if (!*path || FAILED(direct2d()->CreatePathGeometry(&shape)) || FAILED(shape->Open(&sink))) return nullptr;
    PathReader(path, sink.Get(), filled).run();
    return SUCCEEDED(sink->Close()) ? shape : nullptr;
}

struct Built { Glyph glyph; ComPtr<ID2D1PathGeometry> fill, stroke; bool ready = false; };
struct IconCache { std::array<Built, static_cast<size_t>(Icon::Warning) + 1> icons; ComPtr<ID2D1StrokeStyle> round; };
IconCache g_cache;

const Built& built(Icon icon) {
    Built& b = g_cache.icons[static_cast<size_t>(icon)];
    if (!b.ready) {
        b.glyph = describe(icon);
        b.fill = geometry(b.glyph.fill, true);
        b.stroke = geometry(b.glyph.stroke, false);
        b.ready = true;
    }
    return b;
}

ID2D1StrokeStyle* roundStroke() {
    if (!g_cache.round)
        direct2d()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                                      nullptr, 0, &g_cache.round);
    return g_cache.round.Get();
}

}  // namespace

void releaseIcons() { g_cache = {}; }

namespace {

// Places icon lines and blocks on one axis. All lengths in pixels; the grid is `size` pixels long.
struct AxisSnap {
    float origin, size, unit;                     // unit: pixels per grid step
    int firstLength = 0;

    static float round(float v) { return std::floor(v + 0.5f); }
    std::pair<float, float> block(float from, float length) const {
        const float odd = static_cast<int>(size) % 2 ? 0.5f : 0.0f;
        const auto edge = [&](float v) { return origin + size / 2 + std::copysign(round(std::abs(v - 8) * unit - odd) + odd, v - 8); };
        return {edge(from), edge(from + length)};
    }
    std::pair<float, float> line(float from, float length) {
        int px = std::max(1, static_cast<int>(round(length * unit)));
        if (!firstLength) firstLength = px;
        if ((px - firstLength) % 2) px += length * unit > px ? 1 : -1;        // same parity: shares the first line's centre
        const float centre = from + length / 2 - 8;
        const float start = std::floor(origin + size / 2 + std::copysign(round(std::abs(centre) * unit), centre) - px / 2.0f + 0.5f);
        return {start, start + std::max(1, px)};
    }
};

}  // namespace

void drawIcon(ID2D1DeviceContext* context, ID2D1Brush* brush, Icon icon, Rect box, float scale) {
    const Built& b = built(icon);
    const float size = AxisSnap::round(std::min(box.w, box.h) * scale);       // whole pixels
    const float left = AxisSnap::round((box.x + box.w / 2) * scale - size / 2), top = AxisSnap::round((box.y + box.h / 2) * scale - size / 2);
    const float unit = size / 16 / scale, x = left / scale, y = top / scale;

    AxisSnap across{left, size, size / 16}, down{top, size, size / 16};
    for (const Rect& bar : b.glyph.bars) {
        if (bar.w <= 0) break;
        const auto [x0, x1] = b.glyph.blocks ? across.block(bar.x, bar.w) : across.line(bar.x, bar.w);
        const auto [y0, y1] = b.glyph.blocks ? down.block(bar.y, bar.h) : down.line(bar.y, bar.h);
        context->FillRectangle({x0 / scale, y0 / scale, x1 / scale, y1 / scale}, brush);
    }
    if (!b.fill && !b.stroke) return;

    D2D1_MATRIX_3X2_F before;
    context->GetTransform(&before);
    const auto place = b.glyph.mirrored ? D2D1::Matrix3x2F(-unit, 0, 0, unit, x + 16 * unit, y) : D2D1::Matrix3x2F(unit, 0, 0, unit, x, y);
    context->SetTransform(place * *D2D1::Matrix3x2F::ReinterpretBaseType(&before));
    if (b.fill) {
        context->FillGeometry(b.fill.Get(), brush);
        if (b.glyph.soften > 0) context->DrawGeometry(b.fill.Get(), brush, b.glyph.soften, roundStroke());
    }
    if (b.stroke) context->DrawGeometry(b.stroke.Get(), brush, b.glyph.width, roundStroke());
    context->SetTransform(before);
}

}  // namespace ui
