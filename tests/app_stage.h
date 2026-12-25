// The real App with the real engine in a small window that never takes the focus. The window does for it what the main
// window does: passes messages on and calls onTimer(). What the App writes to its log is read back line by line.
#pragma once
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "app/app.h"
#include "check.h"
#include "core/format.h"
#include "core/log.h"

namespace stage {

namespace fs = std::filesystem;
using atom::App;

constexpr UINT kPlayerNews = WM_APP + 1, kUpdaterNews = WM_APP + 2;
constexpr double kFrame = 1 / 30.0 + 0.001;

inline fs::path media() {                       // made by tests/make_media.py
    wchar_t path[1024];
    const DWORD length = GetEnvironmentVariableW(L"ATOM_MEDIA", path, 1024);
    return length && length < 1024 ? fs::path(path) : fs::path();
}

inline fs::path scratch() {                     // everything the tests write
    static const fs::path path = [] {
        const fs::path made = fs::temp_directory_path() / ("atom-app-tests-" + std::to_string(GetCurrentProcessId()));
        fs::create_directories(made / "data");
        return made;
    }();
    return path;
}

// "skip delta=10 target=52.500", without the time in front.
struct Line {
    std::string text;
    bool is(std::string_view tag) const { return text.starts_with(tag) && (text.size() == tag.size() || text[tag.size()] == ' '); }
    std::string field(const std::string& name) const {
        const size_t at = text.find(" " + name + "=");
        if (at == text.npos) return {};
        const size_t from = at + name.size() + 2;
        return name == "file" ? text.substr(from) : text.substr(from, text.find(' ', from) - from);
    }
    double number(const std::string& name) const {
        const std::string value = field(name);
        return value.empty() ? NAN : std::stod(value);
    }
};

class Stage {
public:
    explicit Stage(atom::Drawing drawing = way) {
        static const ATOM windowClass = [] {
            WNDCLASSW c{};
            c.lpfnWndProc = procedure;
            c.hInstance = GetModuleHandleW(nullptr);
            c.lpszClassName = L"AtomPlayerAppTest";
            c.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
            return RegisterClassW(&c);
        }();
        constexpr int kWidth = 480, kHeight = 270;
        window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, MAKEINTATOM(windowClass), L"Atom Player test", WS_POPUP | WS_CLIPCHILDREN,
                                 GetSystemMetrics(SM_CXSCREEN) - kWidth - 8, GetSystemMetrics(SM_CYSCREEN) - kHeight - 60, kWidth, kHeight,
                                 nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        const HWND host = CreateWindowExW(0, MAKEINTATOM(windowClass), L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, kWidth, kHeight,
                                          window, nullptr, GetModuleHandleW(nullptr), nullptr);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        ShowWindow(window, SW_SHOWNOACTIVATE);
        atom::log::open((scratch() / "log.txt").wstring());
        app.subscribe([this](uint32_t changes) {
            all |= changes;
            shown.push_back(app.displayPosition());
            if (changes & atom::kMessage) messages.push_back(app.message());
        });
        app.start(host, window, kPlayerNews, kUpdaterNews, L"http://127.0.0.1:9/nobody", updateKeys, drawing, {kWidth, kHeight});       // never asks the real server
    }
    ~Stage() { if (window) shutDown(); }

    double shutDown() {                         // returns how long it took
        const double start = atom::log::nowMs();
        app.shutdown();
        const double ms = atom::log::nowMs() - start;
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        DestroyWindow(window);
        window = nullptr;
        return ms;
    }

    // Handles messages until done() or the time is over. Returns done().
    bool wait(const std::function<bool()>& done, int timeoutMs = 10'000) {
        const double end = atom::log::nowMs() + timeoutMs;
        while (!done()) {
            const double now = atom::log::nowMs();
            if (now >= end) return false;
            const std::optional<double> timer = app.nextTimerMs();
            if (timer && now >= *timer) app.onTimer();
            const double left = std::min({end - now, 10.0, timer ? std::max(*timer - now, 1.0) : 10.0});
            MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(std::ceil(left)), QS_ALLINPUT);
            MSG message;
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        }
        return true;
    }
    void run(int ms) { wait([] { return false; }, ms); }

    // ---- files ----
    static bool hasClips() {
        static const bool there = fs::exists(media() / "media.json");
        return there;
    }
    static std::wstring clip(const char* name) {                // a test that asks for one is skipped without them
        if (!hasClips()) throw atom::test::Skip{};
        return (media() / fs::path(atom::fromUtf8(name))).make_preferred().wstring();
    }
    void open(std::initializer_list<const char*> names, App::Open how = App::Open::PlayNow) {
        std::vector<std::wstring> paths;
        for (const char* name : names) paths.push_back(clip(name));
        app.openPaths(paths, how);
    }
    bool play(std::initializer_list<const char*> names) {       // until the first picture is there
        mark();
        open(names);
        return wait([this] { return count("restart") > 0; });
    }
    bool playPausedAt(std::initializer_list<const char*> names, double seconds) {
        if (!play(names)) return false;
        app.togglePlay();
        return goTo(seconds);
    }
    bool goTo(double seconds) {
        app.seekFraction(seconds / app.player().duration, false);
        return settle() && std::abs(app.player().position - seconds) < kFrame;
    }
    // Until no jump is on its way and the paused engine has reported where it is.
    bool settle() {
        const bool done = wait([this] { return !app.nextTimerMs(); });
        run(60);
        return done;
    }

    // ---- log ----
    void mark() {
        from = static_cast<size_t>(fs::file_size(scratch() / "log.txt"));
        all = 0;
        shown.clear();
        messages.clear();
    }
    std::vector<Line> lines(std::string_view tag) const {
        std::ifstream file(scratch() / "log.txt", std::ios::binary);
        file.seekg(static_cast<std::streamoff>(from));
        std::vector<Line> found;
        for (std::string text; std::getline(file, text);)
            if (Line line{text.substr(text.find(' ') + 1)}; line.is(tag)) found.push_back(std::move(line));
        return found;
    }
    size_t count(std::string_view tag) const { return lines(tag).size(); }
    Line last(std::string_view tag) const {
        const std::vector<Line> found = lines(tag);
        return found.empty() ? Line{} : found.back();
    }
    size_t playing() const { return app.playlist().current(); }

    inline static std::span<const atom::PublicKey> updateKeys;  // for the next one
    inline static atom::Drawing way = atom::Drawing::Composition;       // as the main window; nobody looks at the picture here

    App app;
    HWND window = nullptr;
    uint32_t all = 0;                           // every change reported since mark()
    std::vector<double> shown;                  // the position at each of them
    std::vector<atom::Message> messages;        // since mark()
private:
    size_t from = 0;                            // where mark() was in the log

    static LRESULT CALLBACK procedure(HWND w, UINT message, WPARAM wParam, LPARAM lParam) {
        if (auto* self = reinterpret_cast<Stage*>(GetWindowLongPtrW(GetAncestor(w, GA_ROOT), GWLP_USERDATA))) {
            if (message == kPlayerNews) return self->app.onPlayerMessage(), 0;
            if (message == kUpdaterNews) return self->app.onUpdaterMessage(), 0;
        }
        return DefWindowProcW(w, message, wParam, lParam);
    }
};

}  // namespace stage
