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

void repaintAllWindows() {
    for (Window* w : g_windows) w->invalidate();
}

// ---- painting -------------------------------------------------------------------------------------------------

SIZE Window::Impl::clientPx() const {
    RECT r{};
    GetClientRect(self.hwnd_, &r);
    return {r.right, r.bottom};
}

void Window::Impl::invalidate(Rect r) {
    if (!self.hwnd_ || r.w <= 0 || r.h <= 0) return;
    constexpr float kBleed = 2;                   // glows and anti-aliased edges just outside the widget
    const RECT px{static_cast<LONG>(std::floor((r.x - kBleed) * scale)), static_cast<LONG>(std::floor((r.y - kBleed) * scale)),
                  static_cast<LONG>(std::ceil((r.right() + kBleed) * scale)), static_cast<LONG>(std::ceil((r.bottom() + kBleed) * scale))};
    UnionRect(&dirty, &dirty, &px);
    InvalidateRect(self.hwnd_, nullptr, FALSE);
}

void Window::Impl::invalidateAll() {
    if (!self.hwnd_) return;
    dirty = {0, 0, 1 << 15, 1 << 15};
    InvalidateRect(self.hwnd_, nullptr, FALSE);
}

void Window::Impl::layout() {
    layoutPending = false;
    const Size size = self.size();
    self.root_.setBounds({0, 0, size.w, size.h});
    self.onLayout(size);
    invalidateAll();
}

void Window::Impl::render(UINT vsyncs) {
    const SIZE client = clientPx();
    if (rendering || client.cx <= 0 || client.cy <= 0) return;
    if (layoutPending) layout();
    rendering = true;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const RECT area = std::exchange(dirty, {});
        const HRESULT hr = surface.draw(client, sizing, scale, area, vsyncs, [this](Painter& p, Rect clip) {
            self.onPaint(p, self.size());
            const auto paint = [&](auto& recurse, Widget& w) -> void {
                if (!w.visible_) return;
                const bool touched = intersects(w.bounds_, clip);
                if (touched) w.paint(p);
                for (auto& child : w.children_) recurse(recurse, *child);
                if (touched) w.paintOver(p);
            };
            paint(paint, self.root_);
        });
        if (SUCCEEDED(hr)) break;
        dirty = area;
        if (!deviceLost(hr)) break;
        rebuildDevices();
    }
    rendering = false;
}

void Window::Impl::setShown(bool now) {
    if (now == shown) return;
    shown = now;
    if (now) return;
    cancelTip();
    surface.releaseBuffers();
    invalidateAll();
    releaseUnusedMemory(std::any_of(g_windows.begin(), g_windows.end(), [](Window* w) { return w->impl_->shown; }));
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
    Impl& impl = *self->impl_;
    ++impl.depth;
    const std::optional<LRESULT> handled = self->onMessage(msg, w, l);
    const LRESULT result = handled ? *handled : impl.handle(msg, w, l);
    if (--impl.depth == 0) impl.graveyard.clear();
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        std::erase(g_windows, self);
        impl.setShown(false);
        impl.surface.release();
        impl.timers.clear();
        self->hwnd_ = nullptr;
    }
    return result;
}

LRESULT Window::Impl::handle(UINT msg, WPARAM w, LPARAM l) {
    const HWND hwnd = self.hwnd_;
    switch (msg) {
    case WM_PAINT:
        ValidateRect(hwnd, nullptr);              // first, so that paint() may ask for the next frame
        if (!IsRectEmpty(&dirty)) render(1);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SHOWWINDOW:
        if (w && !IsRectEmpty(&dirty)) render(0); // never appears empty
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
        layout();
        if (IsWindowVisible(hwnd)) {
            setShown(true);
            render(0);                            // at once, so that the picture follows the frame
        }
        return 0;
    case WM_ENTERSIZEMOVE:
        sizing = true;
        break;
    case WM_EXITSIZEMOVE:
        sizing = false;
        if (shown && !surface.exactFor(clientPx())) {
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
    KillTimer(self.hwnd_, kTipTimer);                         // `tip` stays, so a click silences this tooltip
    hideTooltip();
    buttonDown = true;
    const unsigned menus = menusShown();
    for (Widget* w = hot; w; w = w->parent_) {
        if (!w->enabled_) return;
        if (!w->onMouseDown(e)) continue;
        // The handler may have run a menu, which saw the release, or removed the widget.
        if (e.left && buttonDown && menus == menusShown() && w->window() == &self) {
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
    impl_->surface.release();
    impl_->activates = p.activates;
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
    impl_->surface.attach(hwnd, p.transparent);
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
    if (impl_->layoutPending || !IsRectEmpty(&impl_->dirty)) impl_->render(0);
}

void Window::fadeTo(float opacity, int ms) {
    if (hwnd_) impl_->surface.fade(opacity, ms);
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
