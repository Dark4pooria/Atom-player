// The real main window on a pretend App (fake_app.cpp).
//   window_preview [--state <name>] [--scale <1.5>] [--log <file>]   interactive, until closed
//   window_preview --shot <file.png> [the same]                      saves a picture and exits
//   window_preview --test [name]                                     behaviour checks; small windows, full screen for a moment
// States: empty, list, video, sound, hud, menu, menubar, narrow, inactive, hover, update, about. Pictures and checks never take the focus.
#include <windows.h>
#include <imm.h>
#include <objbase.h>
#include <shlobj_core.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

#include "app/command_line.h"
#include "app/hud.h"
#include "app/incoming_files.h"
#include "app/main_window.h"
#include "app/title_bar.h"
#include "app/window_frame.h"
#include "capture.h"
#include "check.h"
#include "core/format.h"
#include "core/hardening.h"
#include "core/log.h"
#include "ui/internal.h"
#include "ui/widgets.h"
#include "window_shot.h"

using namespace atom;

namespace {

const std::vector<std::wstring> kFiles{
    L"C:\\Videos\\Harbour at dawn.mkv", L"C:\\Videos\\Family dinner, December.mp4", L"C:\\Videos\\Mountain trip, day 1.mp4",
    L"C:\\Videos\\Mountain trip, day 2.mp4", L"C:\\Videos\\A broken download.avi", L"C:\\Music\\Evening piano.flac",
    L"C:\\Videos\\Lecture 04 - Light and colour.webm", L"C:\\Music\\Rain on the window.mp3", L"C:\\Videos\\Old VHS tape.mpg",
};
constexpr size_t kSound = 5;

// Stands in for the engine's picture: evening sky, sun and hills.
class Picture : public ui::Window {
public:
    bool createIn(HWND host) {
        host_ = host;
        return create({.title = L"", .style = WS_CHILD | WS_DISABLED, .owner = host, .bounds = {0, 0, 16, 9}}) && (ShowWindow(hwnd(), SW_SHOWNOACTIVATE), true);
    }
protected:
    void onPaint(ui::Painter& p, ui::Size s) override {
        using namespace ui;
        p.fill({0, 0, s.w, s.h}, rgb(0x000000));
        const float h = std::min(s.h, s.w * 9 / 16), w = h * 16 / 9;
        const Rect r{(s.w - w) / 2, (s.h - h) / 2, w, h};
        p.pushClip(r);
        p.gradient(r, 0, rgb(0x1B2A49), rgb(0xE08A5B));
        p.circle({r.x + w * 0.68f, r.y + h * 0.6f}, h * 0.09f, rgb(0xFFE2A8));
        for (const auto& [x, y, size, color] : {std::tuple{0.2f, 1.25f, 0.62f, 0x4A3B52u}, {0.8f, 1.35f, 0.7f, 0x3A2E45u}, {0.45f, 1.6f, 0.8f, 0x1E1B2Cu}})
            p.circle({r.x + w * x, r.y + h * y}, h * size, rgb(color));
        p.popClip();
    }
private:
    HWND host_ = nullptr;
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

struct Preview {
    App app;
    MainWindow window{app};
    Hud hud{app, window};
    Picture picture;

    bool open(float scale, bool narrow) {
        Settings& s = app.settings();                                      // the places around the client area are the resize borders
        const int grip = GetSystemMetrics(SM_CXSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
        s.windowX = s.windowY = 60;
        s.windowW = static_cast<int>(std::lround((narrow ? 500 : 960) * scale)) + 2 * grip;
        s.windowH = static_cast<int>(std::lround((narrow ? 330 : 620) * scale)) + grip;
        if (!window.open(L"")) return false;
        if (!picture.createIn(hostOf(window.hwnd()))) return false;
        fitPicture();
        return true;
    }
    void fitPicture() {
        RECT r;
        GetClientRect(hostOf(window.hwnd()), &r);
        SetWindowPos(picture.hwnd(), nullptr, 0, 0, r.right, r.bottom, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    void mouse(HWND to, UINT msg, float x, float y) const {
        PostMessageW(to, msg, 0, MAKELPARAM(std::lround(x * window.scale()), std::lround(y * window.scale())));
    }
    void hoverButtons() {                                                  // right before the picture: Windows soon sees that no pointer is there
        SendMessageW(window.hwnd(), WM_MOUSEMOVE, 0, MAKELPARAM(std::lround(16 * window.scale()), std::lround(14 * window.scale())));
        window.paintNow();
    }
    void enter(const std::wstring& state) {
        SendMessageW(window.hwnd(), WM_ACTIVATEAPP, state != L"inactive", 0);
        if (state == L"empty") return;
        if (state == L"update") {
            auto& status = const_cast<UpdateStatus&>(app.updater().status());
            status.stage = UpdateStatus::Stage::Ready;
            status.newVersion = "1.1.0";
        }
        app.openPaths(kFiles, App::Open::PlayNow);
        app.playIndex(state == L"sound" ? kSound : 2);
        app.seekFraction(0.37, false);
        app.pressAb();
        app.seekFraction(0.62, false);
        app.pressAb();
        app.seekFraction(0.48, false);
        app.setVolume(state == L"narrow" ? 120 : 80);
        if (state == L"list" || state == L"menubar" || state == L"inactive") window.toggleLibrary();
        if (state == L"about") window.showAbout();
        if (state == L"menu") mouse(hostOf(window.hwnd()), WM_RBUTTONUP, 260, 60);
        if (state == L"menubar") mouse(window.hwnd(), WM_LBUTTONDOWN, 90, 40);
        if (state == L"hud" && hud.createFor(window.hwnd())) hud.show();
        test::pump(50);
        fitPicture();
    }
};

#include "window_checks.inl"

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
    std::wstring shot, state = L"video";
    float scale = 0;
    const bool testing = __argc > 1 && std::wstring(__wargv[1]) == L"--test";
    for (int i = 1; i + 1 < __argc && !testing; i += 2) {
        const std::wstring name = __wargv[i];
        if (name == L"--shot") shot = __wargv[i + 1];
        else if (name == L"--state") state = __wargv[i + 1];
        else if (name == L"--scale") scale = std::stof(__wargv[i + 1]);
        else if (name == L"--log") log::open(__wargv[i + 1]);
    }
    if ((testing || !shot.empty()) && !startedWithoutFocus()) return againWithoutFocus();
    if (FAILED(OleInitialize(nullptr))) return 1;
    if (testing) {
        std::string name = "window_preview", filter = __argc > 2 ? toUtf8(__wargv[2]) : "";
        char* arguments[] = {name.data(), filter.data()};
        return test::run(2, arguments);
    }
    ui::forceScale(scale);
    Preview preview;
    if (!preview.open(scale > 0 ? scale : GetDpiForSystem() / 96.0f, state == L"narrow")) return 1;

    if (!shot.empty()) {
        // Menus are modal, so the picture is taken from a timer.
        static std::function<void()> finish;
        finish = [&] {
            if (state == L"hover") preview.hoverButtons();
            const bool saved = save(preview.window.hwnd(), shot);
            SendMessageW(preview.window.hwnd(), WM_CANCELMODE, 0, 0);
            ExitProcess(saved ? 0 : 1);
        };
        SetTimer(nullptr, 0, 900, [](HWND, UINT, UINT_PTR, DWORD) { finish(); });
    }
    preview.enter(state);
    for (MSG msg; GetMessageW(&msg, nullptr, 0, 0) > 0;) {
        if (preview.window.handleKey(msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    OleUninitialize();
    return 0;
}
