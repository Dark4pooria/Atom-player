// Keys, menus and files that arrive in the main window.
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <format>
#include <numeric>
#include <utility>

#include "app/incoming_files.h"
#include "app/main_window_impl.h"
#include "core/log.h"
#include "ui/menu.h"

namespace atom {
namespace {

using namespace ui;

constexpr double kOneBatchMs = 500;

bool down(int vk) { return GetKeyState(vk) < 0; }

// The letter a key message stands for, if it makes one. Takes it out of the queue, as it is used here.
std::optional<wchar_t> letterOf(const MSG& key) {
    MSG letter;
    if (!TranslateMessage(&key) || !PeekMessageW(&letter, key.hwnd, WM_CHAR, WM_CHAR, PM_REMOVE)) return std::nullopt;
    return static_cast<wchar_t>(letter.wParam);
}

}  // namespace

// ---- keys --------------------------------------------------------------------------------------------------------

bool MainWindow::handleKey(const MSG& msg) { return p_->key(msg); }

bool MainWindow::Impl::key(const MSG& msg) {
    const WPARAM vk = msg.wParam;
    if (msg.message == WM_SYSKEYUP && vk == VK_MENU) return !std::exchange(altAlone, false);   // else Windows opens the menu bar after Alt+Enter
    if ((msg.message != WM_KEYDOWN && msg.message != WM_SYSKEYDOWN) || closing) return false;
    altAlone = vk == VK_MENU && msg.message == WM_SYSKEYDOWN;
    if (vk == VK_MENU || vk == VK_CONTROL || vk == VK_SHIFT) return false;
    log::write("key", std::format("vk={}", vk));

    const bool ctrl = down(VK_CONTROL), shift = down(VK_SHIFT), alt = down(VK_MENU);
    const HWND from = GetAncestor(msg.hwnd, GA_ROOT);
    if (vk != VK_LEFT && vk != VK_RIGHT) {                  // these two always skip
        if (vk == VK_ESCAPE)
            for (Panel* panel : std::initializer_list<Panel*>{&about, &audioEffects, &videoEffects})
                if (panel->isShown() && from == panel->hwnd()) return panel->hide(), true;
        if (from == window.hwnd() && (menuBarKey(vk) || libraryKey(msg, ctrl, shift, alt))) return true;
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

bool MainWindow::Impl::libraryKey(const MSG& msg, bool ctrl, bool shift, bool alt) {
    if (!libraryShown || alt) return false;
    picked = true;
    if (library->onKey(msg.wParam, ctrl, shift)) return true;
    picked = false;
    if (ctrl) return false;
    const auto letter = letterOf(msg);
    return letter && library->onChar(*letter);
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

void MainWindow::Impl::contextMenu(POINT screen) {
    if (frame.fullscreen()) hud.pointerAt(screen);
    std::vector<MenuItem> items;
    for (MenuGroup& group : buildMenus(app, frame.fullscreen(), libraryShown))
        items.push_back({.text = std::move(group.title), .children = std::move(group.items)});
    if (const int id = trackMenu(window.hwnd(), screen, items).id) command(static_cast<Cmd>(id));
}

LRESULT MainWindow::Impl::keyMenu(LPARAM letter) {
    if (letter == ' ') {
        const RECT at = window.toScreen({0, title->visible() ? title->bounds().bottom() : 0, 0, 0});
        frame.systemMenu({at.left, at.top});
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
    ScreenToClient(window.hwnd(), &screen);
    const size_t before = library->dropIndex({screen.x / window.scale(), screen.y / window.scale()}), count = app.playlist().size();
    app.openPaths(paths, App::Open::Append);
    std::vector<size_t> added(app.playlist().size() - count);
    std::iota(added.begin(), added.end(), count);
    if (before < count && !added.empty()) app.moveItems(std::move(added), before);
}

}  // namespace atom
