// Shared by the toolkit's own source files. Applications include gfx.h, window.h, widgets.h, menu.h and panel.h only.
#pragma once
#include <d3d11_1.h>
#include <dcomp.h>
#include <dxgi1_3.h>
#include <wrl/client.h>
#include "ui/glass.h"
#include "ui/menu.h"

namespace ui {

using Microsoft::WRL::ComPtr;

// Everything that dies with the graphics device. `generation` changes when it is rebuilt.
struct Devices {
    struct Gradient { Color top, bottom; ComPtr<ID2D1LinearGradientBrush> brush; };
    struct Pixel { Color color; ComPtr<IDXGISwapChain1> chain; };
    ComPtr<ID3D11Device> d3d;
    ComPtr<IDXGIDevice3> dxgi;
    ComPtr<IDXGIFactory2> factory;
    ComPtr<ID2D1Device> d2d;
    ComPtr<ID2D1DeviceContext> context;
    ComPtr<ID2D1SolidColorBrush> brush;
    std::vector<Gradient> gradients;
    std::vector<Pixel> pixels;
    unsigned generation = 0;
};
Devices* devices();                               // created on first use; nullptr when neither WARP nor the graphics card works
void rebuildDevices();                            // after device loss; every window repaints
void releaseUnusedMemory(bool anythingVisible);

ID2D1Factory1* direct2d();
IDWriteFactory* directWrite();
IDCompositionDesktopDevice* composition();        // one for all windows, so one Commit reaches them all
IDXGISwapChain1* onePixel(Color);                 // to be stretched: a plane of one colour, lives as long as the devices
ComPtr<IDCompositionGaussianBlurEffect> gaussianBlur();   // null where Windows cannot do it

// Changes of a composition tree wait until somebody commits them. While they are held, only the last release does.
void compositionChanged();
void commitComposition();
void holdCommits();
void releaseCommits();
struct HoldCommits {
    HoldCommits() { holdCommits(); }
    ~HoldCommits() { releaseCommits(); }
    HoldCommits(const HoldCommits&) = delete;
    HoldCommits& operator=(const HoldCommits&) = delete;
};
unsigned compositionCommits();                    // so many there were
void finishDrawing();                             // waits for it. A new swap chain is empty until then, and a Commit would show it like that
size_t bufferBytes();                             // so much memory the pixels of all windows and layers take

// Glass. The box that a layer or a popup lies on: shadow around it, tint (or the solid colour where nothing is blurred), edge.
void paintGlass(Painter&, Rect box, float shadow, bool blurred);
RECT glassBox(Rect box, float scale);             // px, as the painted box is snapped
bool glassBlurs();                                // what the conditions and forceGlass() say
void noteGlassMessage(UINT msg, WPARAM, LPARAM);  // reads the conditions again where the message calls for it
void watchEnergySaver(HWND);                      // Windows tells this window from now on
void unwatchEnergySaver(HWND);
void refreshGlass();                              // every window follows glassBlurs()
void pretendGlass(std::optional<GlassConditions>);   // tests only: conditions that this PC does not have

struct Font { ComPtr<IDWriteTextFormat> line, wrapped; float capHeight = 0; };
const Font& font(TextStyle);
ComPtr<IDWriteTextLayout> textLayout(std::wstring_view, TextStyle, bool wrap, Size box, Align);
void releaseFonts();

void drawIcon(ID2D1DeviceContext*, ID2D1Brush*, Icon, Rect box, float scale);
void releaseIcons();
void releaseDashes();

// Skips everything outside `area`, the part of the window that is being repainted.
class Canvas final : public Painter {
public:
    Canvas(Devices& devices, float scale, Rect area) : devices_(devices), context_(devices.context.Get()), scale_(scale), area_(area) {}
    void fill(Rect, Color) override;
    void fillRounded(Rect, float radius, Color) override;
    void gradient(Rect, float radius, Color top, Color bottom) override;
    void strokeRounded(Rect, float radius, Color, float width, bool dashed) override;
    void line(Point a, Point b, Color, float width) override;
    void circle(Point center, float radius, Color) override;
    void icon(Icon, Rect box, Color) override;
    void text(std::wstring_view, Rect, TextStyle, Color, Align) override;
    void textWrapped(std::wstring_view, Rect, TextStyle, Color, Align) override;
    void pushClip(Rect) override;
    void popClip() override;
    ID2D1DeviceContext* raw() override { return context_; }
    float scale() const override { return scale_; }
    Rect area() const { return area_; }
private:
    bool hidden(Rect r) const { return r.x > area_.right() || r.right() < area_.x || r.y > area_.bottom() || r.bottom() < area_.y; }
    ID2D1Brush* solid(Color);
    float snap(float v) const;
    D2D1_RECT_F snap(Rect) const;
    float hairline(float width) const;            // whole pixels, at least one, in DIPs
    Devices& devices_; ID2D1DeviceContext* context_; float scale_; Rect area_;
};

// One dark bubble for the whole program.
void showTooltip(const std::wstring& text, POINT anchor, bool above);   // above: centred on top of the anchor; else below the pointer
void hideTooltip();
bool tooltipVisible();
void releaseTooltip();

// Opens below `avoid`, or above it when there is no room.
MenuResult trackMenuBeside(HWND owner, RECT avoid, const std::vector<MenuItem>&, std::function<int(POINT)> neighbour, int minWidthPx);
void dismissMenus();
unsigned menusShown();                            // how many menus have run so far

float monitorScale(POINT);                        // px per DIP of the monitor at this point
void forceScale(float);                           // gallery only: overrides the monitor's scale; 0 = off
void repaintAllWindows();

}  // namespace ui
