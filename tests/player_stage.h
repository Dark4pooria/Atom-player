// What the player tests need around a Player: a small window that never takes the focus, a message loop, a record of the
// events, clips made by FFmpeg and pictures of the window. In Composition the window shows the engine's swap chain itself.
#pragma once
#include <windows.h>
#include <dcomp.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/format.h"
#include "engine/player.h"

#undef small        // the headers of COM make it a type

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "dcomp.lib")

namespace stage {

namespace fs = std::filesystem;
using atom::Drawing;
using atom::Player;
using atom::PlayerEvent;
using atom::PlayerState;
using Clock = std::chrono::steady_clock;

constexpr UINT kNotify = WM_APP + 1;
constexpr int kWidth = 480, kHeight = 270;
inline Drawing way = Drawing::Window;       // asked of every Player from now on: main() runs all tests once for each

inline double msSince(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }

inline fs::path folder() {          // everything the tests write
    static const fs::path path = [] {
        wchar_t exe[1024];
        GetModuleFileNameW(nullptr, exe, 1024);
        const fs::path made = fs::path(exe).parent_path() / "player_test";
        fs::create_directories(made);
        return made;
    }();
    return path;
}

// Runs FFmpeg once per clip and keeps the result for the next run.
inline std::wstring clip(const std::wstring& name, const std::wstring& arguments) {
    const fs::path path = folder() / name;
    if (fs::exists(path)) return path;
    const fs::path part = folder() / (L"part " + name);
    std::wstring line = L"\"" + (fs::path(ATOM_ROOT) / "tools/ffmpeg/bin/ffmpeg.exe").wstring() + L"\" -v error -y " + arguments + L" \"" + part.wstring() + L"\"";
    STARTUPINFOW startup{sizeof startup};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, folder().c_str(), &startup, &process)) return {};
    WaitForSingleObject(process.hProcess, 120'000);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    if (code) return {};
    fs::rename(part, path);
    return path;
}

struct Picture {
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;       // 0x00RRGGBB
    // x and y from 0 to 1. One letter for clear colours, '.' for black, '?' for anything else.
    char at(double x, double y) const {
        const uint32_t p = pixels[static_cast<size_t>(y * (height - 1)) * width + static_cast<size_t>(x * (width - 1))];
        const int r = p >> 16 & 255, g = p >> 8 & 255, b = p & 255;
        const auto high = [](int v) { return v > 170; };
        const auto low = [](int v) { return v < 85; };
        if (high(r) && high(g) && high(b)) return 'W';
        if (high(r) && low(g) && low(b)) return 'R';
        if (low(r) && high(g) && low(b)) return 'G';
        if (low(r) && low(g) && high(b)) return 'B';
        if (low(r) && low(g) && low(b)) return '.';
        return '?';
    }
    // Around the middle: top left, top right, bottom left, bottom right. Inside an upright picture too.
    std::string corners() const { return {at(.44, .3), at(.56, .3), at(.44, .7), at(.56, .7)}; }
};

class Stage {
public:
    struct Happened { PlayerEvent type; std::wstring text; double ms; double position; };

    explicit Stage(int width = kWidth, int height = kHeight, const std::wstring& logFile = {}, const std::function<void(Player&)>& before = {}) {
        static const ATOM windowClass = [] {
            WNDCLASSW c{};
            c.lpfnWndProc = procedure;
            c.hInstance = GetModuleHandleW(nullptr);
            c.lpszClassName = L"AtomPlayerTest";
            c.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
            return RegisterClassW(&c);
        }();
        const RECT screen{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, MAKEINTATOM(windowClass), L"Atom Player test", WS_POPUP | WS_CLIPCHILDREN,
                                 screen.right - width - 8, screen.bottom - height - 60, width, height, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        host = CreateWindowExW(0, MAKEINTATOM(windowClass), L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, width, height, window, nullptr, GetModuleHandleW(nullptr), nullptr);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        ShowWindow(window, SW_SHOWNOACTIVATE);
        if (way == Drawing::Composition) setTheStage();
        owned = std::make_unique<Player>();
        if (before) before(player());
        begin = Clock::now();
        player().start(host, window, kNotify, [this](PlayerEvent type, const std::wstring& text) {
            events.push_back({type, text, msSince(begin), player().state().position});
            if (type == PlayerEvent::PictureChanged) showPicture(player().picture());
            if (onEvent) onEvent(type);
        }, logFile, way);
        startMs = msSince(begin);
    }

    // Runs the message loop until done() or the time is over. Returns done().
    bool wait(const std::function<bool()>& done, int timeoutMs = 10'000) {
        const auto start = Clock::now();
        while (!done()) {
            const double left = timeoutMs - msSince(start);
            if (left <= 0) return false;
            MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(std::min(left, 20.0)), QS_ALLINPUT);
            MSG message;
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        }
        return true;
    }
    void run(int ms) { wait([] { return false; }, ms); }

    int count(PlayerEvent type) const { return static_cast<int>(std::ranges::count(events, type, &Happened::type)); }
    const Happened* last(PlayerEvent type) const {
        for (size_t i = events.size(); i--;)
            if (events[i].type == type) return &events[i];
        return nullptr;
    }
    bool waitFor(PlayerEvent type, int timeoutMs = 10'000) {      // the first one after the last clear()
        return wait([&] { return count(type) > 0; }, timeoutMs);
    }
    void clear() { events.clear(); }

    // Loads and waits until the file plays.
    bool open(const std::wstring& path) {
        clear();
        player().load(path);
        return wait([&] { return count(PlayerEvent::FileFailed) || count(PlayerEvent::StartFailed) || count(PlayerEvent::PlaybackRestart); }) &&
               count(PlayerEvent::PlaybackRestart) > 0;
    }
    bool seek(double seconds, bool exact = true) {
        clear();
        player().seek(seconds, exact);
        return waitFor(PlayerEvent::PlaybackRestart);
    }

    // Only this window, even when another one covers it.
    Picture capture() {
        RECT r;
        GetClientRect(window, &r);
        Picture picture{r.right, r.bottom, std::vector<uint32_t>(static_cast<size_t>(r.right) * r.bottom)};
        BITMAPINFO info{{sizeof(BITMAPINFOHEADER), r.right, -r.bottom, 1, 32, BI_RGB}};
        void* bits = nullptr;
        const HDC dc = CreateCompatibleDC(nullptr);
        const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        const HGDIOBJ before = SelectObject(dc, bitmap);
        PrintWindow(window, dc, PW_RENDERFULLCONTENT);
        GdiFlush();
        memcpy(picture.pixels.data(), bits, picture.pixels.size() * 4);
        SelectObject(dc, before);
        DeleteObject(bitmap);
        DeleteDC(dc);
        return picture;
    }
    // The four quarters of the picture as soon as they are as expected, else what they are in the end.
    std::string corners(const std::string& expected) {
        std::string seen;
        wait([&] { return (seen = capture().corners()) == expected; }, 3000);
        return seen;
    }

    HWND window = nullptr, host = nullptr;
    Clock::time_point begin;
    double startMs = 0;
    std::vector<double> pumpMs;                 // how long every pump() took
    std::vector<Happened> events;
    std::function<void(PlayerEvent)> onEvent;
    std::vector<UINT> input;                    // mouse and key messages that reached the host

    Player& player() { return *owned; }
    const PlayerState& state() { return owned->state(); }

    double shutDown() {                         // returns how long ~Player() took
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);        // a late notification finds nobody
        showPicture(nullptr);
        const auto start = Clock::now();
        owned.reset();
        const double ms = msSince(start);
        DestroyWindow(window);
        window = nullptr;
        return ms;
    }
    ~Stage() { if (window) shutDown(); }

    void showPicture(IDXGISwapChain* chain) {
        if (!visual) return;
        visual->SetContent(chain);
        composition->Commit();
    }

private:
    std::unique_ptr<Player> owned;
    Microsoft::WRL::ComPtr<IDCompositionDevice> composition;
    Microsoft::WRL::ComPtr<IDCompositionTarget> target;
    Microsoft::WRL::ComPtr<IDCompositionVisual> visual;     // above the host, which is empty then

    void setTheStage() {
        if (FAILED(DCompositionCreateDevice(nullptr, IID_PPV_ARGS(&composition))) || FAILED(composition->CreateTargetForHwnd(window, TRUE, &target)) ||
            FAILED(composition->CreateVisual(&visual))) return;
        target->SetRoot(visual.Get());
        composition->Commit();
    }

    static LRESULT CALLBACK procedure(HWND w, UINT message, WPARAM wParam, LPARAM lParam) {
        if (auto* self = reinterpret_cast<Stage*>(GetWindowLongPtrW(GetAncestor(w, GA_ROOT), GWLP_USERDATA))) {
            if (message == kNotify) {
                const auto start = Clock::now();
                self->player().pump();
                self->pumpMs.push_back(msSince(start));
                return 0;
            }
            if ((message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) || (message >= WM_KEYFIRST && message <= WM_KEYLAST)) self->input.push_back(message);
        }
        return DefWindowProcW(w, message, wParam, lParam);
    }
};

}  // namespace stage
