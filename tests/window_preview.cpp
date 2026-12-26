// The real main window on a pretend App (fake_app.cpp) with a pretend film.
//   window_preview [--state <name>] [--scale <1.5>] [--size <680x410>] [--log <file>]   interactive, until closed
//   window_preview --shot <file.png> [the same]                saves a picture and exits
//   window_preview --pictures <folder>                         every state at 100, 150 and 200 %
//   window_preview --test [name]                               behaviour checks; small windows, full screen for a moment
// States: see kStates. solid- before a state: glass without a blur; engine- before it: the engine's own window. Pictures and checks never take the
// focus.
#include <windows.h>
#include <imm.h>
#include <objbase.h>
#include <commctrl.h>
#include <shlobj_core.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <thread>

#include "app/command_line.h"
#include "app/incoming_files.h"
#include "app/main_window.h"
#include "app/picture_watch.h"
#include "app/window_frame.h"
#include "check.h"
#include "core/format.h"
#include "core/hardening.h"
#include "core/log.h"
#include "fake_app.h"
#include "ui/internal.h"
#include "ui/layer.h"
#include "ui/panel.h"
#include "ui/widgets.h"
#include "window_shot.h"
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

using namespace atom;

namespace {

namespace scene {
using namespace ui;
#include "glass_scene.inl"
#include "lake.inl"
}  // namespace scene
using scene::difference, scene::hex, scene::pump;           // the first two for CHECK_COLOR

// Those of the approved picture, with their lengths.
struct Known { const wchar_t* path; double seconds; };
constexpr Known kKnown[] = {
    {L"C:\\Videos\\Evening at the lake.mkv", 754}, {L"C:\\Videos\\Moonrise.mp4", 1325}, {L"C:\\Videos\\Harbour walk.mov", 187},
    {L"C:\\Videos\\Night train to the coast.mp4", 412}, {L"C:\\Videos\\Northern lights, take 2.mp4", 96}, {L"C:\\Music\\Birdsong.flac", 221},
    {L"C:\\Music\\Rain on the roof.mp3", 344}, {L"C:\\Videos\\Summer 2026.mp4", 263},
};
constexpr size_t kSound = 5;
const std::vector<std::wstring> kFiles = [] {
    std::vector<std::wstring> paths;
    for (const Known& file : kKnown) paths.push_back(file.path);
    return paths;
}();

// Stands in for the engine's own window.
class Picture : public ui::Window {
public:
    bool createIn(HWND host) {
        return create({.title = L"", .style = WS_CHILD | WS_DISABLED, .owner = host, .bounds = {0, 0, 16, 9}}) && (ShowWindow(hwnd(), SW_SHOWNOACTIVATE), true);
    }
protected:
    void onPaint(ui::Painter& p, ui::Size s) override {
        p.gradient({0, 0, s.w, s.h * 0.65f}, 0, ui::rgb(0x35364A), ui::rgb(0xF3AE6C));
        p.gradient({0, s.h * 0.65f, s.w, s.h * 0.35f}, 0, ui::rgb(0xC08C68), ui::rgb(0x262639));
    }
};

HWND hostOf(HWND main) { return FindWindowExW(main, nullptr, L"AtomPlayer.Video", nullptr); }

// Windows of this thread that lie over the main window, back to front.
std::vector<HWND> floating(HWND main) {
    std::vector<HWND> found;
    EnumThreadWindows(GetCurrentThreadId(), [](HWND hwnd, LPARAM list) -> BOOL {
        if (IsWindowVisible(hwnd)) reinterpret_cast<std::vector<HWND>*>(list)->push_back(hwnd);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&found));
    std::erase(found, main);
    std::ranges::reverse(found);
    return found;
}

bool save(HWND main, const std::wstring& path) {
    RECT area;
    GetClientRect(main, &area);
    MapWindowPoints(main, nullptr, reinterpret_cast<POINT*>(&area), 2);
    const std::vector<HWND> above = floating(main);
    for (const HWND hwnd : above) {                                        // menus and panels may hang over the edge
        RECT r, both;
        GetWindowRect(hwnd, &r);
        UnionRect(&both, &area, &r);
        area = both;
    }
    test::Shot shot = test::crop(test::shoot(main), area);
    for (const HWND hwnd : above) test::layOver(shot, test::shoot(hwnd));
    return test::savePng(shot, path);
}

using Ways = MainWindow::Ways;

struct Preview {
    App app;
    MainWindow window;
    Picture picture;
    std::optional<scene::Film> film;
    std::optional<uint32_t> plain;                          // the film in one colour instead of the lake
    std::optional<uint32_t> right;                          // and its right half in another
    int frameMs = 0;                                        // how long after its new size the engine shows the first frame in it
    double frameAt = 0;

    explicit Preview(Ways ways = {}) : window(app, ways) {
        fakeEngine = {};
        fakeEngine.onSize = [this](SIZE size) { return drawFilm(size); };
    }
    ~Preview() { fakeEngine = {}; }

    IDXGISwapChain* drawFilm(SIZE size) {
        if (size.cx <= 0 || size.cy <= 0) return nullptr;
        if (!film) film.emplace(size.cx, size.cy);
        if (frameMs) showFrame();                           // the last one in the old size
        film->resize(size.cx, size.cy);
        frameAt = log::nowMs() + frameMs;
        if (!frameMs) showFrame();
        return film->chain();
    }
    void showFrame() {
        const RECT all = film->all();
        frameAt = 0;
        if (!plain) return film->show(scene::lakeOf(all.right, all.bottom));
        film->show([&](int x, int) { return right && x >= all.right / 2 ? *right : *plain; });
    }
    void lateFrame() { if (frameAt && log::nowMs() >= frameAt) showFrame(); }
    bool open(float scale, SIZE dips) {
        Settings& s = app.settings();                       // the places around the client area are the resize borders
        const int grip = GetSystemMetrics(SM_CXSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
        s.windowX = s.windowY = 60;
        s.windowW = static_cast<int>(std::lround(dips.cx * scale)) + 2 * grip;
        s.windowH = static_cast<int>(std::lround(dips.cy * scale)) + grip;
        return window.open(L"") && picture.createIn(hostOf(window.hwnd())) && fitPicture();
    }
    bool fitPicture() {
        RECT r;
        GetClientRect(hostOf(window.hwnd()), &r);
        return SetWindowPos(picture.hwnd(), nullptr, 0, 0, r.right, r.bottom, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    std::optional<ui::Rect> find(std::string_view name) const {
        std::optional<ui::Rect> found;
        window.places([&](std::string_view n, ui::Rect r) { if (n == name) found = r; });
        return found;
    }
    ui::Rect place(std::string_view name) const {
        const std::optional<ui::Rect> found = find(name);
        if (!found) test::fail(__FILE__, __LINE__, "not on show: " + std::string(name));
        return found.value_or(ui::Rect{});
    }
    ui::Point middle(std::string_view name) const {
        const ui::Rect r = place(name);
        return {r.x + r.w / 2, r.y + r.h / 2};
    }
    LPARAM px(ui::Point p) const { return MAKELPARAM(std::lround(p.x * window.scale()), std::lround(p.y * window.scale())); }
    void hover(ui::Point p) const { SendMessageW(window.hwnd(), WM_MOUSEMOVE, 0, px(p)); }
    PlayerState& player() { return const_cast<PlayerState&>(app.player()); }
    void lengths() { for (size_t i = 0; i < std::size(kKnown); ++i) if (i < app.playlist().size()) const_cast<Playlist&>(app.playlist()).setDuration(app.playlist().at(i).id, kKnown[i].seconds); }
    void playAt(size_t index, double second) {              // stands still there, shown as playing
        app.playIndex(index);
        lengths();
        player().duration = kKnown[index].seconds;
        player().speed = 0;
        app.seekFraction(second / kKnown[index].seconds, false);
    }
};

// ---- states ----------------------------------------------------------------------------------------------------

struct State { const wchar_t* name; SIZE size; };
constexpr State kStates[] = {
    {L"list", {680, 500}}, {L"video", {680, 410}}, {L"empty", {680, 500}}, {L"sound", {680, 410}}, {L"sound-list", {680, 500}}, {L"menu", {680, 500}}, {L"menu-video", {680, 410}},
    {L"menubar", {680, 500}}, {L"menubar-video", {680, 410}}, {L"inactive", {680, 500}}, {L"inactive-video", {680, 410}}, {L"small", {480, 320}}, {L"small-video", {480, 320}},
    {L"wide", {1200, 760}}, {L"wide-video", {1200, 760}}, {L"panel", {680, 410}}, {L"panel-list", {680, 500}}, {L"about", {680, 500}}, {L"update", {960, 620}}, {L"update-video", {960, 620}},
    {L"maximized", {960, 620}}, {L"maximized-video", {960, 620}}, {L"full", {960, 620}},
    {L"solid-list", {680, 500}}, {L"solid-video", {680, 410}}, {L"solid-menubar-video", {680, 410}}, {L"engine-list", {680, 500}}, {L"engine-video", {680, 410}}, {L"engine-panel", {680, 410}},
    {L"engine-sound", {680, 410}}, {L"engine-full", {960, 620}},
};

SIZE sizeOf(const std::wstring& state) {
    for (const State& known : kStates) if (state == known.name) return known.size;
    return {960, 620};
}

std::wstring plainName(const std::wstring& state) {
    for (const std::wstring before : {L"solid-", L"engine-"}) if (state.starts_with(before)) return state.substr(before.size());
    return state;
}

void enter(Preview& p, const std::wstring& full) {
    const std::wstring state = plainName(full);
    const auto has = [&](const wchar_t* word) { return state.find(word) != std::wstring::npos; };
    const HWND hwnd = p.window.hwnd();
    ui::forceGlass(!full.starts_with(L"solid-"));
    SendMessageW(hwnd, WM_ACTIVATEAPP, !has(L"inactive"), 0);
    if (has(L"maximized")) ShowWindow(hwnd, SW_SHOWMAXIMIZED);
    if (state == L"empty") return;
    if (has(L"update")) {
        auto& status = const_cast<UpdateStatus&>(p.app.updater().status());
        status.stage = UpdateStatus::Stage::Ready;
        status.newVersion = "2.1.0";
    }
    const bool video = has(L"video") || state == L"full" || state == L"sound" || state == L"panel";
    p.app.setRepeat(RepeatMode::All);
    p.app.openPaths(kFiles, App::Open::PlayNow);
    p.app.setVolume(video ? 75 : 60);
    if (has(L"sound")) p.playAt(kSound, 83);
    else if (!video) p.playAt(1, 602);
    else {
        p.playAt(0, 215);
        p.app.pressAb();
        p.app.seekFraction(420.0 / 754, false);
        p.app.pressAb();
        p.app.seekFraction(285.0 / 754, false);
        if (state == L"video" || state == L"panel" || state == L"full" || state == L"small-video") p.app.skip(10);
    }
    if (!video) p.window.toggleLibrary();
    if (state == L"full") p.window.toggleFullscreen();
    if (has(L"about")) p.window.showAbout();
    if (has(L"panel")) p.window.toggleAudioEffects();
    if (has(L"menubar")) {
        PostMessageW(hwnd, WM_SYSKEYDOWN, VK_MENU, KF_ALTDOWN << 16 | 1);
        PostMessageW(hwnd, WM_SYSKEYUP, VK_MENU, 0xC0000001);
    } else if (has(L"menu")) {
        const LPARAM at = p.px(video ? ui::Point{260, 160} : p.middle("menu"));
        PostMessageW(hwnd, video ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, video ? MK_RBUTTON : MK_LBUTTON, at);
        PostMessageW(hwnd, video ? WM_RBUTTONUP : WM_LBUTTONUP, 0, at);
    }
}

// Menus are modal, so the picture is taken from a timer.
int takePicture(const std::wstring& state, float scale, SIZE dips, const std::wstring& path) {
    static std::function<void()> finish;
    static bool done, saved;
    ui::forceScale(scale);
    Preview p({.engineWindow = state.starts_with(L"engine-")});
    if (!p.open(scale > 0 ? scale : GetDpiForSystem() / 96.0f, dips)) return 1;
    for (MSG quit; PeekMessageW(&quit, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE);) {}       // of the window before
    done = saved = false;
    finish = [&] {
        p.fitPicture();
        p.window.paintNow();
        saved = save(p.window.hwnd(), path);
        SendMessageW(p.window.hwnd(), WM_CANCELMODE, 0, 0);
        done = true;
    };
    SetTimer(nullptr, 0, 900, [](HWND, UINT, UINT_PTR id, DWORD) {
        KillTimer(nullptr, id);
        finish();
    });
    enter(p, state);
    for (MSG msg; !done && GetMessageW(&msg, nullptr, 0, 0) > 0;) {
        if (p.window.handleKey(msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    ui::forceGlass(std::nullopt);
    return saved ? 0 : 1;
}

int takePictures(const std::filesystem::path& folder) {
    std::filesystem::create_directories(folder);
    int bad = 0;
    for (const float scale : {1.0f, 1.5f, 2.0f})
        for (const State& state : kStates) bad += takePicture(state.name, scale, state.size, (folder / (std::wstring(state.name) + L"-" + std::to_wstring(std::lround(scale * 100)) + L".png")).wstring());
    return bad != 0;
}

#include "window_checks.inl"
#include "window_view_checks.inl"

// The first window of a process takes the focus unless its starter says otherwise. So this one starts itself once more.
int againWithoutFocus() {
    STARTUPINFOW start{sizeof start};
    start.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
    start.wShowWindow = SW_SHOWNOACTIVATE;
    start.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, GetCommandLineW(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &start, &process)) return 1;
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return static_cast<int>(code);
}

bool startedWithoutFocus() {
    STARTUPINFOW start{sizeof start};
    GetStartupInfoW(&start);
    return (start.dwFlags & STARTF_USESHOWWINDOW) && start.wShowWindow == SW_SHOWNOACTIVATE;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    hardenProcess();
    std::wstring shot, pictures, state = L"video";
    float scale = 0;
    std::optional<SIZE> size;
    const bool testing = __argc > 1 && std::wstring(__wargv[1]) == L"--test";
    for (int i = 1; i + 1 < __argc && !testing; i += 2) {
        const std::wstring name = __wargv[i], value = __wargv[i + 1];
        if (name == L"--shot") shot = value;
        else if (name == L"--pictures") pictures = value;
        else if (name == L"--state") state = value;
        else if (name == L"--scale") scale = std::stof(value);
        else if (name == L"--size") size = {std::stoi(value), std::stoi(value.substr(value.find(L'x') + 1))};
        else if (name == L"--log") log::open(value);
    }
    if ((testing || !shot.empty() || !pictures.empty()) && !startedWithoutFocus()) return againWithoutFocus();
    if (FAILED(OleInitialize(nullptr))) return 1;
    if (testing) {
        std::string name = "window_preview", filter = __argc > 2 ? toUtf8(__wargv[2]) : "";
        char* arguments[] = {name.data(), filter.data()};
        return test::run(2, arguments);
    }
    if (!pictures.empty()) return takePictures(pictures);
    const SIZE dips = size.value_or(sizeOf(state));
    if (!shot.empty()) return takePicture(state, scale, dips, shot);
    {
        ui::forceScale(scale);
        Preview preview({.engineWindow = state.starts_with(L"engine-")});
        if (!preview.open(scale > 0 ? scale : GetDpiForSystem() / 96.0f, dips)) return 1;
        enter(preview, state);
        for (MSG msg; GetMessageW(&msg, nullptr, 0, 0) > 0;) {
            if (preview.window.handleKey(msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    OleUninitialize();
    return 0;
}
