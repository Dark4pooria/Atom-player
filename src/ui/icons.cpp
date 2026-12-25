// Our own line icons on a 24 x 24 grid: 1.5 wide, round ends and joins. Upright and level lines snap to whole pixels, the same
// way on both sides of the middle, so that every icon stays crisp and centred at every size and scale.
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <map>
#include <numbers>
#include "ui/internal.h"

namespace ui {
namespace {

// The paths know these commands, with numbers on the grid:
//   M x y   L x y   H x   V y   A rx ry 0 large clockwise x y      as in SVG
//   R r x y x y ...      lines with round corners                  P r x y x y ...      the same, closed
//   O x y r              circle
//   l dx dy              line that is never bent by the snapping: arrow heads
//   o r                  circle around the pen, never bent
struct Glyph {
    const char* lines = "";
    const char* fill = "";
    const char* fixed = "";                       // more lines, which `mirrored` leaves alone
    bool mirrored = false;                        // flipped left to right
    bool slanting = false;                        // no upright or level lines: slanting ones start whole pixels from the middle and run through pixel centres
};

constexpr char kNext[] = "P 1.5 5.25 5.25 16.25 12 5.25 18.75 M 18.75 5.25 V 18.75";
constexpr char kSkip[] = "M 20.25 5.25 H 9.75 A 6 6 0 0 0 7.7 16.89 M 20.25 5.25 l -3 -3 M 20.25 5.25 l -3 3";
constexpr char kTurn[] = "M 19.1 9 A 7.75 7.75 0 1 0 18.7 15.95 M 19.5 4.5 V 9 H 15";
#define LOOP "R 3 3.75 11.25 3.75 6.75 20.25 6.75 M 20.25 6.75 l -3 -3 M 20.25 6.75 l -3 3 " \
             "R 3 20.25 12.75 20.25 17.25 3.75 17.25 M 3.75 17.25 l 3 -3 M 3.75 17.25 l 3 3 "
#define SPEAKER "P 0.6 3 9 6.75 9 11.75 4.2 11.75 19.8 6.75 15 3 15 "

Glyph describe(Icon icon) {
    switch (icon) {
    case Icon::Previous: return {.lines = kNext, .mirrored = true};
    case Icon::Next: return {.lines = kNext};
    case Icon::Play: return {.lines = "P 1.25 6.75 3.4 20.8 12 6.75 20.6"};
    case Icon::Pause: return {.lines = "P 1 6.75 5.25 9.75 5.25 9.75 18.75 6.75 18.75 P 1 14.25 5.25 17.25 5.25 17.25 18.75 14.25 18.75"};
    case Icon::Stop: return {.lines = "P 1.75 5.25 5.25 18.75 5.25 18.75 18.75 5.25 18.75"};
    case Icon::List: return {.lines = "M 8.25 6 H 20.25 M 8.25 12 H 20.25 M 8.25 18 H 20.25", .fill = "M 4.5 6 o 1.15 M 4.5 12 o 1.15 M 4.5 18 o 1.15"};
    case Icon::Repeat: return {.lines = LOOP};
    case Icon::RepeatOne: return {.lines = LOOP "M 12.75 14.6 V 9.4 l -1.7 1.2"};
    case Icon::VolumeMute: return {.lines = SPEAKER "M 15.9 9.5 l 5 5 M 15.9 14.5 l 5 -5"};
    case Icon::VolumeLow: return {.lines = SPEAKER "M 14.9 8.4 A 4.6 4.6 0 0 1 14.9 15.6"};
    case Icon::VolumeHigh: return {.lines = SPEAKER "M 14.9 8.4 A 4.6 4.6 0 0 1 14.9 15.6 M 17.4 5.6 A 8.2 8.2 0 0 1 17.4 18.4"};
    case Icon::Sliders: return {.lines = "M 5.25 3.75 V 6.75 M 5.25 11.25 V 20.25 M 5.25 9 o 2.25 M 12 3.75 V 13.5 M 12 18 V 20.25 M 12 15.75 o 2.25 "
                                         "M 18.75 3.75 V 6.75 M 18.75 11.25 V 20.25 M 18.75 9 o 2.25"};
    case Icon::FullscreenEnter: return {.lines = "R 1.75 4.5 9 4.5 4.5 9 4.5 R 1.75 15 4.5 19.5 4.5 19.5 9 R 1.75 19.5 15 19.5 19.5 15 19.5 R 1.75 9 19.5 4.5 19.5 4.5 15"};
    case Icon::FullscreenExit: return {.lines = "R 1.75 9 4.5 9 9 4.5 9 R 1.75 15 4.5 15 9 19.5 9 R 1.75 19.5 15 15 15 15 19.5 R 1.75 9 19.5 9 15 4.5 15"};
    case Icon::RotateRight: return {.lines = kTurn};
    case Icon::RotateLeft: return {.lines = kTurn, .mirrored = true};
    case Icon::MirrorHorizontal: return {.lines = "M 12 3.75 V 20.25 P 0.6 8.25 4.5 8.25 18 2.25 18 P 0.6 15.75 4.5 15.75 18 21.75 18"};
    case Icon::MirrorVertical: return {.lines = "M 3.75 12 H 20.25 P 0.6 4.5 8.25 18 8.25 18 2.25 P 0.6 4.5 15.75 18 15.75 18 21.75"};
    case Icon::Close: return {.lines = "M 6 6 L 18 18 M 18 6 L 6 18"};
    case Icon::Minus: return {.lines = "M 5.25 12 H 18.75"};
    case Icon::Plus: return {.lines = "M 5.25 12 H 18.75 M 12 5.25 V 18.75"};
    case Icon::Search: return {.lines = "O 10.5 10.5 6 M 14.9 14.9 L 19.75 19.75"};
    case Icon::ChevronRight: return {.lines = "M 15.75 12 l -6.75 -6.75 M 15.75 12 l -6.75 6.75", .slanting = true};
    case Icon::ChevronUpDown: return {.lines = "M 12 4.75 l -4.25 4.25 M 12 4.75 l 4.25 4.25 M 12 19.25 l -4.25 -4.25 M 12 19.25 l 4.25 -4.25", .slanting = true};
    case Icon::Check: return {.lines = "M 9.75 16.75 l -4.75 -4.75 M 9.75 16.75 l 9.25 -9.25", .slanting = true};
    case Icon::Bullet: return {.fill = "M 12 12 o 3.5", .slanting = true};
    case Icon::ArrowDown: return {.lines = "M 12 4.5 V 19.5 M 12 19.5 l -6 -6 M 12 19.5 l 6 -6"};
    case Icon::ArrowLeft: return {.lines = "M 4.5 12 H 19.5 M 4.5 12 l 6 -6 M 4.5 12 l 6 6"};
    case Icon::PlaylistFile: return {.lines = "M 3.75 5.25 H 12.75 M 3.75 9.75 H 12.75 M 3.75 14.25 H 8.25 M 17.25 17.25 V 4.5 l 3.4 2.4 O 14.625 17.25 2.625"};
    case Icon::Film: return {.lines = "P 2 3.75 4.5 20.25 4.5 20.25 19.5 3.75 19.5 M 8.25 4.5 V 19.5 M 15.75 4.5 V 19.5 "
                                      "M 3.75 9.5 H 8.25 M 3.75 14.5 H 8.25 M 15.75 9.5 H 20.25 M 15.75 14.5 H 20.25"};
    case Icon::Music: return {.lines = "R 0.5 9 17.25 9 6.25 19.5 4 19.5 15.75 O 6.375 17.25 2.625 O 16.875 15.75 2.625"};
    case Icon::Download: return {.lines = "M 12 3.75 V 15 M 12 15 l -4.5 -4.5 M 12 15 l 4.5 -4.5 R 2 4.5 16.5 4.5 20.25 19.5 20.25 19.5 16.5"};
    case Icon::Folder: return {.lines = "P 1.75 3.75 5.25 9 5.25 11.25 7.5 20.25 7.5 20.25 18.75 3.75 18.75"};
    case Icon::Trash: return {.lines = "M 4.5 6.75 H 19.5 R 1.25 9 6.75 9 3.75 15 3.75 15 6.75 R 2 6 6.75 6 20.25 18 20.25 18 6.75 M 10 10.5 V 16.5 M 14 10.5 V 16.5"};
    case Icon::Warning: return {.lines = "P 2 12 3.25 21.25 19.5 2.75 19.5 M 12 9 V 13", .fill = "M 12 16.25 o 1"};
    case Icon::Back10: return {.lines = kSkip, .fixed = "M 5.25 20.25 V 12.75 l -1.9 1.4 P 2.2 8.25 12.75 12.75 12.75 12.75 20.25 8.25 20.25", .mirrored = true};
    case Icon::Forward10: return {.lines = kSkip, .fixed = "M 12.75 20.25 V 12.75 l -1.9 1.4 P 2.2 15.75 12.75 20.25 12.75 20.25 20.25 15.75 20.25"};
    case Icon::Menu: return {.lines = "M 3.75 6 H 20.25 M 3.75 12 H 20.25 M 3.75 18 H 20.25"};
    case Icon::Subtitles: return {.lines = "P 2.25 3 5.25 21 5.25 21 18.75 3 18.75 R 1.5 10.5 9.75 7.5 9.75 7.5 14.25 10.5 14.25 R 1.5 16.5 9.75 13.5 9.75 13.5 14.25 16.5 14.25"};
    case Icon::Maximize: return {.lines = "P 1.5 5.25 5.25 18.75 5.25 18.75 18.75 5.25 18.75"};
    case Icon::Restore: return {.lines = "P 1.5 4.5 8.25 15.75 8.25 15.75 19.5 4.5 19.5 R 1.5 8.25 8.25 8.25 4.5 19.5 4.5 19.5 15.75 15.75 15.75"};
    case Icon::Enlarge: return {.lines = "M 14.25 4.5 H 19.5 V 9.75 M 19.5 4.5 L 13.5 10.5 M 9.75 19.5 H 4.5 V 14.25 M 4.5 19.5 L 10.5 13.5"};
    }
    return {};
}

struct Figure {                                   // one piece of a path, points still on the grid
    enum class Kind { Curves, Corners, Circle } kind = Kind::Curves;
    struct Step { enum class Kind { Line, Curve, Fixed } kind; Point a, b, to; };   // Fixed: `to` is relative
    Point from{};
    std::vector<Step> steps;                      // Curves
    std::vector<Point> corners;                   // Corners
    float radius = 0;                             // Corners, Circle
    bool closed = false;
};

// Reads a path and notes which lines run along the axes: those are the ones to snap.
class PathReader {
public:
    std::vector<Figure> figures;
    std::vector<float> upright, level;            // x and y of such lines
    bool slanting = false;

    void read(const char* text, bool mirrored) {
        at_ = text;
        end_ = text + std::char_traits<char>::length(text);
        mirrored_ = mirrored;
        char command = 0;
        while (skipSpace(), at_ != end_) {
            if (std::isalpha(static_cast<unsigned char>(*at_))) command = *at_++;
            step(command);
        }
    }
private:
    void step(char command) {
        switch (command) {
        case 'M':
            pen_ = point();
            if (slanting) snapTo(pen_);
            figures.push_back({.from = pen_});
            break;
        case 'L': line(point()); break;
        case 'H': line({flip(number()), pen_.y}); break;
        case 'V': line({pen_.x, number()}); break;
        case 'A': arc(); break;
        case 'l': {
            const float dx = number() * (mirrored_ ? -1 : 1);
            figures.back().steps.push_back({Figure::Step::Kind::Fixed, {}, {}, {dx, number()}});
            break;
        }
        case 'o':
            snapTo(pen_);
            figures.back() = {.kind = Figure::Kind::Circle, .from = pen_, .radius = number()};
            break;
        case 'O': circle(); break;
        case 'R': case 'P': corners(command == 'P'); break;
        default: at_ = end_;
        }
    }
    void line(Point to) {
        note(pen_, to);
        figures.back().steps.push_back({Figure::Step::Kind::Line, {}, {}, to});
        pen_ = to;
    }
    void corners(bool closed) {
        Figure f{.kind = Figure::Kind::Corners, .radius = number(), .closed = closed};
        while (skipSpace(), at_ != end_ && !std::isalpha(static_cast<unsigned char>(*at_))) f.corners.push_back(point());
        for (size_t i = closed ? 0 : 1; i < f.corners.size(); ++i) note(f.corners[i ? i - 1 : f.corners.size() - 1], f.corners[i]);
        figures.push_back(std::move(f));
    }
    void circle() {
        const Point c = point();
        const float r = number();
        pen_ = {c.x + r, c.y};
        figures.push_back({.from = pen_, .closed = true});
        curve(c, r, r, 0, 2 * std::numbers::pi_v<float>);
    }
    void arc() {                                  // from the pen, by the formulas of the SVG standard for an ellipse that is not turned
        float rx = number(), ry = number();
        number();
        const bool large = number() != 0, clockwise = (number() != 0) != mirrored_;
        const Point to = point();
        const float x = (pen_.x - to.x) / 2, y = (pen_.y - to.y) / 2;
        const float grow = std::sqrt(x * x / (rx * rx) + y * y / (ry * ry));
        if (grow > 1) rx *= grow, ry *= grow;
        const float d = rx * rx * y * y + ry * ry * x * x;
        const float k = std::sqrt(std::max(0.0f, rx * rx * ry * ry / d - 1)) * (large == clockwise ? -1 : 1);
        const Point c{k * rx * y / ry + (pen_.x + to.x) / 2, -k * ry * x / rx + (pen_.y + to.y) / 2};
        const float start = std::atan2((pen_.y - c.y) / ry, (pen_.x - c.x) / rx);
        float sweep = std::atan2((to.y - c.y) / ry, (to.x - c.x) / rx) - start;
        constexpr float turn = 2 * std::numbers::pi_v<float>;
        if (clockwise && sweep < 0) sweep += turn;
        if (!clockwise && sweep > 0) sweep -= turn;
        curve(c, rx, ry, start, sweep);
        pen_ = to;
    }
    // Pieces end where the curve touches an axis, so that its highest and widest points snap like lines.
    void curve(Point c, float rx, float ry, float start, float sweep) {
        constexpr float quarter = std::numbers::pi_v<float> / 2;
        const float end = start + sweep, way = sweep < 0 ? -1.0f : 1.0f;
        for (float from = start; (end - from) * way > 1e-3f;) {
            float next = way > 0 ? (std::floor(from / quarter + 1e-3f) + 1) * quarter : (std::ceil(from / quarter - 1e-3f) - 1) * quarter;
            const bool touches = (end - next) * way > -1e-3f;
            if (!touches) next = end;
            const float k = 4.0f / 3 * std::tan((next - from) / 4);
            const auto on = [&](float t) { return Point{c.x + rx * std::cos(t), c.y + ry * std::sin(t)}; };
            const Point a = on(from), b = on(next);
            figures.back().steps.push_back({Figure::Step::Kind::Curve, {a.x - k * rx * std::sin(from), a.y + k * ry * std::cos(from)},
                                            {b.x + k * rx * std::sin(next), b.y - k * ry * std::cos(next)}, b});
            if (touches) (std::abs(std::sin(next)) > 0.5f ? level : upright).push_back(std::abs(std::sin(next)) > 0.5f ? b.y : b.x);
            from = next;
        }
    }
    void note(Point a, Point b) {
        if (a.x == b.x) upright.push_back(a.x);
        if (a.y == b.y) level.push_back(a.y);
    }
    void snapTo(Point p) { upright.push_back(p.x), level.push_back(p.y); }
    float flip(float x) const { return mirrored_ ? 24 - x : x; }
    void skipSpace() { while (at_ != end_ && *at_ == ' ') ++at_; }
    float number() { skipSpace(); float v = 0; at_ = std::from_chars(at_, end_, v).ptr; return v; }
    Point point() { const float x = flip(number()); return {x, number()}; }
    const char *at_ = nullptr, *end_ = nullptr;
    Point pen_{};
    bool mirrored_ = false;
};

// Where the coordinates of one axis go, in pixels. Lines get their place first, everything between them follows evenly.
class AxisSnap {
public:
    AxisSnap(std::vector<float> lines, float size, float width, bool slanting) : unit_(size / 24) {
        std::sort(lines.begin(), lines.end());
        lines.erase(std::unique(lines.begin(), lines.end(), [](float a, float b) { return b - a < 0.05f; }), lines.end());
        const bool middle = std::any_of(lines.begin(), lines.end(), [](float v) { return std::abs(v - 12) < 0.05f; });
        const auto round = [](float v) { return std::floor(v + 0.5f); };
        const float centre = middle && !slanting ? round(size / 2 - width / 2) + width / 2 : size / 2;
        for (const float line : lines) {
            const float away = std::abs(line - 12) * unit_;
            // The outer edge of a line falls on a pixel. With a line in the middle all of them share its place on the pixel.
            const float snapped = middle || slanting ? round(away) : round(centre + away + width / 2) - width / 2 - centre;
            places_.push_back({line, centre + std::copysign(snapped, line - 12)});
        }
    }
    float operator()(float v) const {
        if (places_.empty()) return v * unit_;
        if (v <= places_.front().grid) return places_.front().px + (v - places_.front().grid) * unit_;
        for (size_t i = 1; i < places_.size(); ++i) {
            const Place &a = places_[i - 1], &b = places_[i];
            if (v <= b.grid) return a.px + (v - a.grid) / (b.grid - a.grid) * (b.px - a.px);
        }
        return places_.back().px + (v - places_.back().grid) * unit_;
    }
private:
    struct Place { float grid, px; };
    std::vector<Place> places_;
    float unit_;
};

// Turns figures into a shape in pixels.
class Outline {
public:
    Outline(const AxisSnap& across, const AxisSnap& down, float unit) : across_(across), down_(down), unit_(unit) {}

    ComPtr<ID2D1PathGeometry> build(const std::vector<Figure>& figures, bool filled) {
        ComPtr<ID2D1PathGeometry> shape;
        if (figures.empty() || FAILED(direct2d()->CreatePathGeometry(&shape)) || FAILED(shape->Open(&sink_))) return nullptr;
        begin_ = filled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW;
        for (const Figure& f : figures) {
            if (f.kind == Figure::Kind::Circle) circle(f);
            else if (f.kind == Figure::Kind::Corners) corners(f);
            else curves(f);
        }
        return SUCCEEDED(sink_->Close()) ? shape : nullptr;
    }
private:
    D2D1_POINT_2F px(Point p) const { return {across_(p.x), down_(p.y)}; }
    void end(bool closed) { sink_->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN); }
    void curves(const Figure& f) {
        if (f.steps.empty()) return;
        D2D1_POINT_2F pen = px(f.from);
        sink_->BeginFigure(pen, begin_);
        for (const Figure::Step& s : f.steps) {
            if (s.kind == Figure::Step::Kind::Fixed) {
                pen = {pen.x + s.to.x * unit_, pen.y + s.to.y * unit_};
                sink_->AddLine(pen);
                continue;
            }
            pen = px(s.to);
            if (s.kind == Figure::Step::Kind::Line) sink_->AddLine(pen);
            else sink_->AddBezier({px(s.a), px(s.b), pen});
        }
        end(f.closed);
    }
    void circle(const Figure& f) {
        const D2D1_POINT_2F c = px(f.from);
        const float r = f.radius * unit_;
        sink_->BeginFigure({c.x - r, c.y}, begin_);
        for (const float x : {c.x + r, c.x - r}) sink_->AddArc({{x, c.y}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
        end(true);
    }
    void corners(const Figure& f) {
        const size_t n = f.corners.size();
        for (size_t i = 0; i < n; ++i) {
            const D2D1_POINT_2F at = px(f.corners[i]), before = px(f.corners[(i + n - 1) % n]), after = px(f.corners[(i + 1) % n]);
            const bool sharp = !f.closed && (i == 0 || i + 1 == n);
            const D2D1_POINT_2F in{at.x - before.x, at.y - before.y}, out{after.x - at.x, after.y - at.y};
            const float inLength = std::hypot(in.x, in.y), outLength = std::hypot(out.x, out.y);
            const float cross = in.x * out.y - in.y * out.x, dot = in.x * out.x + in.y * out.y;
            const float bend = std::tan(std::abs(std::atan2(cross, dot)) / 2);         // how far the corner is cut, for radius 1
            const float radius = sharp ? 0 : std::min(f.radius * unit_, std::min(inLength, outLength) / 2 / bend), cut = sharp ? 0 : radius * bend;
            const D2D1_POINT_2F start{at.x - in.x / inLength * cut, at.y - in.y / inLength * cut};
            if (i == 0) sink_->BeginFigure(start, begin_);
            else sink_->AddLine(start);
            if (radius > 0)
                sink_->AddArc({{at.x + out.x / outLength * cut, at.y + out.y / outLength * cut}, {radius, radius}, 0,
                               cross > 0 ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
        }
        end(f.closed);
    }
    const AxisSnap &across_, &down_;
    ComPtr<ID2D1GeometrySink> sink_;
    float unit_;
    D2D1_FIGURE_BEGIN begin_ = D2D1_FIGURE_BEGIN_HOLLOW;
};

struct Built { ComPtr<ID2D1PathGeometry> lines, fill; };
struct IconCache { std::map<std::pair<Icon, int>, Built> icons; ComPtr<ID2D1StrokeStyle> round; };   // for each size in pixels
IconCache g_cache;

// As heavy as in the mockup.
constexpr float kLine = 2.0f;
float lineWidth(int px) { return std::max(1.0f, kLine * px / 24); }

const Built& built(Icon icon, int px) {
    const auto [entry, isNew] = g_cache.icons.try_emplace({icon, px});
    if (!isNew) return entry->second;
    const Glyph glyph = describe(icon);
    PathReader lines, fill;
    lines.slanting = glyph.slanting;
    lines.read(glyph.lines, glyph.mirrored);
    lines.read(glyph.fixed, false);
    fill.read(glyph.fill, glyph.mirrored);
    const auto together = [](std::vector<float> a, const std::vector<float>& b) { a.insert(a.end(), b.begin(), b.end()); return a; };
    const float size = static_cast<float>(px);
    const AxisSnap across(together(lines.upright, fill.upright), size, lineWidth(px), glyph.slanting);
    const AxisSnap down(together(lines.level, fill.level), size, lineWidth(px), glyph.slanting);
    entry->second = {Outline(across, down, size / 24).build(lines.figures, false), Outline(across, down, size / 24).build(fill.figures, true)};
    return entry->second;
}

ID2D1StrokeStyle* roundStroke() {
    if (!g_cache.round)
        direct2d()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                                      nullptr, 0, &g_cache.round);
    return g_cache.round.Get();
}

}  // namespace

void releaseIcons() { g_cache = {}; }

void drawIcon(ID2D1DeviceContext* context, ID2D1Brush* brush, Icon icon, Rect box, float scale) {
    const auto round = [](float v) { return std::floor(v + 0.5f); };
    const int px = static_cast<int>(round(std::min(box.w, box.h) * scale));
    if (px <= 0) return;
    const Built& b = built(icon, px);
    const float left = round((box.x + box.w / 2) * scale - px / 2.0f), top = round((box.y + box.h / 2) * scale - px / 2.0f);
    D2D1_MATRIX_3X2_F before;
    context->GetTransform(&before);
    context->SetTransform(D2D1::Matrix3x2F(1 / scale, 0, 0, 1 / scale, left / scale, top / scale) * *D2D1::Matrix3x2F::ReinterpretBaseType(&before));
    if (b.fill) context->FillGeometry(b.fill.Get(), brush);
    if (b.lines) context->DrawGeometry(b.lines.Get(), brush, lineWidth(px), roundStroke());
    context->SetTransform(before);
}

}  // namespace ui
