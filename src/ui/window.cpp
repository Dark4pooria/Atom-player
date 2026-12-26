#include <algorithm>
#include <cmath>
#include "ui/window_impl.h"
#include <imm.h>
#include <shellscalingapi.h>
#pragma comment(lib, "shcore.lib")

namespace ui {
namespace {

constexpr wchar_t kClassName[] = L"AtomPlayer.Ui";
constexpr UINT_PTR kTipTimer = 0x7100;
constexpr int kTipDelayMs = 500;

std::vector<Window*> g_windows;
float g_forcedScale = 0;

ATOM windowClass(WNDPROC proc) {
    static const ATOM atom = [proc] {
        WNDCLASSEXW wc{sizeof wc};
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        return RegisterClassExW(&wc);
    }();
    return atom;
}

bool isOurs(HWND hwnd) {
    return GetWindowThreadProcessId(hwnd, nullptr) == GetCurrentThreadId() &&
           GetClassLongPtrW(hwnd, GCW_ATOM) == windowClass(nullptr);
}

bool intersects(const Rect& a, const Rect& b) { return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom(); }

bool deviceLost(HRESULT hr) {
    return hr == D2DERR_RECREATE_TARGET || hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET ||
           hr == DXGI_ERROR_DEVICE_HUNG || hr == DXGI_ERROR_DRIVER_INTERNAL_ERROR;
}

}  // namespace

void forceScale(float scale) { g_forcedScale = scale; }

float monitorScale(POINT at) {
    if (g_forcedScale > 0) return g_forcedScale;
    UINT x = 96, y = 96;
    if (FAILED(GetDpiForMonitor(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI, &x, &y))) x = GetDpiForSystem();
    return x / 96.0f;
}

const std::vector<Window*>& allWindows() { return g_windows; }

void repaintAllWindows() {
    for (Window* w : g_windows) w->invalidate();
}

// ---- painting -------------------------------------------------------------------------------------------------

SIZE Window::Impl::clientPx() const {
    RECT r{};
    GetClientRect(self.hwnd_, &r);
    return {r.right, r.bottom};
}

RECT Window::Impl::toPx(Rect r) const {
    constexpr float kBleed = 2;
    return {static_cast<LONG>(std::floor((r.x - kBleed) * scale)), static_cast<LONG>(std::floor((r.y - kBleed) * scale)),
            static_cast<LONG>(std::ceil((r.right() + kBleed) * scale)), static_cast<LONG>(std::ceil((r.bottom() + kBleed) * scale))};
}

void Window::Impl::invalidate(Rect r, Layer* layer) {
    if (!self.hwnd_ || r.w <= 0 || r.h <= 0) return;
    (layer ? layer->impl_->dirty : dirty).add(toPx(r));
    if (layer ? layer->visible_ : baseOn) InvalidateRect(self.hwnd_, nullptr, FALSE);
}

void Window::Impl::invalidateAll() {
    if (!self.hwnd_) return;
    dirty = kEverything;
    for (Layer* layer : layersNow()) layer->impl_->dirty = kEverything;
    InvalidateRect(self.hwnd_, nullptr, FALSE);
}

bool Window::Impl::outOfDate() {
    return (baseOn && !dirty.empty()) || !layersToPaint().empty();
}

bool Window::Impl::exact() {
    const SIZE client = clientPx();
    const auto& all = layersNow();
    return (!surface.chain() || surface.exactFor({0, 0, client.cx, client.cy})) &&
           std::all_of(all.begin(), all.end(), [](const Layer* l) { return !l->impl_->surface.chain() || l->impl_->surface.exactFor(l->impl_->area); });
}

void Window::Impl::layout() {
    layoutPending = false;
    const Size size = self.size();
    self.root_.setBounds({0, 0, size.w, size.h});
    self.onLayout(size);
    invalidateAll();
}

void Window::Impl::paintTree(Painter& p, Rect clip, Widget& top) {
    const auto paint = [&](auto& recurse, Widget& w) -> void {
        if (!w.visible_ || (w.asLayer() && &w != &top)) return;
        const bool touched = intersects(w.bounds_, clip);
        if (touched || &w == &top) w.paint(p);    // a layer has its shadow outside its bounds
        for (auto& child : w.children_) recurse(recurse, *child);
        if (touched) w.paintOver(p);
    };
    paint(paint, top);
}

HRESULT Window::Impl::paintBase(SIZE client, UINT vsyncs) {
    if (!baseOn || (surface.chain() && dirty.empty())) return S_OK;
    const Region part = std::exchange(dirty, {});
    const HRESULT hr = surface.draw({0, 0, client.cx, client.cy}, sizing, scale, part, vsyncs, [this](Painter& p, Rect clip) {
        if (glassMargin > 0) paintGlass(p, popupBox(), glassMargin, blurred);
        self.onPaint(p, self.size());
        paintTree(p, clip, self.root_);
    });
    if (FAILED(hr)) dirty = part;
    return hr;
}

void Window::Impl::render(UINT vsyncs) {
    const SIZE client = clientPx();
    if (rendering || client.cx <= 0 || client.cy <= 0) return;
    if (layoutPending) layout();
    if (hasGlass() && canBlur() != blurred) {
        blurred = !blurred;
        markGlass();
    }
    rendering = true;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const std::vector<Layer*> waiting = layersToPaint();
        HRESULT hr = paintBase(client, waiting.empty() ? vsyncs : 0);          // only the last one waits for the screen
        for (Layer* layer : waiting)
            if (SUCCEEDED(hr)) hr = paintLayer(*layer, layer == waiting.back() ? vsyncs : 0);
        if (SUCCEEDED(hr) || !deviceLost(hr)) break;
        rebuildDevices();
    }
    rendering = false;
    sync();
}

void Window::Impl::setShown(bool now) {
    if (now == shown) return;
    shown = now;
    if (now) return tellPopups();
    cancelTip();
    surface.releaseBuffers();
    releaseLayers(self.root_);
    invalidateAll();
    sync();
    tellPopups();
    releaseUnusedMemory(std::any_of(g_windows.begin(), g_windows.end(), [](Window* w) { return w->impl_->shown; }));
}

// The glass of a popup stays where it is while the main window's pixels move below it.
void Window::Impl::moved() {
    if (glassMargin <= 0) return tellPopups();
    followGlass();
    sync();
}

void Window::Impl::setScale(float s) {
    if (s == scale) return;
    scale = s;
    self.onDpiChanged();
    layoutPending = true;
    invalidateAll();
}

// ---- messages --------------------------------------------------------------------------------------------------

LRESULT CALLBACK Window::Impl::proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCCREATE) {
        auto* created = static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        created->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
    }
    auto* self = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, w, l);
    if (msg == WM_ACTIVATEAPP && !w) {            // another program came to the front
        dismissMenus();
        hideTooltip();
    }
    noteGlassMessage(msg, w, l);
    Impl& impl = *self->impl_;
    ++impl.depth;
    const std::optional<LRESULT> handled = self->onMessage(msg, w, l);
    const LRESULT result = handled ? *handled : impl.handle(msg, w, l);
    if (--impl.depth == 0) impl.graveyard.clear();
    if (msg == WM_WINDOWPOSCHANGED) impl.moved();
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        unwatchEnergySaver(hwnd);
        std::erase(g_windows, self);
        impl.setShown(false);
        self->hwnd_ = nullptr;
        impl.surface.releaseBuffers();
        impl.releaseLayers(self->root_);
        impl.stage.release();
        commitComposition();
        impl.timers.clear();
    }
    return result;
}

LRESULT Window::Impl::handle(UINT msg, WPARAM w, LPARAM l) {
    const HWND hwnd = self.hwnd_;
    switch (msg) {
    case WM_PAINT:
        ValidateRect(hwnd, nullptr);              // first, so that paint() may ask for the next frame
        if (outOfDate()) render(1);
        else sync();                              // after device loss the ground is a new one
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SHOWWINDOW:
        if (w && outOfDate()) render(0);          // never appears empty
        break;
    case WM_WINDOWPOSCHANGED: {
        const UINT flags = reinterpret_cast<const WINDOWPOS*>(l)->flags;
        if (flags & (SWP_SHOWWINDOW | SWP_HIDEWINDOW)) setShown((flags & SWP_SHOWWINDOW) && !IsIconic(hwnd));
        break;                                    // the default handling sends WM_SIZE
    }
    case WM_SIZE:
        if (w == SIZE_MINIMIZED) {
            setShown(false);
            return 0;
        }
        {
            const HoldCommits together;           // everything moves in one frame
            layout();
            if (IsWindowVisible(hwnd)) {
                setShown(true);
                render(0);                        // at once, so that the picture follows the frame
            }
        }
        return 0;
    case WM_ENTERSIZEMOVE:
        sizing = true;
        break;
    case WM_EXITSIZEMOVE:
        sizing = false;
        if (shown && !exact()) {
            invalidateAll();
            render(0);
        }
        break;
    case WM_DPICHANGED: {
        const RECT& r = *reinterpret_cast<RECT*>(l);
        setScale(g_forcedScale > 0 ? g_forcedScale : LOWORD(w) / 96.0f);
        SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_MOUSEACTIVATE:
        if (!activates) return MA_NOACTIVATE;
        break;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT && reinterpret_cast<HWND>(w) == hwnd) {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(hwnd, &p);
            const Point at{p.x / scale, p.y / scale};
            const Widget* over = captured ? captured : widgetAt(at);
            const HCURSOR cursor = over && over->enabled_ ? over->cursorAt(at) : nullptr;
            SetCursor(cursor ? cursor : LoadCursorW(nullptr, IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE:
        if (!tracking) {
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd, 0};
            tracking = TrackMouseEvent(&t) != FALSE;
        }
        mouseMove(toDips(l));
        return 0;
    case WM_MOUSELEAVE:
        tracking = false;
        setHot(nullptr);
        if (!captured) cancelTip();
        return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: {
        MouseEvent e = mouseEvent(toDips(l));
        e.left = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK;
        e.right = msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK;
        e.middle = msg == WM_MBUTTONDOWN || msg == WM_MBUTTONDBLCLK;
        e.clicks = msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDBLCLK || msg == WM_MBUTTONDBLCLK ? 2 : 1;
        mouseDown(e);
        return 0;
    }
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP: {
        MouseEvent e = mouseEvent(toDips(l));
        e.left = msg == WM_LBUTTONUP;
        e.right = msg == WM_RBUTTONUP;
        e.middle = msg == WM_MBUTTONUP;
        mouseUp(e);
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (mouseWheel(w, l)) return 0;
        break;
    case WM_CAPTURECHANGED:
        if (reinterpret_cast<HWND>(l) != hwnd) dropCapture();
        return 0;
    case WM_CANCELMODE:
        dismissMenus();
        break;
    case WM_TIMER:
        if (w == kTipTimer) {
            KillTimer(hwnd, kTipTimer);
            showTip();
            return 0;
        }
        if (w == kLeaveTimer) {
            letLayersGo();
            return 0;
        }
        if (const auto it = std::find(timers.begin(), timers.end(), reinterpret_cast<Widget*>(w)); it != timers.end()) {
            (*it)->onTimer();
            return 0;
        }
        break;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}

// ---- mouse -----------------------------------------------------------------------------------------------------

MouseEvent Window::Impl::mouseEvent(Point pos) const {
    MouseEvent e;
    e.pos = pos;
    e.ctrl = GetKeyState(VK_CONTROL) < 0;
    e.shift = GetKeyState(VK_SHIFT) < 0;
    e.alt = GetKeyState(VK_MENU) < 0;
    return e;
}

Widget* Window::Impl::widgetAt(Point p) const {
    const auto find = [p](auto& recurse, Widget& w) -> Widget* {
        if (!w.visible_ || !w.hitTest(p)) return nullptr;
        for (auto it = w.children_.rbegin(); it != w.children_.rend(); ++it)
            if (Widget* hit = recurse(recurse, **it)) return hit;
        return &w;
    };
    return find(find, self.root_);
}

void Window::Impl::setHot(Widget* w) {
    if (w == hot) return;
    if (Widget* old = std::exchange(hot, w)) {
        old->hovered_ = false;
        old->onMouseLeave();
    }
    if (hot) {
        hot->hovered_ = true;
        hot->onMouseEnter();
    }
}

void Window::Impl::mouseMove(Point pos) {
    Widget* over = widgetAt(pos);
    if (captured && over != captured) over = nullptr;         // only the pressed widget reacts until release
    setHot(over);
    Widget* target = captured ? captured : hot;
    if (target && target->enabled_) target->onMouseMove(mouseEvent(pos));
    updateTip(captured ? captured : hot, pos);
}

void Window::Impl::mouseDown(MouseEvent e) {
    setHot(widgetAt(e.pos));
    self.silenceTooltip();
    buttonDown = true;
    const unsigned menus = menusShown();
    for (Widget* w = hot; w; w = w->parent_) {
        if (!w->enabled_) return;
        if (!w->onMouseDown(e)) continue;
        // The handler may have run a menu, which saw the release, or removed the widget.
        if (e.left && buttonDown && menus == menusShown() && w->window() == &self) {
            if (!w->enabled_) return w->onCaptureLost();      // by its own press, so the release will not reach it
            captured = w;
            SetCapture(self.hwnd_);
            if (w->bubbleAt(e.pos)) updateTip(w, e.pos);
        }
        return;
    }
}

void Window::Impl::mouseUp(MouseEvent e) {
    buttonDown = false;
    Widget* target = hot;
    if (e.left && captured) {
        target = std::exchange(captured, nullptr);
        ReleaseCapture();
    }
    if (target && target->enabled_) target->onMouseUp(e);
    if (!captured && self.hwnd_) {
        setHot(widgetAt(e.pos));
        if (bubble) updateTip(hot, e.pos);
    }
}

bool Window::Impl::mouseWheel(WPARAM w, LPARAM l) {
    POINT p{GET_X(l), GET_Y(l)};
    const HWND under = GetAncestor(WindowFromPoint(p), GA_ROOT);
    if (under && under != GetAncestor(self.hwnd_, GA_ROOT) && isOurs(under)) {
        SendMessageW(under, WM_MOUSEWHEEL, w, l);
        return true;
    }
    ScreenToClient(self.hwnd_, &p);
    MouseEvent e = mouseEvent({p.x / scale, p.y / scale});
    e.wheel = static_cast<float>(GET_WHEEL_DELTA_WPARAM(w)) / WHEEL_DELTA;
    for (Widget* t = widgetAt(e.pos); t; t = t->parent_)
        if (t->enabled_ && t->onWheel(e)) return true;
    return false;
}

void Window::Impl::dropCapture() {
    if (Widget* w = std::exchange(captured, nullptr)) {
        w->onCaptureLost();
        if (bubble) cancelTip();
    }
}

void Window::Impl::forget(const Widget& branch) {
    const auto leaving = [&branch](const Widget* w) {
        while (w && w->parent_ != &branch) w = w->parent_;
        return w != nullptr;
    };
    if (leaving(hot)) {
        hot = nullptr;
        cancelTip();
    }
    if (leaving(captured)) {
        captured = nullptr;
        ReleaseCapture();
    }
    std::erase_if(timers, [&](Widget* w) {
        if (!leaving(w)) return false;
        KillTimer(self.hwnd_, reinterpret_cast<UINT_PTR>(w));
        return true;
    });
}

void Window::Impl::letGo(const Widget& branch) {
    const auto within = [&branch](const Widget* w) {
        while (w && w != &branch) w = w->parent_;
        return w != nullptr;
    };
    if (within(captured)) {
        dropCapture();
        ReleaseCapture();
    }
    if (within(hot)) {
        cancelTip();
        setHot(nullptr);
    }
}

// ---- tooltip ---------------------------------------------------------------------------------------------------

void Window::Impl::updateTip(Widget* w, Point pos) {
    std::wstring text = w ? w->tooltipAt(pos) : std::wstring();
    if (text.empty()) return cancelTip();
    if (const auto anchor = w->bubbleAt(pos)) {
        KillTimer(self.hwnd_, kTipTimer);
        bubble = true;
        tip = std::move(text);
        const RECT at = self.toScreen({anchor->x, anchor->y, 0, 0});
        showTooltip(tip, {at.left, at.top}, true);
        return;
    }
    if (bubble) cancelTip();
    if (text == tip) return;                                  // waiting, visible, or silenced by a click
    tip = std::move(text);
    if (tooltipVisible()) showTip();                          // moving along a row of buttons
    else SetTimer(self.hwnd_, kTipTimer, kTipDelayMs, nullptr);
}

void Window::Impl::showTip() {
    POINT pointer;
    GetCursorPos(&pointer);
    if (!tip.empty()) showTooltip(tip, pointer, false);
}

void Window::silenceTooltip() {
    KillTimer(hwnd_, kTipTimer);                              // `tip` stays: it does not come again for the same text
    hideTooltip();
}

void Window::Impl::cancelTip() {
    if (tip.empty()) return;
    tip.clear();
    bubble = false;
    KillTimer(self.hwnd_, kTipTimer);
    hideTooltip();
}

// ---- Window ----------------------------------------------------------------------------------------------------

Window::Window() : impl_(std::make_unique<Impl>(*this)) { root_.window_ = this; }
Window::~Window() { destroy(); }

bool Window::create(const Params& p) {
    if (hwnd_ || !initGraphics()) return false;
    impl_->activates = p.activates;
    impl_->overChildren = p.overChildren;
    impl_->glassMargin = p.glassMargin;
    impl_->scale = monitorScale({(p.bounds.left + p.bounds.right) / 2, (p.bounds.top + p.bounds.bottom) / 2});
    impl_->layoutPending = true;
    g_windows.push_back(this);
    const DWORD exStyle = p.exStyle | WS_EX_NOREDIRECTIONBITMAP | (p.activates ? 0 : WS_EX_NOACTIVATE);
    const HWND hwnd = CreateWindowExW(exStyle, MAKEINTATOM(windowClass(&Impl::proc)), p.title.c_str(), p.style & ~WS_VISIBLE,
                                      p.bounds.left, p.bounds.top, p.bounds.right - p.bounds.left, p.bounds.bottom - p.bounds.top,
                                      p.owner, nullptr, GetModuleHandleW(nullptr), this);
    if (!hwnd) {
        std::erase(g_windows, this);
        return false;
    }
    impl_->surface.setTransparent(p.transparent || p.glassMargin > 0);
    impl_->stage.attach(hwnd, p.overChildren);
    if (!p.owner) watchEnergySaver(hwnd);
    ImmAssociateContextEx(hwnd, nullptr, 0);      // letters are commands; a search field switches input methods on for itself
    if (p.icon) {
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(p.icon));
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(p.icon));
    }
    if (g_forcedScale <= 0) impl_->setScale(GetDpiForWindow(hwnd) / 96.0f);
    impl_->invalidateAll();
    if (p.style & WS_VISIBLE) ShowWindow(hwnd, p.activates ? SW_SHOW : SW_SHOWNOACTIVATE);
    return true;
}

void Window::destroy() {
    if (hwnd_) DestroyWindow(hwnd_);
}

float Window::scale() const { return impl_->scale; }

Size Window::size() const {
    const SIZE px = hwnd_ ? impl_->clientPx() : SIZE{};
    return {px.cx / impl_->scale, px.cy / impl_->scale};
}

void Window::invalidate() { impl_->invalidateAll(); }

void Window::paintNow() {
    if (!hwnd_) return;
    ValidateRect(hwnd_, nullptr);
    if (impl_->layoutPending || impl_->outOfDate()) impl_->render(0);
}

void Window::fadeTo(float opacity, int ms) {
    if (hwnd_ && impl_->stage.fade(opacity, ms)) commitComposition();
}

void Window::showBase(bool on) {
    if (on == impl_->baseOn) return;
    impl_->baseOn = on;
    impl_->dirty = kEverything;
    if (!on) impl_->surface.releaseBuffers();
    if (!on) impl_->sync();
    else if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);    // it comes when it is painted
}

void Window::setPicture(IDXGISwapChain* chain, RECT px, SIZE frame) {
    const bool fills = frame.cx > 0 && frame.cy > 0;
    setPicture(chain, px, Fit{fills ? static_cast<float>(px.right - px.left) / frame.cx : 1, fills ? static_cast<float>(px.bottom - px.top) / frame.cy : 1,
                              static_cast<float>(px.left), static_cast<float>(px.top)});
}

void Window::setPicture(IDXGISwapChain* chain, RECT px, const Fit& fit) {
    if (impl_->stage.setPicture(chain, px, fit)) impl_->sync(true);
}

void Window::setGround(bool on) {
    impl_->ground = on;
    impl_->followGlass();
    impl_->sync(true);
}

Window::Batch::Batch(Window& window) : window_(window) {
    holdCommits();
    ++window.impl_->batches;
}

Window::Batch::~Batch() {
    Impl& w = *window_.impl_;
    if (--w.batches == 0) {
        const bool baseComes = w.shown && w.baseOn && !w.surface.chain();
        window_.paintNow();
        if (baseComes) finishDrawing();
    }
    releaseCommits();
}

void Window::releaseCapture() {
    impl_->dropCapture();
    if (GetCapture() == hwnd_) ReleaseCapture();
}

RECT Window::toScreen(Rect r) const {
    POINT origin{};
    ClientToScreen(hwnd_, &origin);
    const auto px = [this](float v) { return static_cast<LONG>(std::lround(v * impl_->scale)); };
    return {origin.x + px(r.x), origin.y + px(r.y), origin.x + px(r.right()), origin.y + px(r.bottom())};
}

}  // namespace ui
