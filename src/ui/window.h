// Top-level and popup windows drawn with Direct2D into a DirectComposition swap chain, plus the widget tree.
// Nothing repaints unless something called invalidate().
#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "ui/gfx.h"

struct IDXGISwapChain;

namespace ui {

class Layer;
class Window;

struct MouseEvent {
    Point pos;                       // window DIPs
    bool left = false, right = false, middle = false;   // button this event is about
    bool ctrl = false, shift = false, alt = false;
    int clicks = 1;                  // 2 = double click
    float wheel = 0;                 // notches, positive = up
};

// How a picture lies in the window: its pixels scaled, then moved.
struct Fit {
    float sx = 1, sy = 1, x = 0, y = 0;
    Fit then(const Fit& o) const { return {sx * o.sx, sy * o.sy, x * o.sx + o.x, y * o.sy + o.y}; }
    Fit back() const { return {1 / sx, 1 / sy, -x / sx, -y / sy}; }
    bool operator==(const Fit&) const = default;
};

class Widget {
public:
    virtual ~Widget() = default;
    Widget() = default;
    Widget(const Widget&) = delete;
    Widget& operator=(const Widget&) = delete;

    Rect bounds() const { return bounds_; }
    virtual void setBounds(Rect);                // window DIPs; calls layout()
    bool visible() const { return visible_; }
    void setVisible(bool);
    bool enabled() const { return enabled_; }
    virtual void setEnabled(bool);               // false: a press that is under way ends with onCaptureLost()
    void setTooltip(std::wstring t) { tooltip_ = std::move(t); }
    virtual std::wstring tooltipAt(Point) const { return tooltip_; }

    template <class T, class... A> T* emplace(A&&... args) {
        auto p = std::make_unique<T>(std::forward<A>(args)...);
        T* raw = p.get();
        adopt(std::move(p));
        return raw;
    }
    void adopt(std::unique_ptr<Widget>);
    void removeAllChildren();

    Window* window() const;
    void invalidate() { invalidate(bounds_); }
    void invalidate(Rect);                       // window DIPs: a part of the widget, or more than it when it has a shadow
    virtual Layer* asLayer() { return nullptr; }

    virtual void layout() {}
    virtual void paint(Painter&) {}              // own content; children are painted after it
    virtual void paintOver(Painter&) {}          // after the children
    virtual bool hitTest(Point p) const { return bounds_.contains(p); }
    // Return true when handled. A handled left press captures the mouse until release.
    virtual bool onMouseDown(const MouseEvent&) { return false; }
    virtual void onMouseMove(const MouseEvent&) {}
    virtual void onMouseUp(const MouseEvent&) {}
    virtual void onMouseEnter() {}
    virtual void onMouseLeave() {}
    virtual bool onWheel(const MouseEvent&) { return false; }
    virtual void onCaptureLost() {}
    virtual HCURSOR cursorAt(Point) const { return nullptr; }   // nullptr = arrow
    // A point: the tooltip is a bubble shown at once, centred above it. Nothing: normal tooltip after a delay.
    virtual std::optional<Point> bubbleAt(Point) const { return std::nullopt; }
    virtual void onTimer() {}

protected:
    void invalidateBranch();                     // with everything in it, however far that reaches
    bool hovered() const { return hovered_; }
    void startTimer(int ms);                     // one per widget, repeats onTimer(); only while something really moves
    void stopTimer();
    friend class Window;
    Rect bounds_{};
    bool visible_ = true, enabled_ = true, hovered_ = false;
    std::wstring tooltip_;
    Widget* parent_ = nullptr;
    Window* window_ = nullptr;                   // set on the root only
    std::vector<std::unique_ptr<Widget>> children_;
};

class Window {
public:
    struct Params {
        std::wstring title;
        DWORD style = WS_POPUP;
        DWORD exStyle = 0;                       // WS_EX_NOREDIRECTIONBITMAP is added
        HWND owner = nullptr;
        RECT bounds{};                           // physical px
        bool transparent = false;                // per-pixel alpha (HUD, panels, menus)
        bool overChildren = false;               // our pixels lie above child windows. Holes in them also need `transparent`
        // A popup whose box, this far inside, lies on glass: the blurred pixels of the window that owns it in the end. The window
        // paints shadow, glass and edge of the box itself, before onPaint(). Always transparent.
        float glassMargin = 0;
        bool activates = true;                   // false: WS_EX_NOACTIVATE behaviour
        HICON icon = nullptr;
    };
    Window();
    virtual ~Window();
    bool create(const Params&);
    void destroy();

    HWND hwnd() const { return hwnd_; }
    float scale() const;                         // px per DIP, follows the monitor
    Size size() const;                           // client size, DIPs
    Widget& root() { return root_; }
    void invalidate();                           // coalesced into one paint
    void paintNow();                             // for live resizing and the first frame before ShowWindow
    void fadeTo(float opacity, int ms);          // compositor animation, no repaint

    // What lies below the layers (see stage.h). Each call reaches the screen at once, also in the glass of every popup.
    void showBase(bool);                         // false: the window's own pixels go and give their buffers back, only the layers stay
    // Null or no room: none. It is cut to its place. `frame`: the size of what the chain shows now, if that is to fill the place.
    void setPicture(IDXGISwapChain*, RECT px, SIZE frame = {});
    void setPicture(IDXGISwapChain*, RECT px, const Fit&);
    void setGround(bool);                        // black below everything. false while a child window shows the picture: then glass is solid
    // Changes that reach the screen as one: when the outermost ends, the window is painted and everything is committed.
    class Batch {
    public:
        explicit Batch(Window&);
        ~Batch();
        Batch(const Batch&) = delete;
        Batch& operator=(const Batch&) = delete;
    private:
        Window& window_;
    };
    void releaseCapture();
    void silenceTooltip();                       // until the pointer is on something else
    RECT toScreen(Rect) const;                   // DIPs -> screen px

protected:
    virtual void onLayout(Size) {}               // root() already fills the client area
    virtual void onPaint(Painter&, Size) {}      // background, before the widgets
    virtual void onDpiChanged() {}
    // Runs before the default handling. Return a value to stop there.
    virtual std::optional<LRESULT> onMessage(UINT, WPARAM, LPARAM) { return std::nullopt; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    HWND hwnd_ = nullptr;
    Widget root_;
    friend class Widget;
    friend class Layer;
    friend void refreshGlass();
};

}  // namespace ui
