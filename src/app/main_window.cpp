#include <windows.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "app/incoming_files.h"
#include "app/main_window_impl.h"
#include "app/resource.h"
#include "core/format.h"
#include "core/log.h"

namespace atom {
namespace {

using namespace ui;

constexpr float kTitleHeight = 28, kMenuHeight = 24, kBarHeight = 36;
constexpr wchar_t kProgram[] = L"Atom Player";
constexpr UINT_PTR kAppTimer = 1;
constexpr DWORD kLastResortMs = 1800;         // the installer waits 2 s for a closed player

int showCommand(bool maximized) {
    STARTUPINFOW start{sizeof start};
    GetStartupInfoW(&start);
    const int wanted = start.dwFlags & STARTF_USESHOWWINDOW ? start.wShowWindow : SW_SHOWNORMAL;
    const bool normal = wanted == SW_SHOWNORMAL || wanted == SW_SHOW || wanted == SW_SHOWDEFAULT;
    return maximized && normal ? SW_SHOWMAXIMIZED : wanted;
}

// The engine may hang while it stops, and a file dialog may keep its own message loop, and so this program, alive after the
// window is gone. Returns an event that says that the main loop has ended.
HANDLE endForSure() {
    const HANDLE ended = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const HANDLE thread = CreateThread(nullptr, 0, [](void* event) -> DWORD {
        if (WaitForSingleObject(event, kLastResortMs) == WAIT_TIMEOUT) {
            log::write("exit", "code=0 late=1");
            TerminateProcess(GetCurrentProcess(), 0);
        }
        CloseHandle(event);
        return 0;
    }, ended, 0, nullptr);
    if (thread) CloseHandle(thread);
    return ended;
}

}  // namespace

// ---- parts -------------------------------------------------------------------------------------------------------

MainWindow::Impl::Impl(MainWindow& w, App& a)
    : window(w), app(a), hud(a, w), videoEffects(a, w), audioEffects(a, w) {
    Widget& root = window.root();
    video = root.emplace<VideoView>(app);
    library = root.emplace<LibraryView>(app, window);
    bar = root.emplace<ControlBar>(app, window, false);
    menus = root.emplace<MenuBar>();
    title = root.emplace<TitleBar>();

    const auto toggle = [this](const MouseEvent&) { window.toggleFullscreen(); };
    video->onDoubleClick = toggle;
    video->onMenu = [this](const MouseEvent& e) {
        const RECT at = window.toScreen({e.pos.x, e.pos.y, 0, 0});
        contextMenu({at.left, at.top});
    };
    library->onPreviewClick = [this] { showLibrary(false); };
    menus->setTitles(buildMenus(app, false, true));
    menus->groups = [this] { return buildMenus(app, false, libraryShown); };
    menus->onCommand = [this](Cmd c) { command(c); };
    menus->onClosed = [this] { showMenuBar(false); };
    title->onButton = [this](TitleBar::Button b) {
        const WPARAM what = b == TitleBar::Button::Close ? SC_CLOSE : b == TitleBar::Button::Minimize ? SC_MINIMIZE : IsZoomed(window.hwnd()) ? SC_RESTORE : SC_MAXIMIZE;
        PostMessageW(window.hwnd(), WM_SYSCOMMAND, what, 0);
    };
    title->onUpdate = [this] { command(Cmd::InstallUpdate); };

    host.onMove = [this](POINT p) { if (frame.fullscreen()) hud.pointerAt(p); };
    host.onClick = [this] {
        if (!libraryShown) return;
        previewClicked = GetMessageTime();
        showLibrary(false);
    };
    host.onDoubleClick = [this] {                           // the second half of a double click on the preview means nothing
        if (previewClicked && GetMessageTime() - *previewClicked < static_cast<LONG>(GetDoubleClickTime())) return;
        window.toggleFullscreen();
    };
    host.onMenu = [this](POINT p) { contextMenu(p); };
    host.cursor = [this] { return frame.fullscreen() && hud.pointerHidden() ? nullptr : LoadCursorW(nullptr, libraryShown ? IDC_HAND : IDC_ARROW); };
    hud.onPointer = [this] { SetCursor(host.cursor()); };

    drop.onOver = [this](POINT p) {
        if (!libraryShown) return;
        ScreenToClient(window.hwnd(), &p);
        library->dragOver(Point{p.x / window.scale(), p.y / window.scale()});
    };
    drop.onLeave = [this] { library->dragOver(std::nullopt); };
    drop.onDrop = [this](POINT p, std::vector<std::wstring> paths) { dropFiles(p, std::move(paths)); };

    subscription = app.subscribe([this](uint32_t changes) { changed(changes); });
}

MainWindow::Impl::~Impl() {
    app.unsubscribe(subscription);
    if (loopEnded) SetEvent(loopEnded);
}

MainWindow::MainWindow(App& app) : p_(std::make_unique<Impl>(*this, app)) {}
MainWindow::~MainWindow() = default;

void MainWindow::openAtStart(std::vector<std::wstring> paths) {
    p_->atStart = std::move(paths);
    p_->libraryShown = p_->atStart.empty();
}

bool MainWindow::open(const std::wstring& testFeed) {
    Impl& d = *p_;
    const Settings& settings = d.app.settings();
    const HICON icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP));
    if (!create({.title = kProgram, .style = WindowFrame::kStyle, .bounds = WindowFrame::startBounds(settings), .icon = icon})) return false;
    SetPropW(hwnd(), kClassTitle, hwnd());
    d.frame.attach(hwnd());
    if (!d.host.create(hwnd()) || !d.hud.createFor(hwnd())) return false;
    d.changed(kAll);
    paintNow();
    log::write("first-paint");
    ShowWindow(hwnd(), showCommand(settings.maximized));
    log::write("window-shown");
    d.setActive(GetForegroundWindow() == hwnd());
    d.drop.attach(hwnd());
    d.app.start(d.host.hwnd(), hwnd(), kPlayerNews, kUpdaterNews, testFeed);
    if (!d.atStart.empty()) {
        d.playFromExplorer(std::exchange(d.atStart, {}));
        d.showLibrary(d.app.stopped());                     // none of them can be played
    }
    d.armTimer();
    return true;
}

// ---- what is on show ---------------------------------------------------------------------------------------------

void MainWindow::Impl::changed(uint32_t changes) {
    if (closing) return;
    armTimer();
    // Each tap of an arrow key brings a message with its new position. Nobody shows messages yet, and a tap has to stay cheap.
    if (!(changes & ~(kPosition | kMessage))) return changes & kPosition ? refreshControls(kPosition) : void();
    const bool wasStopped = std::exchange(stopped, app.stopped());
    const bool fewer = app.playlist().size() < std::exchange(files, app.playlist().size());      // another file follows a removed one
    library->refresh(changes);
    video->refresh();
    showTitle();
    if (changes & kUpdates) showUpdate();
    if (changes & kNotice) showNotice();
    if (stopped && !wasStopped) showLibrary(true);
    else if (!stopped && (wasStopped || ((changes & kCurrent) && picked && !ownAccord && !fewer))) showLibrary(false);
    refreshControls(changes);
    placeVideo();
    if (videoEffects.isShown()) videoEffects.refresh(changes);
    if (audioEffects.isShown()) audioEffects.refresh(changes);
}

void MainWindow::Impl::refreshControls(uint32_t changes) {
    if (frame.fullscreen()) hud.refresh(changes);
    else bar->refresh(changes, libraryShown, false);
}

void MainWindow::Impl::showTitle() {
    const std::wstring name = app.title();
    title->setTitle(name);
    const std::wstring full = name == kProgram ? name : name + L" - " + kProgram;
    std::wstring shown(GetWindowTextLengthW(window.hwnd()) + size_t{1}, L'\0');
    shown.resize(GetWindowTextW(window.hwnd(), shown.data(), static_cast<int>(shown.size())));
    if (shown != full) SetWindowTextW(window.hwnd(), full.c_str());
}

void MainWindow::Impl::showUpdate() {
    using Stage = UpdateStatus::Stage;
    const UpdateStatus& status = app.updater().status();
    const std::wstring version = L"Atom Player " + fromUtf8(status.newVersion);
    if (status.stage == Stage::Ready) title->setUpdate(L"Update ready", L"Restart into " + version);
    else if (status.stage == Stage::Available) title->setUpdate(L"Update available", L"Download " + version);
    else title->setUpdate({}, {});
}

void MainWindow::Impl::showNotice() {
    const std::wstring& text = app.notice();
    if (!text.empty() && (notice.hwnd() || notice.createFor(window.hwnd()))) notice.say(text);
}

void MainWindow::Impl::showLibrary(bool on) {
    if (on == libraryShown || closing) return;
    if (on) setFullscreen(false);
    if (!on) library->stopTyping();
    libraryShown = on;
    menuBarShown = false;
    log::write("view", std::format("library={}", on ? 1 : 0));
    arrange(window.size());
    window.invalidate();
    refreshControls(kAll);
}

void MainWindow::Impl::showMenuBar(bool on) {
    menus->focus(on);
    if (on == menuBarShown || libraryShown) return;
    menuBarShown = on;
    arrange(window.size());
    window.invalidate();
}

void MainWindow::Impl::setFullscreen(bool on) {
    if (on == frame.fullscreen()) return;
    if (on) showLibrary(false);
    menuBarShown = false;
    if (!on) hud.end();
    frame.setFullscreen(on);
    arrange(window.size());
    window.invalidate();
    if (on) hud.begin();
    refreshControls(kAll);
    log::write("fullscreen", std::format("on={}", on ? 1 : 0));
}

void MainWindow::Impl::arrange(Size size) {
    const bool bars = !frame.fullscreen(), menuBar = bars && (libraryShown || menuBarShown);
    title->setVisible(bars);
    menus->setVisible(menuBar);
    bar->setVisible(bars);
    library->setVisible(libraryShown);
    video->setVisible(!libraryShown);
    float top = 0, bottom = size.h;
    if (bars) {
        title->setBounds({0, 0, size.w, kTitleHeight});
        top = kTitleHeight;
        bottom = std::max(top, bottom - kBarHeight);
        bar->setBounds({0, bottom, size.w, kBarHeight});
    }
    if (menuBar) {
        menus->setBounds({0, top, size.w, kMenuHeight});
        top += kMenuHeight;
    }
    const Rect middle{0, top, size.w, std::max(0.0f, bottom - top)};
    if (libraryShown) library->setBounds(middle);
    else video->setBounds(middle);
    placeVideo();
}

void MainWindow::Impl::placeVideo() {
    if (!host.hwnd()) return;
    const bool picture = app.player().hasVideo;             // also while the next file opens: its last frame stays until then
    const Rect r = !picture ? Rect{} : libraryShown ? library->previewSlot() : video->bounds();
    if (r.w <= 0 || r.h <= 0) return host.place(std::nullopt);
    const auto px = [this](float v) { return static_cast<LONG>(std::lround(v * window.scale())); };
    host.place(RECT{px(r.x), px(r.y), px(r.right()), px(r.bottom())});
}

void MainWindow::Impl::setActive(bool active) {
    title->setActive(active);
    library->setWindowActive(active);
}

void MainWindow::onLayout(Size size) { p_->arrange(size); }
void MainWindow::onPaint(Painter& p, Size size) {
    p.fill({0, 0, size.w, size.h}, rgb(0x000000));
    if (p_->bar->visible()) p.fill(p_->bar->bounds(), theme::sheetBottom);
}

// ---- what commands ask for ---------------------------------------------------------------------------------------

HWND MainWindow::dialogOwner() { return hwnd(); }
void MainWindow::toggleFullscreen() { if (!p_->stopped) p_->setFullscreen(!p_->frame.fullscreen()); }
void MainWindow::toggleLibrary() { if (!p_->stopped) p_->showLibrary(!p_->libraryShown); }

void MainWindow::focusSearch() {
    p_->showLibrary(true);
    p_->library->focusSearch();
}

void MainWindow::escape() {
    Impl& d = *p_;
    if (d.menuBarShown || d.menus->focused()) return d.showMenuBar(false);
    if (d.frame.fullscreen()) return d.setFullscreen(false);
    for (Panel* panel : std::initializer_list<Panel*>{&d.notice, &d.about, &d.audioEffects, &d.videoEffects})
        if (panel->isShown()) return panel->hide();
}

template <class P> void MainWindow::Impl::togglePanel(P& panel) {
    if (!panel.hwnd() && !panel.createFor(window.hwnd())) return;
    if (!panel.isShown()) panel.refresh(kAll);
    panel.toggle();
}

void MainWindow::toggleVideoEffects() { p_->togglePanel(p_->videoEffects); }
void MainWindow::toggleAudioEffects() { p_->togglePanel(p_->audioEffects); }

void MainWindow::showAbout() {
    Impl& d = *p_;
    if (d.about.hwnd() || d.about.createFor(hwnd(), [&d](Cmd c) { d.command(c); })) d.about.show();
}

void MainWindow::quit() { PostMessageW(hwnd(), WM_CLOSE, 0, 0); }

// ---- messages ----------------------------------------------------------------------------------------------------

std::optional<LRESULT> MainWindow::onMessage(UINT msg, WPARAM w, LPARAM l) {
    Impl& d = *p_;
    if (const auto result = d.frame.handle(msg, w, l)) return result;
    if (const auto result = d.titleMessage(msg, w, l)) return result;
    switch (msg) {
    case kPlayerNews:
    case kUpdaterNews: {
        if (d.closing) return 0;
        d.ownAccord = true;
        msg == kPlayerNews ? d.app.onPlayerMessage() : d.app.onUpdaterMessage();
        d.ownAccord = false;
        d.armTimer();
        return 0;
    }
    case WM_TIMER:
        if (w != kAppTimer) break;
        KillTimer(hwnd(), kAppTimer);
        d.timerAt.reset();
        d.ownAccord = true;
        d.app.onTimer();
        d.ownAccord = false;
        d.armTimer();
        return 0;
    case kIncomingFiles:
        d.playFromExplorer(std::exchange(d.incoming, {}));
        return 0;
    case WM_COPYDATA:
        return d.receive(*reinterpret_cast<const COPYDATASTRUCT*>(l));
    case WM_DROPFILES: {
        const auto files = reinterpret_cast<HDROP>(w);
        const std::vector<std::wstring> paths = droppedPaths(files);
        DragFinish(files);
        d.playFiles(paths);
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDOWN: {
        const Point at{static_cast<short>(LOWORD(l)) / scale(), static_cast<short>(HIWORD(l)) / scale()};
        d.picked = d.libraryShown && d.library->bounds().contains(at);
        if (d.menus->focused() && !d.menus->bounds().contains(at)) d.showMenuBar(false);
        break;
    }
    case WM_MOUSEMOVE:
        if (d.frame.fullscreen()) {
            POINT at{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))};
            ClientToScreen(hwnd(), &at);
            d.hud.pointerAt(at);
        }
        break;
    case WM_SETCURSOR:
        if (!d.frame.fullscreen() || !d.hud.pointerHidden()) break;
        SetCursor(nullptr);
        return TRUE;
    case WM_CHAR:
        d.library->onChar(static_cast<wchar_t>(w));          // only the search field takes letters
        return 0;
    case WM_APPCOMMAND:
        if (d.appCommand(GET_APPCOMMAND_LPARAM(l))) return TRUE;
        break;
    case WM_SYSCOMMAND:
        if ((w & 0xFFF0) == SC_KEYMENU) return d.keyMenu(l);
        break;
    case WM_SIZE: case WM_MOVE:
        d.frame.moved();
        break;
    case WM_ACTIVATEAPP:
        d.setActive(w != 0);
        d.altAlone = false;
        break;
    case WM_DISPLAYCHANGE: case WM_DPICHANGED:
        if (d.frame.fullscreen()) PostMessageW(hwnd(), kCoverMonitor, 0, 0);
        break;
    case kCoverMonitor:
        if (d.frame.fullscreen()) d.frame.coverMonitor();
        return 0;
    case WM_CLOSE:
        return d.close();
    case WM_ENDSESSION:
        if (w) d.close();
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        break;
    }
    return std::nullopt;
}

std::optional<LRESULT> MainWindow::Impl::titleMessage(UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_NCHITTEST: {
        POINT px{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))};
        ScreenToClient(window.hwnd(), &px);
        const Point at{px.x / window.scale(), px.y / window.scale()};
        return title->isZoomButton(at) ? HTMAXBUTTON : title->isDragArea(at) ? HTCAPTION : HTCLIENT;
    }
    case WM_NCMOUSEMOVE: {
        if (w != HTMAXBUTTON) {
            title->zoomHover(false);
            break;
        }
        TRACKMOUSEEVENT leave{sizeof leave, TME_LEAVE | TME_NONCLIENT, window.hwnd(), 0};
        TrackMouseEvent(&leave);
        title->zoomHover(true);
        break;
    }
    case WM_NCMOUSELEAVE:
        title->zoomHover(false);
        break;
    case WM_NCLBUTTONDOWN: case WM_NCLBUTTONDBLCLK:
        if (w != HTMAXBUTTON) break;
        title->zoomPress(true);
        return 0;
    case WM_NCLBUTTONUP:
        if (w != HTMAXBUTTON) break;
        title->zoomPress(false);
        return 0;
    case WM_NCRBUTTONDOWN:                                  // by default Windows would wait for the release and show its own menu
        if (w != HTCAPTION && w != HTMAXBUTTON) break;
        return 0;
    case WM_NCRBUTTONUP:
        if (w != HTCAPTION) break;
        frame.systemMenu({static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))});
        return 0;
    }
    return std::nullopt;
}

void MainWindow::Impl::armTimer() {
    const std::optional<double> at = closing || !window.hwnd() ? std::nullopt : app.nextTimerMs();
    if (at == timerAt) return;
    timerAt = at;
    if (at) SetTimer(window.hwnd(), kAppTimer, static_cast<UINT>(std::clamp(std::ceil(*at - log::nowMs()), 1.0, 1e9)), nullptr);
    else KillTimer(window.hwnd(), kAppTimer);
}

LRESULT MainWindow::Impl::close() {
    if (std::exchange(closing, true)) return 0;
    const HWND hwnd = window.hwnd();
    frame.store(app.settings());
    RemovePropW(hwnd, kClassTitle);
    SendMessageW(hwnd, WM_CANCELMODE, 0, 0);                // closes an open menu
    for (Window* other : std::initializer_list<Window*>{&hud, &videoEffects, &audioEffects, &about, &notice}) other->destroy();
    ShowWindow(hwnd, SW_HIDE);
    drop.detach();
    loopEnded = endForSure();
    app.shutdown();
    DestroyWindow(hwnd);
    return 0;
}

}  // namespace atom
