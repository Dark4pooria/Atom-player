#pragma once
#include "ui/layer.h"
#include "ui/stage.h"

namespace ui {

struct Layer::Impl {
    Surface surface;
    Region dirty;                                 // px of the window; grows while the layer is hidden, too
    RECT box{}, area{};                           // px of the window: the glass and all pixels, as they were painted
    int fadeInMs = 0;
    bool inTree = false;
    ULONGLONG leavesAt = 0;                       // it fades out until then
};

struct Window::Impl {
    explicit Impl(Window& w) : self(w) {}
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);

    // Painting
    RECT toPx(Rect) const;                        // with room for glows and anti-aliased edges
    void invalidate(Rect, Layer*);                // DIPs; nullptr: the base
    void invalidateAll();
    bool outOfDate();
    bool exact();                                 // no buffer is larger than it has to be
    void layout();
    void render(UINT vsyncs);
    HRESULT paintBase(SIZE client, UINT vsyncs);
    void paintTree(Painter&, Rect clip, Widget& top);     // without the layers below `top`
    void setShown(bool);
    void setScale(float);
    void moved();
    SIZE clientPx() const;

    // Layers and glass (layer.cpp)
    const std::vector<Layer*>& layersNow();       // back to front; those that a hidden widget holds are left out
    std::vector<Layer*> layersToPaint();
    RECT areaOf(const Layer&) const;              // px of all its pixels, the shadow too; empty: nothing of it is to be seen
    HRESULT paintLayer(Layer&, UINT vsyncs);
    void showLayer(Layer&, int ms);
    void hideLayer(Layer&, int ms);
    void letLayersGo();                           // those that have faded out
    void awaitLeaving();                          // wakes up for the next one of them
    bool releaseLayers(Widget& holder);           // what it holds is hidden or removed; true when there was one
    void sync(bool changed = false);              // the tree gets what there is now; commits if something is different
    void tellPopups();
    Window* mainWindow() const;                   // whose pixels a popup's glass shows
    bool hasGlass() { return glassMargin > 0 || !layersNow().empty(); }          // a window without never asks for the conditions
    bool canBlur() const;
    void markGlass();
    void followGlass();                           // turns it solid or back
    Rect popupBox() const;

    // Mouse
    Point toDips(LPARAM px) const { return {GET_X(px) / scale, GET_Y(px) / scale}; }
    static int GET_X(LPARAM p) { return static_cast<short>(LOWORD(p)); }
    static int GET_Y(LPARAM p) { return static_cast<short>(HIWORD(p)); }
    MouseEvent mouseEvent(Point) const;
    Widget* widgetAt(Point) const;
    void setHot(Widget*);
    void mouseDown(MouseEvent);
    void mouseMove(Point);
    void mouseUp(MouseEvent);
    bool mouseWheel(WPARAM, LPARAM screen);
    void dropCapture();
    void forget(const Widget& branch);            // the branch is being removed
    void letGo(const Widget& branch);             // the branch is being hidden: a drag in it ends

    // Tooltip
    void updateTip(Widget*, Point);
    void cancelTip();
    void showTip();

    Window& self;
    Surface surface;                              // of the base
    Stage stage;
    float scale = 1, glassMargin = 0;
    bool activates = true, shown = false, sizing = false, rendering = false, layoutPending = true, tracking = false, buttonDown = false;
    bool overChildren = false, baseOn = true, blurred = false, layersStale = false;
    std::optional<bool> ground;                   // nothing: where something could shine through
    Region dirty;
    int batches = 0;                             // open ones
    std::vector<Layer*> layers;
    Widget *hot = nullptr, *captured = nullptr;
    std::wstring tip; bool bubble = false;
    std::vector<Widget*> timers;
    std::vector<std::unique_ptr<Widget>> graveyard; int depth = 0;   // removed widgets may still be on the call stack
};

inline constexpr Region kEverything{{{0, 0, 1 << 15, 1 << 15}}};
inline constexpr UINT_PTR kLeaveTimer = 0x7101;   // a layer has faded out
const std::vector<Window*>& allWindows();

}  // namespace ui
