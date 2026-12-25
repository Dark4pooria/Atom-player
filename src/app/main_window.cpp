#include <windows.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "app/incoming_files.h"
#include "app/main_window_impl.h"
#include "app/resource.h"
#include "core/format.h"
#include "core/log.h"
#include "ui/internal.h"

namespace atom {
namespace {

using namespace ui;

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

MainWindow::Impl::Impl(MainWindow& w, App& a, Ways chosen)
    : window(w), app(a), ways(chosen), wantedDrawing(chosen.engineWindow ? Drawing::Window : Drawing::Composition), life(chosen.bare),
      videoEffects(a, w), audioEffects(a, w) {
    Widget& root = window.root();
    video = root.emplace<VideoView>(app);
    library = root.emplace<LibraryView>(app, window);
    footer = root.emplace<ControlBar>(app, window, false);
    title = root.emplace<GlassTitle>();
    bar = root.emplace<GlassBar>(app, window);
    menus = root.emplace<MenuBar>();
    sign = root.emplace<Sign>();

    video->onDoubleClick = [this] { window.toggleFullscreen(); };
    video->onMenu = [this](Point at) {
        const RECT px = window.toScreen({at.x, at.y, 0, 0});
        contextMenu({px.left, px.top});
    };
    library->onPreviewClick = [this] { showLibrary(false); };
    library->onMenu = title->onMenu = [this](RECT beside) { menuBeside(beside); };
    title->onUpdate = [this] { command(Cmd::InstallUpdate); };
    title->onPlaylist = [this] { command(Cmd::LibraryToggle); };
    title->onScroll = [this](const MouseEvent& e) { return bar->controls().onWheel(e); };
    for (CaptionButtons* captions : {library->captions(), &title->captions()}) captions->onButton = [this](CaptionButtons::Button b) { captionButton(b); };

    menus->setTitles(buildMenus(app, false, true));
    menus->groups = [this] { return buildMenus(app, false, libraryShown); };
    menus->onCommand = [this](Cmd c) { command(c); };
    menus->onClosed = [this] { showMenuBar(false); };
    menus->onScroll = [this](const MouseEvent& e) { return video->onWheel(e); };

    life.stay = [this] { return whatKeepsBars(); };
    life.onBars = [this](bool come, int ms) { showBars(come, ms); };
    life.onPointer = [this] { showPointer(); };
    for (Panel* panel : panels()) panel->onVisibility = [this] {
        refreshControls(0);                                 // the button that opens them is lit meanwhile
        life.check();
    };

    drop.onOver = [this](POINT p) {
        if (!std::exchange(filesOver, true)) life.check();
        if (libraryShown) library->dragOver(dips(p));
    };
    drop.onLeave = [this] {
        filesOver = false;
        library->dragOver(std::nullopt);
        life.check();
    };
    drop.onDrop = [this](POINT p, std::vector<std::wstring> paths) { dropFiles(p, std::move(paths)); };

    subscription = app.subscribe([this](uint32_t changes) { changed(changes); });
}

MainWindow::Impl::~Impl() {
    app.unsubscribe(subscription);
    if (loopEnded) SetEvent(loopEnded);
}

MainWindow::MainWindow(App& app) : MainWindow(app, Ways{}) {}
MainWindow::MainWindow(App& app, Ways ways) : p_(std::make_unique<Impl>(*this, app, ways)) {}
MainWindow::~MainWindow() = default;

void MainWindow::openAtStart(std::vector<std::wstring> paths) {
    p_->atStart = std::move(paths);
    p_->libraryShown = p_->atStart.empty();
}

bool MainWindow::open(const std::wstring& testFeed) {
    Impl& d = *p_;
    const Settings& settings = d.app.settings();
    const HICON icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP));
    if (!create({.title = kProgram, .style = WindowFrame::kStyle, .bounds = WindowFrame::startBounds(settings), .transparent = true, .overChildren = true, .icon = icon}))
        return false;
    SetPropW(hwnd(), kClassTitle, hwnd());
    d.frame.attach(hwnd());
    if (!d.host.create(hwnd())) return false;
    d.life.attach(hwnd());
    d.changed(kAll);
    if (!d.libraryShown) d.life.begin();
    paintNow();
    log::write("first-paint");
    ShowWindow(hwnd(), showCommand(settings.maximized));
    log::write("window-shown");
    d.setActive(GetForegroundWindow() == hwnd());
    d.drop.attach(hwnd());
    d.app.start(d.host.hwnd(), hwnd(), kPlayerNews, kUpdaterNews, testFeed, {}, d.wantedDrawing, d.wantedPicture);
    d.started = true;
    d.monitor = MonitorFromWindow(hwnd(), MONITOR_DEFAULTTONEAREST);
    if (!d.atStart.empty()) {
        d.playFromExplorer(std::exchange(d.atStart, {}));
        d.showLibrary(d.app.stopped());                     // none of them can be played
    }
    d.armTimer();
    return true;
}

// ---- news of the App ---------------------------------------------------------------------------------------------

void MainWindow::Impl::changed(uint32_t changes) {
    if (closing) return;
    armTimer();
    if (changes & kMessage) say();
    // Each tap of an arrow key brings these two, and it has to stay cheap: no layout, no title, no list.
    if (!(changes & ~(kPosition | kMessage))) {
        if (!(changes & kPosition)) return;
        refreshControls(kPosition);
        if (libraryShown) library->refresh(kPosition);
        return;
    }
    if (changes == kPictureChain) return showPicture();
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
    showPicture();
    sizePicture();
    life.check();
    for (Panel* panel : panels()) {
        if (!panel->isShown()) continue;
        if (panel == &videoEffects) videoEffects.refresh(changes);
        if (panel == &audioEffects) audioEffects.refresh(changes);
    }
    logPlaces();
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
    std::wstring text, tooltip;
    if (status.stage == Stage::Ready) text = L"Update ready", tooltip = L"Restart into " + version;
    if (status.stage == Stage::Available) text = L"Update available", tooltip = L"Download " + version;
    title->setUpdate(text, tooltip);
    library->setUpdate(text, tooltip);
}

void MainWindow::Impl::showNotice() {
    const std::wstring& text = app.notice();
    if (!text.empty() && (notice.hwnd() || notice.createFor(window.hwnd()))) notice.say(text);
}

void MainWindow::onLayout(Size size) {
    Impl& d = *p_;
    d.arrange(size);
    if (!std::exchange(d.sizeWaits, true)) PostMessageW(hwnd(), kSizePicture, 0, 0);          // after this layout has reached the screen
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
    if (d.menus->shown()) return d.showMenuBar(false);
    if (d.frame.fullscreen()) return d.setFullscreen(false);
    for (Panel* panel : d.panels())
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

bool MainWindow::effectsOpen() const { return p_->videoEffects.isShown() || p_->audioEffects.isShown(); }

int MainWindow::popUp(RECT avoid, const std::vector<MenuItem>& items) {
    return p_->runMenu([&] { return trackMenuBeside(hwnd(), avoid, items, nullptr, 0).id; });
}

void MainWindow::quit() { PostMessageW(hwnd(), WM_CLOSE, 0, 0); }

// ---- messages ----------------------------------------------------------------------------------------------------

std::optional<LRESULT> MainWindow::onMessage(UINT msg, WPARAM w, LPARAM l) {
    Impl& d = *p_;
    if (const auto result = d.frame.handle(msg, w, l)) return result;
    if (const auto result = d.frameMessage(msg, w, l)) return result;
    if (const auto result = d.mouseMessage(msg, w, l)) return result;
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
        if (w == BarsLife::kTimer) return d.life.onTimer(), 0;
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
    case kSizePicture:
        d.sizeWaits = false;
        d.sizePicture();
        return 0;
    case kFrameShown:
        if (w == d.watch.number()) d.frameShown(l != 0);
        return 0;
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
        d.checkMonitor();
        break;
    case WM_ACTIVATEAPP:
        d.setActive(w != 0);
        d.altAlone = false;
        break;
    case WM_DISPLAYCHANGE: case WM_DPICHANGED:
        if (msg == WM_DISPLAYCHANGE) d.app.screenChanged();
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

void MainWindow::Impl::checkMonitor() {
    if (!started || IsIconic(window.hwnd())) return;
    const HMONITOR now = MonitorFromWindow(window.hwnd(), MONITOR_DEFAULTTONEAREST);
    if (now == monitor) return;
    monitor = now;
    app.screenChanged();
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
    for (Panel* panel : panels()) panel->destroy();
    ShowWindow(hwnd, SW_HIDE);
    life.end();
    watch.end();
    window.setPicture(nullptr, {});                         // the engine takes its swap chain with it
    drop.detach();
    loopEnded = endForSure();
    app.shutdown();
    DestroyWindow(hwnd);
    return 0;
}

}  // namespace atom
