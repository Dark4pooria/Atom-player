// The two views of the main window, the picture in them, full screen and the bars over the video.
#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "app/library_layout.h"
#include "app/main_window_impl.h"
#include "core/format.h"
#include "core/log.h"

namespace atom {
namespace {

using namespace ui;

constexpr float kMenuRowLeft = 11, kMenuRowTop = 10;            // in the playlist view, from the toolbar's lower left corner

bool same(SIZE a, SIZE b) { return a.cx == b.cx && a.cy == b.cy; }

bool alike(const Fit& a, const Fit& b) {                     // but for the rounding
    return std::abs(a.sx / b.sx - 1) < 1e-5f && std::abs(a.x - b.x) < 0.01f && std::abs(a.y - b.y) < 0.01f;
}

RECT toPx(Rect r, float scale) {
    const auto px = [scale](float v) { return static_cast<LONG>(std::lround(v * scale)); };
    return {px(r.x), px(r.y), px(r.right()), px(r.bottom())};
}

}  // namespace

// ---- views -------------------------------------------------------------------------------------------------------

void MainWindow::Impl::showLibrary(bool on) {
    if (on == libraryShown || closing) return;
    if (frame.fullscreen()) closeCurtain();
    changeView(on);
    curtain.fall();
    sizePicture();
}

void MainWindow::Impl::changeView(bool toLibrary) {
    const Window::Batch together(window);                   // one picture after the other, with nothing black between them
    if (!toLibrary) library->stopTyping();
    for (CaptionButtons* captions : {library->captions(), &title->captions()}) captions->maximizeHover(false);
    libraryShown = toLibrary;
    menus->focus(false);
    menus->hide(0);
    if (toLibrary && frame.fullscreen()) coverScreen(false);
    log::write("view", std::format("library={}", toLibrary ? 1 : 0));
    pictureLags = true;
    if (toLibrary) life.end();
    arrange(window.size());
    if (toLibrary) {
        library->revealCurrent();
        library->refresh(kPosition);
    } else {
        life.begin();
    }
    refreshControls(kAll);
}

void MainWindow::Impl::setFullscreen(bool on) {
    if (on == frame.fullscreen()) return;
    closeCurtain();
    {
        const Window::Batch together(window);
        if (libraryShown) changeView(false);
        showMenuBar(false);
        pictureLags = true;
        coverScreen(on);
        arrange(window.size());
        refreshControls(kAll);
    }
    curtain.fall();
    sizePicture();
}

// With a film: before the window gets to full screen and before it leaves.
void MainWindow::Impl::closeCurtain() {
    MONITORINFO info{sizeof info};
    if (!app.player().hasVideo || drawing() == Drawing::Window || !app.pictureChain() || !GetMonitorInfoW(MonitorFromWindow(window.hwnd(), MONITOR_DEFAULTTONEAREST), &info)) return;
    const RECT& screen = info.rcMonitor;
    if (watch.running()) shownFrame = watch.frame();
    const FilmPlace whole{{0, 0, screen.right - screen.left, screen.bottom - screen.top}, filmPlace.aspect};
    curtain.close(window.hwnd(), screen, app.pictureChain(), shownFrame.matrix.back().then(whole.of(shownFrame.size)));
}

void MainWindow::Impl::coverScreen(bool on) {
    frame.setFullscreen(on);
    log::write("fullscreen", std::format("on={}", on ? 1 : 0));
}

void MainWindow::Impl::showMenuBar(bool on) {
    menus->focus(on);
    if (on) window.silenceTooltip();                        // it would cover titles of the row
    if (on == menus->shown()) return;
    on ? menus->show(BarsLife::kComeMs) : menus->hide(BarsLife::kGoMs);
    placeSign();
    life.check();
    logPlaces();
}

Rect MainWindow::Impl::sheet() const { return libraryLayout(window.size(), false).sheet; }

void MainWindow::Impl::arrange(Size size) {
    constexpr float in = theme::glassInset;
    const Rect all{0, 0, size.w, size.h};
    const bool toTheCorner = frame.fullscreen() || IsZoomed(window.hwnd());
    video->setVisible(!libraryShown);
    library->setVisible(libraryShown);
    footer->setVisible(libraryShown);
    if (libraryShown) {
        const Rect s = sheet();
        library->setMaximized(toTheCorner);
        library->setBounds(all);
        footer->keepWayToVideo(libraryLayout(size, false).narrow);
        footer->setBounds(library->footerSlot());
        menus->setBounds({s.x + kMenuRowLeft, s.y + theme::toolbar + kMenuRowTop, s.w - 2 * kMenuRowLeft, MenuBar::kHeight});
    } else {
        video->setBounds(all);
        title->setMaximized(toTheCorner);
        title->setBounds({in, in, size.w - 2 * in, theme::glassTitle});
        bar->setBounds({in, size.h - in - theme::glassBar, size.w - 2 * in, theme::glassBar});
        menus->setBounds({in, 2 * in + theme::glassTitle, size.w - 2 * in, MenuBar::kHeight});
    }
    placeSign();
    showPicture();
    life.check();                                           // a bar may have gone from below the mouse, which has not moved
    logPlaces();
}

void MainWindow::Impl::placeSign() {
    const Size size = window.size();
    const Rect s = sheet();
    sign->place(libraryShown ? Rect{s.x, s.y, s.w, s.h - theme::footer} : Rect{0, 0, size.w, size.h}, !libraryShown, menus->shown());
}

// ---- picture -----------------------------------------------------------------------------------------------------

void MainWindow::Impl::showPicture() {
    if (!host.hwnd()) return;
    const PlayerState& player = app.player();
    const bool film = player.hasVideo;                      // also while the next file opens: its last frame stays until then
    const Rect place = libraryShown ? library->previewSlot() : video->bounds();
    const bool any = film && place.w > 0 && place.h > 0;
    const RECT px = any ? toPx(place, window.scale()) : RECT{};
    RECT client;
    GetClientRect(window.hwnd(), &client);                  // a film that starts later begins there
    wantedPicture = any ? SIZE{px.right - px.left, px.bottom - px.top} : SIZE{client.right, client.bottom};

    const bool byEngine = drawing() == Drawing::Window, base = libraryShown || video->sound() || (byEngine && !film);
    std::optional<Window::Batch> together;
    if (base != baseShown || byEngine != engineDraws) together.emplace(window);
    if (std::exchange(engineDraws, byEngine) != byEngine) window.setGround(!byEngine);
    window.showBase(baseShown = base);
    host.place(any && byEngine ? std::optional(px) : std::nullopt);
    if (app.pictureChain() != std::exchange(shownChain, app.pictureChain())) {
        watch.end();
        shownFrame = {app.pictureSize()};
    }
    const SIZE reported = app.pictureSize(), before = std::exchange(reportedPicture, reported);
    if (watch.running()) shownFrame = watch.frame();
    else if (!same(before, reported)) shownFrame.size = reported;
    if (same(shownFrame.size, wantedPicture) && same(askedPicture, wantedPicture)) pictureLags = false;       // else the engine still works for the last view
    filmPlace = {px, player.videoHeight > 0 ? static_cast<float>(player.videoWidth) / player.videoHeight : 0};
    const bool settling = watch.running() && same(askedPicture, wantedPicture);       // after two quick changes frames for the first one may follow
    const Fit lies = libraryShown || pictureLags || settling ? filmPlace.of(shownFrame.size) : filmPlace.of(wantedPicture);
    if (const Fit now = any ? shownFrame.matrix.back().then(lies) : Fit{}; !alike(now, placed)) placed = now;
    window.setPicture(any && !byEngine ? app.pictureChain() : nullptr, px, placed);
}

void MainWindow::Impl::sizePicture() {
    const PlayerState& player = app.player();
    if (!libraryShown && !pictureLags) {                    // never scaled while the user drags the edge of the window
        if (watch.running() && !same(askedPicture, wantedPicture)) {
            watch.end();
            shownFrame = watch.frame();
        }
    } else if (player.hasVideo && app.pictureChain() && (!same(shownFrame.size, wantedPicture) || !same(askedPicture, wantedPicture))) {
        if (watch.running() && !(watch.frame() == shownFrame)) showPicture();                    // a frame came since the tree was told
        watch.begin(app.pictureChain(), wantedPicture, filmPlace, placed, shownFrame, player.loaded && !player.paused && !player.atEnd, window.hwnd(), kFrameShown);
    }
    app.setPictureSize(askedPicture = wantedPicture);
}

void MainWindow::Impl::frameShown() {
    showPicture();
    if (same(shownFrame.size, wantedPicture)) return;
    watch.end();                                            // now the engine's reports count
    shownFrame.size = app.pictureSize();
    showPicture();
}

// ---- bars and sign over the video --------------------------------------------------------------------------------

void MainWindow::Impl::refreshControls(uint32_t changes) {
    if (closing) return;
    if (libraryShown) footer->refresh(changes, true, false);
    else if (bar->shown()) bar->controls().refresh(changes, false, frame.fullscreen());
}

void MainWindow::Impl::showBars(bool come, int ms) {
    if (come) bar->controls().refresh(kAll, false, frame.fullscreen());         // nobody has told it anything meanwhile
    for (Layer* layer : std::initializer_list<Layer*>{title, bar}) come ? layer->show(ms) : layer->hide(ms);
    log::write("bars", std::format("shown={}", come ? 1 : 0));
    logPlaces();
}

BarsLife::Stay MainWindow::Impl::whatKeepsBars() {
    const PlayerState& player = app.player();
    POINT pointer;
    GetCursorPos(&pointer);
    const HWND below = GetAncestor(WindowFromPoint(pointer), GA_ROOT);
    return {.paused = player.loaded && player.paused,
            .atEnd = player.loaded && player.atEnd,
            .sound = video->sound(),
            .pointerOnBar = life.pointerInside() && onGlass(dips(life.pointer())),
            .pointerOnPanel = below && std::ranges::any_of(panels(), [below](const Panel* p) { return p->isShown() && p->hwnd() == below; }),
            .menu = menusOpen > 0,
            .menuRow = menus->shown(),
            .dragging = bar->controls().interacting(),
            .filesOver = filesOver};
}

void MainWindow::Impl::showPointer() {
    POINT at;
    GetCursorPos(&at);
    const HWND hwnd = window.hwnd();
    if (WindowFromPoint(at) != hwnd) return;
    const LRESULT part = SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(at.x, at.y));
    SendMessageW(hwnd, WM_SETCURSOR, reinterpret_cast<WPARAM>(hwnd), MAKELPARAM(part, WM_MOUSEMOVE));
}

void MainWindow::Impl::setActive(bool active) {
    inFront = active;
    title->setActive(active);
    library->setWindowActive(active);
    showPointer();
}

void MainWindow::Impl::say() {
    const Message& message = app.message();
    if (ways.bare || message.serial == sign->message().serial) return;
    sign->say(message);
    log::write("sign", "text=" + toUtf8(message.text));
}

// ---- places ------------------------------------------------------------------------------------------------------

void MainWindow::places(const PlaceSink& sink) const {
    const Impl& d = *p_;
    if (d.libraryShown) {
        d.library->places(sink);
        d.footer->places(sink);
    } else {
        if (d.app.player().hasVideo) sink("picture", d.video->bounds());
        d.title->places(sink);
        if (d.bar->shown()) d.bar->controls().places(sink);
    }
    d.menus->places(sink);
    d.sign->places(sink);
}

void MainWindow::Impl::logPlaces() {
    if (!log::enabled() || closing || !window.hwnd()) return;
    std::string line = std::format("view={} scale={:.2f}", libraryShown ? "list" : "video", window.scale());
    window.places([&](std::string_view name, Rect r) {
        const RECT px = toPx(r, window.scale());
        line += std::format(" {}={},{},{},{}", name, px.left, px.top, px.right - px.left, px.bottom - px.top);
    });
    if (line == loggedPlaces) return;
    log::write("places", line);
    loggedPlaces = std::move(line);
}

}  // namespace atom
