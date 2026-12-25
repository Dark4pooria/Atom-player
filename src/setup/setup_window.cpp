#include "setup/setup_window.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <algorithm>
#include <cmath>
#include "setup/files.h"
#include "setup/resource.h"

namespace atom::setup {

using namespace ui;

namespace {

constexpr UINT kWorkerMessage = WM_APP + 1;
constexpr float kStrip = theme::glassTitle, kMargin = 20, kPadding = 20;      // the card: from the window, and inside
constexpr float kButtonHeight = 28, kButtonGap = 8, kAboveButtons = 14;
constexpr float kIcon = 72, kBelowIcon = 6, kHeadline = 30, kBelowHeadline = 2, kLeast = 8;
constexpr float kAboveProgress = 14, kProgress = 6, kAboveStatus = 8, kStatus = 18;
constexpr float kTile = 26, kBesideTile = 8;

COLORREF over(Color ground, Color c) {
    const auto mix = [&](float below, float above) { return static_cast<int>(std::lround(255 * (below + (above - below) * c.a))); };
    return RGB(mix(ground.r, c.r), mix(ground.g, c.g), mix(ground.b, c.b));
}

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
    const COLORREF edge = over(theme::window, theme::sidebarEdge);
    DwmSetWindowAttribute(hwnd(), DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
    DwmSetWindowAttribute(hwnd(), DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof corners);
    DwmSetWindowAttribute(hwnd(), DWMWA_BORDER_COLOR, &edge, sizeof edge);
    const UINT dpi = GetDpiForWindow(hwnd());
    SendMessageW(hwnd(), WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(programIcon(GetSystemMetricsForDpi(SM_CXICON, dpi))));
    SendMessageW(hwnd(), WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(programIcon(GetSystemMetricsForDpi(SM_CXSMICON, dpi))));
}

void SetupWindow::build() {
    captions_ = root().emplace<CaptionButtons>(false);     // this window has one size
    captions_->onButton = [this](CaptionButtons::Button button) {
        if (button == CaptionButtons::Button::Close) close();
        else ShowWindow(hwnd(), SW_MINIMIZE);
    };
    icon_ = root().emplace<AppIcon>();
    headline_ = root().emplace<Label>(L"", TextStyle::Display, theme::text, Align::Center);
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
    const float captions = captions_->preferredWidth(), buttons = size.h - kMargin - kButtonHeight;
    captions_->setBounds({size.w - theme::margin - captions, 0, captions + theme::margin, theme::margin + CaptionButtons::kHeight});
    card_ = {kMargin, kStrip, size.w - 2 * kMargin, buttons - kAboveButtons - kStrip};

    // The options stand at the lower end of the card, the rest in the middle of what is left.
    const Rect inside = card_.inset(kPadding, 0);
    float room = card_.h;
    if (page_ == Page::Options) {
        room -= optionsHeight() + kPadding;
        placeOptions({inside.x, card_.y + room, inside.w, optionsHeight()});
    }
    const Size message = wrappedSize(message_->text, inside.w);
    const float texts = kHeadline + (message.h > 0 ? kBelowHeadline + message.h : 0) +
                        (page_ == Page::Progress ? kAboveProgress + kProgress + kAboveStatus + kStatus : 0);
    const bool withIcon = kIcon + kBelowIcon + texts + 2 * kLeast <= room;                 // a very long reason gets its place
    float y = card_.y + std::round(std::max(0.0f, room - texts - (withIcon ? kIcon + kBelowIcon : 0)) / 2);
    icon_->setVisible(withIcon);
    if (withIcon) {
        icon_->setBounds(Rect{(size.w - kIcon) / 2, y, kIcon, kIcon}.inset(-AppIcon::kShadow, -AppIcon::kShadow));
        y += kIcon + kBelowIcon;
    }
    headline_->setBounds({inside.x, y, inside.w, kHeadline});
    y += kHeadline;
    message_->setBounds({(size.w - message.w) / 2, y + kBelowHeadline, message.w, message.h});
    progress_->setBounds({inside.x + 60, y + kAboveProgress, inside.w - 120, kProgress});
    status_->setBounds({inside.x, progress_->bounds().bottom() + kAboveStatus, inside.w, kStatus});

    float right = size.w - kMargin;
    for (PushButton* button : {primary_, secondary_}) {
        if (!button->visible()) continue;
        const float w = button->preferredWidth();
        button->setBounds({right - w, buttons, w, kButtonHeight});
        right -= w + kButtonGap;
    }
    if (focused_) ring_->setBounds(focused_->bounds().inset(-FocusRing::kReach, -FocusRing::kReach));
}

void SetupWindow::onPaint(Painter& p, Size size) {
    p.fill({0, 0, size.w, size.h}, theme::window);
    drawGlows(p, size);
    const Rect tile{kMargin, (kStrip - kTile) / 2, kTile, kTile};
    drawAppTile(p, tile);
    const float left = tile.right() + kBesideTile;
    p.text(title_, {left, 0, size.w - left, kStrip}, TextStyle::Name, active_ ? theme::sidebarText : theme::textQuiet);
    p.gradient(card_, theme::sheetRadius, theme::sidebarTop, theme::sidebarBottom);
    p.strokeRounded(card_, theme::sheetRadius, theme::sidebarEdge);
}

void SetupWindow::places(const PlaceSink& tell) const {
    using Caption = CaptionButtons::Button;
    tell("minimize", captions_->buttonBounds(Caption::Minimize));
    tell("close", captions_->buttonBounds(Caption::Close));
    tell("card", card_);
    const std::pair<std::string_view, const Widget*> all[] = {{"icon", icon_}, {"headline", headline_}, {"message", message_}, {"progress", progress_},
                                                              {"status", status_}, {"primary", primary_}, {"secondary", secondary_}};
    for (const auto& [name, widget] : all) {
        if (!widget->visible()) continue;
        const float shadow = widget == icon_ ? AppIcon::kShadow : 0;
        tell(name, widget->bounds().inset(shadow, shadow));
    }
}

std::vector<Words> SetupWindow::texts() const {
    std::vector<Words> all;
    for (const Label* label : {headline_, message_, status_})
        if (label->visible()) all.push_back({label->text, label->style, label->bounds(), label->wrap});
    for (const PushButton* button : {primary_, secondary_})
        if (button->visible()) all.push_back({button->text, button->isDefault ? TextStyle::BodyStrong : TextStyle::Medium, button->bounds().inset(6, 0)});
    return all;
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
    ring_->setBounds(widget->bounds().inset(-FocusRing::kReach, -FocusRing::kReach));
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
        const Point p{at.x / scale(), at.y / scale()};
        return p.y < kStrip && captions_ && !captions_->bounds().contains(p) ? HTCAPTION : HTCLIENT;
    }
    case WM_NCACTIVATE:
        active_ = w != FALSE;
        if (captions_) captions_->setActive(active_);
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
