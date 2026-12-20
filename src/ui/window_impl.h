#pragma once
#include "ui/surface.h"

namespace ui {

struct Window::Impl {
    explicit Impl(Window& w) : self(w) {}
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);

    // Painting
    void invalidate(Rect);                        // DIPs
    void invalidateAll();
    void layout();
    void render(UINT vsyncs);
    void setShown(bool);
    void setScale(float);
    SIZE clientPx() const;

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

    // Tooltip
    void updateTip(Widget*, Point);
    void cancelTip();
    void showTip();

    Window& self;
    Surface surface;
    float scale = 1;
    bool activates = true, shown = false, sizing = false, rendering = false, layoutPending = true, tracking = false, buttonDown = false;
    RECT dirty{};
    Widget *hot = nullptr, *captured = nullptr;
    std::wstring tip; bool bubble = false;
    std::vector<Widget*> timers;
    std::vector<std::unique_ptr<Widget>> graveyard; int depth = 0;   // removed widgets may still be on the call stack
};

}  // namespace ui
