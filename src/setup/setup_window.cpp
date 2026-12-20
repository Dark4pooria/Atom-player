#include "setup/setup_window.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <cmath>
#include "setup/files.h"
#include "setup/resource.h"

namespace atom::setup {

using namespace ui;

namespace {

constexpr UINT kWorkerMessage = WM_APP + 1;
constexpr float kMargin = 40, kFooter = 44, kButtonHeight = 24, kButtonGap = 10, kButtonMargin = 14;
constexpr float kIcon = 112, kHeadline = 30, kMessage = 58, kProgress = 8, kRingGap = 4;

constexpr Color kBodyTop = rgb(0x2E2E2E), kBodyBottom = rgb(0x1C1C1C);

HICON programIcon(int pixels) {
    HICON icon = nullptr;
    LoadIconWithScaleDown(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP), pixels, pixels, &icon);
    return icon;
}

RECT workAreaWithPointer() {
    POINT pointer{};
    GetCursorPos(&pointer);
    MONITORINFO monitor{sizeof monitor};
    GetMonitorInfoW(MonitorFromPoint(pointer, MONITOR_DEFAULTTOPRIMARY), &monitor);
    return monitor.rcWork;
}

}  // namespace

// ---- opening ---------------------------------------------------------------------------------------------------

bool SetupWindow::open(int show) {
    const RECT area = workAreaWithPointer();
    const POINT middle{(area.left + area.right) / 2, (area.top + area.bottom) / 2};
    if (!create({.title = title_, .style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, .bounds = {middle.x, middle.y, middle.x + 1, middle.y + 1}})) return false;
    const int w = std::lround(size_.w * scale()), h = std::lround(size_.h * scale());
    SetWindowPos(hwnd(), nullptr, middle.x - w / 2, middle.y - h / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    dressFrame();
    build();
    begin();
    paintNow();
    ShowWindow(hwnd(), show);
    if (GetActiveWindow() == hwnd()) SetForegroundWindow(hwnd());
    return true;
}

void SetupWindow::run() {
    for (MSG message; hwnd() && GetMessageW(&message, nullptr, 0, 0) > 0;) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

void SetupWindow::dressFrame() {
    const BOOL dark = TRUE;
    const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;      // Windows 10 knows neither this nor the colour and keeps square corners
    const COLORREF edge = RGB(0x4A, 0x4A, 0x4A);
    DwmSetWindowAttribute(hwnd(), DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
    DwmSetWindowAttribute(hwnd(), DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof corners);
    DwmSetWindowAttribute(hwnd(), DWMWA_BORDER_COLOR, &edge, sizeof edge);
    const UINT dpi = GetDpiForWindow(hwnd());
    SendMessageW(hwnd(), WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(programIcon(GetSystemMetricsForDpi(SM_CXICON, dpi))));
    SendMessageW(hwnd(), WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(programIcon(GetSystemMetricsForDpi(SM_CXSMICON, dpi))));
}

void SetupWindow::build() {
    titleButtons_ = root().emplace<TitleButtons>();
    titleButtons_->onClose = [this] { close(); };
    titleButtons_->onMinimize = [this] { ShowWindow(hwnd(), SW_MINIMIZE); };
    icon_ = root().emplace<AppIcon>();
    headline_ = root().emplace<Label>(L"", TextStyle::Display, theme::glyphOn, Align::Center);
    message_ = root().emplace<Label>(L"", TextStyle::Body, theme::textSecondary, Align::Center);
    message_->wrap = true;
    progress_ = root().emplace<SmoothProgress>();
    status_ = root().emplace<Label>(L"", TextStyle::Body, theme::textSecondary, Align::Center);
    addOptions();
    secondary_ = root().emplace<PushButton>(L"");
    primary_ = root().emplace<PushButton>(L"");
    primary_->isDefault = true;
    for (PushButton* button : {secondary_, primary_}) addStop(button, [button] { if (button->onClick) button->onClick(); });
    ring_ = root().emplace<FocusRing>();
    ring_->setVisible(false);
}

// ---- pages -----------------------------------------------------------------------------------------------------

void SetupWindow::show(Page page, std::wstring headline, std::wstring message, Action primary, Action secondary) {
    page_ = page;
    SetWindowTextW(hwnd(), (title_ + L" \u2013 " + headline).c_str());     // tells the taskbar and screen readers
    headline_->setText(std::move(headline));
    message_->setText(std::move(message));
    progress_->setVisible(page == Page::Progress);
    status_->setVisible(page == Page::Progress);
    showOptions(page == Page::Options);
    setAction(*primary_, std::move(primary));
    setAction(*secondary_, std::move(secondary));
    onLayout(size());
    focus(primary_->visible() ? primary_ : secondary_, keyboard_ && page != Page::Progress);
}

void SetupWindow::setAction(PushButton& button, Action action) {
    button.setVisible(!action.text.empty());
    button.setEnabled(true);
    button.setText(std::move(action.text));
    button.onClick = std::move(action.press);
}

void SetupWindow::enablePrimary(bool enabled) { primary_->setEnabled(enabled); }

void SetupWindow::onLayout(Size size) {
    if (!ring_) return;
    const float width = size.w - 2 * kMargin, footer = size.h - kFooter;
    titleButtons_->setBounds({0, 0, TitleButtons::kWidth, theme::titleBarHeight});

    // Without options there is room to spare: the rest moves to the middle.
    const float used = kIcon + kHeadline + kMessage + (page_ == Page::Progress ? 26.0f : 0.0f);
    const float top = page_ == Page::Options ? theme::titleBarHeight + 10 : theme::titleBarHeight + (footer - theme::titleBarHeight - used) / 2;
    icon_->setBounds(Rect{(size.w - kIcon) / 2, top, kIcon, kIcon}.inset(-AppIcon::kShadow, -AppIcon::kShadow));
    headline_->setBounds({kMargin, top + kIcon + 4, width, kHeadline});
    message_->setBounds({kMargin, headline_->bounds().bottom() + 2, width, kMessage});
    const float below = message_->bounds().bottom();
    progress_->setBounds({kMargin + 60, below - 14, width - 120, kProgress});
    status_->setBounds({kMargin, below + 2, width, 18});
    placeOptions({kMargin, below, width, footer - below});

    float right = size.w - kButtonMargin;
    for (PushButton* button : {primary_, secondary_}) {
        if (!button->visible()) continue;
        const float w = button->preferredWidth();
        button->setBounds({right - w, footer + (kFooter - kButtonHeight) / 2, w, kButtonHeight});
        right -= w + kButtonGap;
    }
    if (focused_) ring_->setBounds(focused_->bounds().inset(-kRingGap, -kRingGap));
}

void SetupWindow::onPaint(Painter& p, Size size) {
    const float footer = size.h - kFooter, hairline = 1 / p.scale();
    p.gradient({0, theme::titleBarHeight, size.w, footer - theme::titleBarHeight}, 0, kBodyTop, kBodyBottom);
    p.gradient({0, 0, size.w, theme::titleBarHeight}, 0, theme::titleTop, theme::titleBottom);
    p.line({0, hairline / 2}, {size.w, hairline / 2}, theme::titleHighlight);
    p.text(title_, {0, 0, size.w, theme::titleBarHeight}, TextStyle::Title, active_ ? theme::text : theme::textSecondary, Align::Center);
    p.gradient({0, footer, size.w, kFooter}, 0, theme::barTop, theme::barBottom);
    p.line({0, footer - hairline / 2}, {size.w, footer - hairline / 2}, theme::divider);
    p.line({0, footer + hairline / 2}, {size.w, footer + hairline / 2}, theme::barHighlight);
}

// ---- working ---------------------------------------------------------------------------------------------------

void SetupWindow::work(std::wstring headline, Worker::Work job) {
    progress_->restart();
    progress_->onFull = nullptr;
    status_->setText(L"");
    show(Page::Progress, std::move(headline), L"", {}, {L"Cancel", [this] { cancel(); }});
    working_ = true;
    worker_.start(hwnd(), kWorkerMessage, std::move(job));
}

void SetupWindow::cancel() {
    if (!working_) return;
    worker_.cancel();
    secondary_->setEnabled(false);
    status_->setText(L"Cancelling");
}

void SetupWindow::followWorker() {
    const Worker::State state = worker_.news();
    if (state.finished) return finish(state);
    if (worker_.cancelled()) return;
    status_->setText(state.what);
    progress_->aim(state.fraction);
}

void SetupWindow::finish(const Worker::State& state) {
    working_ = false;
    if (closing_) return destroy();
    if (!state.succeeded) return worker_.cancelled() ? onCancelled() : onFailed(state.error);
    secondary_->setEnabled(false);                         // too late to cancel, the bar only runs to its end
    progress_->onFull = [this, remark = state.error] { onSucceeded(std::wstring(remark)); };
    progress_->aim(1);
}

std::wstring SetupWindow::withShortPath(std::wstring text, std::wstring folder) {
    for (; !folder.empty(); folder = parentFolder(folder))
        if (const size_t at = text.find(folder); at != text.npos) return text.replace(at, folder.size(), shortPath(folder, 260));
    return text;
}

void SetupWindow::close() {
    if (!working_) return destroy();
    closing_ = true;
    cancel();
}

// ---- keyboard --------------------------------------------------------------------------------------------------

void SetupWindow::addStop(Widget* widget, std::function<void()> press) { stops_.push_back({widget, std::move(press)}); }

void SetupWindow::focus(Widget* widget, bool ring) {
    focused_ = widget;
    ring_->setBounds(widget->bounds().inset(-kRingGap, -kRingGap));
    ring_->setVisible(ring);
}

void SetupWindow::focusNext(bool back) {
    keyboard_ = true;
    if (!ring_->visible()) return focus(focused_, true);   // the first Tab only shows where the keyboard is
    const int count = static_cast<int>(stops_.size());
    int at = 0;
    while (at < count - 1 && stops_[at].widget != focused_) ++at;
    for (int step = 1; step <= count; ++step) {
        Widget* next = stops_[(at + (back ? count - step : step)) % count].widget;
        if (next->visible() && next->enabled()) return focus(next, true);
    }
}

void SetupWindow::press(const Widget* widget) {
    for (const Stop& stop : stops_) {
        if (stop.widget != widget || !widget->visible() || !widget->enabled()) continue;
        const auto action = stop.press;
        return action();
    }
}

bool SetupWindow::onKey(WPARAM key) {
    const bool onButton = focused_ == primary_ || focused_ == secondary_;
    const bool armed = page_ != Page::Progress || ring_->visible();          // a second Enter after "Install" must not cancel
    switch (key) {
    case VK_TAB:
        focusNext(GetKeyState(VK_SHIFT) < 0);
        return true;
    case VK_SPACE:
        if (armed) press(focused_);
        return true;
    case VK_RETURN:
        if (armed) press(onButton ? focused_ : primary_);
        return true;
    case VK_ESCAPE:
        if (page_ == Page::Progress) cancel();
        else close();
        return true;
    default:
        return false;
    }
}

// ---- messages --------------------------------------------------------------------------------------------------

std::optional<LRESULT> SetupWindow::onMessage(UINT message, WPARAM w, LPARAM l) {
    switch (message) {
    case WM_NCCALCSIZE:
        return 0;                                          // no frame of Windows; its shadow and corners stay
    case WM_NCHITTEST: {
        POINT at{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))};
        ScreenToClient(hwnd(), &at);
        return at.y < theme::titleBarHeight * scale() && at.x >= TitleButtons::kWidth * scale() ? HTCAPTION : HTCLIENT;
    }
    case WM_NCACTIVATE:
        active_ = w != FALSE;
        if (titleButtons_) titleButtons_->setActive(active_);
        invalidate();
        return DefWindowProcW(hwnd(), message, w, -1);     // -1: Windows must not draw a title bar of its own
    case WM_LBUTTONDOWN:
        keyboard_ = false;
        ring_->setVisible(false);
        break;
    case WM_KEYDOWN:
        if (l & (1 << 30) && w != VK_TAB) return 0;        // held down: must not press the next button as well
        if (onKey(w)) return 0;
        break;
    case WM_CLOSE:
        close();
        return 0;
    case WM_ENDSESSION:
        if (w) worker_.stop();                             // Windows ends this program as soon as this returns
        break;
    case kWorkerMessage:
        followWorker();
        return 0;
    }
    return std::nullopt;
}

}  // namespace atom::setup
