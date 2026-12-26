// Mouse, keys, menus and files that arrive in the main window.
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <format>
#include <utility>

#include "app/incoming_files.h"
#include "app/main_window_impl.h"
#include "core/log.h"
#include "ui/internal.h"

namespace atom {
namespace {

using namespace ui;

constexpr double kOneBatchMs = 500;

POINT pointIn(LPARAM l) { return {static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))}; }

bool down(int vk) { return GetKeyState(vk) < 0; }

// Ctrl and Alt together are AltGr. Dead accents count as well.
bool writes(WPARAM vk, bool ctrl, bool alt) { return ctrl == alt && MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_CHAR) != 0; }

}  // namespace

// ---- mouse -------------------------------------------------------------------------------------------------------

Point MainWindow::Impl::dips(POINT p) const {
    ScreenToClient(window.hwnd(), &p);
    return {p.x / window.scale(), p.y / window.scale()};
}

CaptionButtons* MainWindow::Impl::captionsOnShow() const { return libraryShown ? library->captions() : title->shown() ? &title->captions() : nullptr; }

bool MainWindow::Impl::onGlass(Point p) const {
    if (menus->shown() && menus->bounds().contains(p)) return true;
    return (title->shown() && title->hitTest(p)) || (bar->shown() && bar->bounds().contains(p));
}

// A touch brings the bars and presses in one moment. What it hits in the title was not on show: it could close the window.
bool MainWindow::Impl::tooEarly(POINT screen) const { return life.justCame() && title->shown() && title->hitTest(dips(screen)); }

LRESULT MainWindow::Impl::hitTest(POINT screen) const {
    const Point at = dips(screen);
    if (frame.fullscreen() || (menus->shown() && menus->bounds().contains(at))) return HTCLIENT;
    if (const CaptionButtons* captions = captionsOnShow(); captions && captions->buttonAt(at) == CaptionButtons::Button::Maximize) return HTMAXBUTTON;
    return (libraryShown ? library->isDragArea(at) : title->isDragArea(at)) ? HTCAPTION : HTCLIENT;
}

void MainWindow::Impl::captionButton(CaptionButtons::Button b) {
    using Button = CaptionButtons::Button;
    if (b == Button::Maximize && frame.fullscreen()) return setFullscreen(false);
    const WPARAM what = b == Button::Close ? SC_CLOSE : b == Button::Minimize ? SC_MINIMIZE : IsZoomed(window.hwnd()) ? SC_RESTORE : SC_MAXIMIZE;
    PostMessageW(window.hwnd(), WM_SYSCOMMAND, what, 0);
}

std::optional<LRESULT> MainWindow::Impl::frameMessage(UINT msg, WPARAM w, LPARAM l) {
    CaptionButtons* captions = msg >= WM_NCMOUSEMOVE && msg <= WM_NCMOUSELEAVE ? captionsOnShow() : nullptr;
    switch (msg) {
    case WM_NCHITTEST:
        return hitTest(pointIn(l));
    case WM_NCMOUSEMOVE: {
        TRACKMOUSEEVENT leave{sizeof leave, TME_LEAVE | TME_NONCLIENT, window.hwnd(), 0};
        TrackMouseEvent(&leave);
        if (captions) captions->maximizeHover(w == HTMAXBUTTON);
        onFrame = true;
        life.pointerAt(pointIn(l));
        break;
    }
    case WM_NCMOUSELEAVE:
        if (captions) captions->maximizeHover(false);
        if (onFrame) life.pointerLeft();                    // else it is in the window already
        break;
    case WM_NCLBUTTONDOWN: case WM_NCLBUTTONDBLCLK:
        if (menus->focused()) showMenuBar(false);
        if (w != HTMAXBUTTON) break;
        if (tooEarly(pointIn(l))) return 0;
        if (captions) captions->maximizePress(true);
        return 0;
    case WM_NCLBUTTONUP:
        if (w != HTMAXBUTTON) break;
        if (captions) captions->maximizePress(false);
        return 0;
    case WM_NCRBUTTONDOWN:                                  // by default Windows would wait for the release and show its own menu
        if (w != HTCAPTION && w != HTMAXBUTTON) break;
        return 0;
    case WM_NCRBUTTONUP:
        if (w != HTCAPTION) break;
        systemMenu(pointIn(l));
        return 0;
    }
    return std::nullopt;
}

std::optional<LRESULT> MainWindow::Impl::mouseMessage(UINT msg, WPARAM, LPARAM l) {
    const auto screen = [&] {
        POINT p = pointIn(l);
        ClientToScreen(window.hwnd(), &p);
        return p;
    };
    switch (msg) {
    case WM_LBUTTONDBLCLK:                                  // the second half of a double click that has changed the view means nothing
        if (std::exchange(libraryAtPress, libraryShown) != libraryShown) return 0;
        [[fallthrough]];
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: {
        libraryAtPress = libraryShown;
        if (msg != WM_RBUTTONDOWN && tooEarly(screen())) return 0;
        const Point at = dips(screen());
        const bool onMenus = menus->shown() && menus->bounds().contains(at);
        picked = libraryShown && !onMenus && !footer->bounds().contains(at);
        if (menus->focused() && !onMenus) showMenuBar(false);
        break;
    }
    case WM_RBUTTONUP:
        if (!onGlass(dips(screen()))) break;
        contextMenu(screen());
        return 0;
    case WM_MOUSEMOVE:
        onFrame = false;
        life.pointerAt(screen());
        break;
    case WM_MOUSELEAVE:                                     // on the way to the title it comes after the first word of the title
        if (!onFrame) life.pointerLeft();
        break;
    case WM_CAPTURECHANGED:                                 // a drag has ended
        life.check();
        break;
    case WM_SETCURSOR:
        if (LOWORD(l) != HTCLIENT || !pointerHidden()) break;
        SetCursor(nullptr);
        return TRUE;
    }
    return std::nullopt;
}

// ---- keys --------------------------------------------------------------------------------------------------------

bool MainWindow::handleKey(const MSG& msg) { return p_->key(msg); }

bool MainWindow::Impl::key(const MSG& msg) {
    const WPARAM vk = msg.wParam;
    if (msg.message == WM_SYSKEYUP && vk == VK_MENU) return !std::exchange(altAlone, false);   // else Windows opens the menu bar after Alt+Enter
    if ((msg.message != WM_KEYDOWN && msg.message != WM_SYSKEYDOWN) || closing) return false;
    altAlone = vk == VK_MENU && msg.message == WM_SYSKEYDOWN;
    if (vk == VK_MENU || vk == VK_CONTROL || vk == VK_SHIFT) return false;
    const bool ctrl = down(VK_CONTROL), shift = down(VK_SHIFT), alt = down(VK_MENU);
    log::write("key", std::format("vk={}{}{}{}", vk, ctrl ? " ctrl=1" : "", shift ? " shift=1" : "", alt ? " alt=1" : ""));
    const HWND from = GetAncestor(msg.hwnd, GA_ROOT);
    if (vk != VK_LEFT && vk != VK_RIGHT) {                  // these two always skip
        if (vk == VK_ESCAPE)
            for (Panel* panel : panels())
                if (panel->isShown() && from == panel->hwnd()) return panel->hide(), true;
        if (from == window.hwnd()) {
            if (menuBarKey(vk) || (!alt && libraryKey(vk, ctrl, shift))) return true;
            if (library->typing() && writes(vk, ctrl, alt)) return false;      // never a command: it comes back as WM_CHAR
        }
    }
    const std::optional<Cmd> cmd = commandForKey(vk, ctrl, shift, alt);
    if (!cmd) return false;
    command(*cmd);
    return true;
}

bool MainWindow::Impl::menuBarKey(WPARAM vk) {
    if (!menus->focused()) return false;
    if (vk == VK_ESCAPE) return showMenuBar(false), true;
    const auto index = vk == VK_DOWN || vk == VK_RETURN ? std::optional<size_t>(0) : menus->byLetter(static_cast<wchar_t>(vk));
    if (index) menus->open(*index);
    return index.has_value();
}

bool MainWindow::Impl::libraryKey(WPARAM vk, bool ctrl, bool shift) {
    if (!libraryShown) return false;
    picked = true;
    if (library->onKey(vk, ctrl, shift)) return true;
    picked = false;
    return false;
}

bool MainWindow::Impl::appCommand(int command_) {
    const PlayerState& player = app.player();
    const bool running = player.loaded && !player.paused && !player.atEnd;
    switch (command_) {
    case APPCOMMAND_MEDIA_PLAY_PAUSE: return command(Cmd::PlayPause), true;
    case APPCOMMAND_MEDIA_PLAY: return running || (command(Cmd::PlayPause), true);
    case APPCOMMAND_MEDIA_PAUSE: return !running || (command(Cmd::PlayPause), true);
    case APPCOMMAND_MEDIA_STOP: return command(Cmd::Stop), true;
    case APPCOMMAND_MEDIA_NEXTTRACK: return command(Cmd::Next), true;
    case APPCOMMAND_MEDIA_PREVIOUSTRACK: return command(Cmd::Previous), true;
    }
    return false;
}

void MainWindow::Impl::command(Cmd cmd) {
    picked = cmd == Cmd::OpenFiles || cmd == Cmd::OpenFolder;
    runCommand(cmd, app, window);
    armTimer();
}

// ---- menus -------------------------------------------------------------------------------------------------------

int MainWindow::Impl::runMenu(const std::function<int()>& menu) {
    ++menusOpen;
    life.check();
    const int choice = menu();
    --menusOpen;
    life.check();
    return choice;
}

void MainWindow::Impl::contextMenu(POINT screen) {
    const std::vector<MenuItem> items = wholeMenu(app, frame.fullscreen(), libraryShown);
    if (const int id = runMenu([&] { return trackMenu(window.hwnd(), screen, items).id; })) command(static_cast<Cmd>(id));
}

void MainWindow::Impl::menuBeside(RECT avoid) {
    if (IsRectEmpty(&avoid)) return contextMenu({avoid.left, avoid.top});
    if (const int id = window.popUp(avoid, wholeMenu(app, frame.fullscreen(), libraryShown))) command(static_cast<Cmd>(id));
}

void MainWindow::Impl::systemMenu(POINT screen) {
    runMenu([&] { return frame.systemMenu(screen), 0; });
}

LRESULT MainWindow::Impl::keyMenu(LPARAM letter) {
    if (letter == ' ') {                                    // below the program's sign
        const RECT at = window.toScreen(libraryShown ? Rect{theme::margin, theme::margin + theme::toolbar, 0, 0} : Rect{theme::glassInset, theme::glassInset + theme::glassTitle, 0, 0});
        systemMenu({at.left, at.top});
        return 0;
    }
    if (frame.fullscreen()) return 0;
    if (!letter) {
        showMenuBar(!menus->focused());
        return 0;
    }
    if (const auto index = menus->byLetter(static_cast<wchar_t>(std::towupper(static_cast<wint_t>(letter))))) {
        showMenuBar(true);
        window.paintNow();
        menus->open(*index);
    }
    return 0;
}

// ---- files -------------------------------------------------------------------------------------------------------

// From a second start of the program. The data is untrusted, and the sender waits for the answer.
bool MainWindow::Impl::receive(const COPYDATASTRUCT& data) {
    if (data.dwData != kOpenFilesCopyData || closing) return false;
    std::vector<std::wstring> paths;
    if (data.lpData) paths = unpackPaths({static_cast<const std::byte*>(data.lpData), data.cbData});
    if (data.cbData && paths.empty()) return false;
    if (IsIconic(window.hwnd())) ShowWindow(window.hwnd(), SW_RESTORE);
    SetForegroundWindow(window.hwnd());
    if (paths.empty()) return true;
    std::ranges::move(paths, std::back_inserter(incoming));
    PostMessageW(window.hwnd(), kIncomingFiles, 0, 0);
    return true;
}

void MainWindow::Impl::playFiles(const std::vector<std::wstring>& paths) {
    if (paths.empty()) return;
    picked = true;
    app.openPaths(paths, App::Open::PlayNow);
}

// Explorer starts the program once for every selected file: the first one plays, the others join the list.
void MainWindow::Impl::playFromExplorer(const std::vector<std::wstring>& paths) {
    if (paths.empty()) return;
    const double now = log::nowMs();
    const bool sameBatch = now - std::exchange(lastBatch, now) < kOneBatchMs && !app.stopped();
    if (!sameBatch) return playFiles(paths);
    picked = false;
    app.openPaths(paths, App::Open::Append);
}

void MainWindow::Impl::dropFiles(POINT screen, const std::vector<std::wstring>& paths) {
    if (!libraryShown || app.stopped()) return playFiles(paths);
    app.openPaths(paths, App::Open::Append, library->dropIndex(dips(screen)));
}

}  // namespace atom
