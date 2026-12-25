// Direct2D / DirectWrite drawing. All coordinates are DIPs.
#pragma once
#include <d2d1_3.h>
#include <dwrite_3.h>
#include <windows.h>
#include <string_view>
#include "ui/theme.h"

namespace ui {

struct Point { float x = 0, y = 0; };
struct Size { float w = 0, h = 0; };
struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    float right() const { return x + w; }
    float bottom() const { return y + h; }
    bool contains(Point p) const { return p.x >= x && p.y >= y && p.x < x + w && p.y < y + h; }
    Rect inset(float dx, float dy) const { return {x + dx, y + dy, w - 2 * dx, h - 2 * dy}; }
    Rect centered(float cw, float ch) const { return {x + (w - cw) / 2, y + (h - ch) / 2, cw, ch}; }
};

enum class Icon { Previous, Play, Pause, Next, Stop, List, Repeat, RepeatOne, VolumeMute, VolumeLow, VolumeHigh,
                  Sliders, FullscreenEnter, FullscreenExit, RotateLeft, RotateRight, MirrorHorizontal, MirrorVertical,
                  Close, Minus, Plus, Search, ChevronRight, ChevronUpDown, Check, Bullet, ArrowDown, ArrowLeft,
                  PlaylistFile, Film, Music, Download, Folder, Trash, Warning,
                  Back10, Forward10, Menu, Subtitles, Maximize, Restore, Enlarge };
inline constexpr int kIconCount = static_cast<int>(Icon::Enlarge) + 1;

// Size and weight (400 to 600). The digits of the two times have one width.
enum class TextStyle { Body /*12, 400*/, Medium /*12, 500*/, BodyStrong /*12, 600*/, Small /*11, 400*/, SmallMedium /*11, 500*/, Heading /*11, 600*/,
                       Title /*12, 600*/, Name /*13, 600*/, Page /*15, 600*/, Time /*12, 500*/, TimeSmall /*11, 400*/, Large /*17, 600*/, Display /*22, 600*/ };
enum class Align { Left, Center, Right };

class Painter {
public:
    virtual ~Painter() = default;
    virtual void fill(Rect, Color) = 0;
    virtual void fillRounded(Rect, float radius, Color) = 0;
    virtual void gradient(Rect, float radius, Color top, Color bottom) = 0;
    virtual void strokeRounded(Rect, float radius, Color, float width = 1, bool dashed = false) = 0;
    virtual void line(Point a, Point b, Color, float width = 1) = 0;
    virtual void circle(Point center, float radius, Color) = 0;
    virtual void icon(Icon, Rect box, Color) = 0;                      // vector, centred, scaled to fit
    // One line, vertically centred, ellipsis when too wide.
    virtual void text(std::wstring_view, Rect, TextStyle, Color, Align = Align::Left) = 0;
    virtual void textWrapped(std::wstring_view, Rect, TextStyle, Color, Align = Align::Left) = 0;
    virtual void pushClip(Rect) = 0;
    virtual void popClip() = 0;
    virtual ID2D1DeviceContext* raw() = 0;
    virtual float scale() const = 0;                                   // px per DIP, for pixel snapping
};

float measureText(std::wstring_view, TextStyle);                       // width in DIPs
struct Wrapped { Size size; int lines = 0; };                          // as wide as its longest line
Wrapped measureWrapped(std::wstring_view, TextStyle, float width);     // as textWrapped breaks it

// Soft shadow under a floating box (HUD, panels, menus). Needs `blur` of free space around it and a quarter more below.
void drawShadow(Painter&, Rect box, float radius, float blur = 16, float opacity = 0.5f);
// Blue light under what is accent, drawn before it. Reaches at most `shadowReach` beyond the box.
inline constexpr float shadowReach = 16;
void drawAccentShadow(Painter&, Rect box, float radius);
void fillTopLight(Painter&, Rect box, float radius, Color);            // a line of light along the upper edge, round corners included

void drawGlows(Painter&, Size window);                                 // red, blue and brown behind the sidebar; theme::window comes first
void punchHole(Painter&, Rect, float radius);                          // makes our pixels transparent: what lies behind the window's own shows
void drawAppTile(Painter&, Rect);                                      // the program's sign, 26 as a rule

// Creates the shared D3D11, Direct2D, DirectWrite and DirectComposition devices. Safe to call again.
// Draws in software (WARP), on the graphics card where that fails. Windows rebuild themselves after device loss.
bool initGraphics();
void prepareFonts();                              // reads the font on a second thread. initGraphics() does so too; first thing in main() is earlier
void shutdownGraphics();

}  // namespace ui
