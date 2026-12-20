// The library and the effects panels on a pretend App (fake_app.cpp), with sample files. Never takes the focus.
//   app_preview [--state <name>] [--scale <1.5>] [--size <960x532>]   interactive, until closed
//   app_preview --shot <file.png> [the same]                          saves a picture and exits
//   app_preview --test [name]                                         behaviour checks on hidden windows
//   --files <folder>                                                  where to put the sample files; their sizes are right on NTFS only
// States: empty, list, folder[-inside|-empty], search[-none], drop, drop-empty, drop-folder, video-effects[-1|-2|-off], audio-effects[-1|-off]
// (a number is the tab; off: without a video, or with the equalizer switched off).
#include <cstdio>
#include <map>
#include "app/app.h"
#include "app/commands.h"
#include "app/effects_panels.h"
#include "app/folder_reader.h"
#include "app/library_view.h"
#include "app/name_filter.h"
#include "app/user_folders.h"
#include "capture.h"
#include "check.h"
#include "core/format.h"
#include "ui/internal.h"
#include <winioctl.h>

using namespace atom;

namespace {

const std::vector<std::wstring> kSampleFiles{
    L"C:\\Videos\\Harbour at dawn.mkv", L"C:\\Videos\\Family dinner, December.mp4", L"C:\\Videos\\Mountain trip, day 1.mp4", L"C:\\Videos\\Mountain trip, day 2.mp4",
    L"C:\\Videos\\Mountain trip, day 10.mp4", L"C:\\Videos\\A broken download.avi", L"C:\\Music\\Evening piano.flac", L"C:\\Videos\\Lecture 04 - Light and colour.webm",
    L"C:\\Videos\\A very long name that goes on and on until it no longer fits into its column, take 3, final cut.mov", L"C:\\Music\\Rain on the window.mp3",
    L"C:\\Videos\\Old VHS tape.mpg", L"C:\\Videos\\Birthday.m2ts",
};

// Sample files with a size but no content: no real folder of the user ever shows up in a picture.
void makeFile(const std::wstring& path, uint64_t size) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD unused = 0;
    const bool sparse = DeviceIoControl(file, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &unused, nullptr);
    LARGE_INTEGER end;
    end.QuadPart = static_cast<LONGLONG>(sparse ? size : size >> 20);          // exFAT would really take the space
    SetFilePointerEx(file, end, nullptr, FILE_BEGIN);
    SetEndOfFile(file);
    CloseHandle(file);
}

std::wstring sampleRoot;

std::wstring sampleFolders(std::wstring root) {
    if (root.empty()) {
        root.resize(MAX_PATH);
        root.resize(GetModuleFileNameW(nullptr, root.data(), MAX_PATH));
        root.resize(root.rfind(L'\\'));
        root += L"\\preview-files";
    }
    for (const wchar_t* folder : {L"", L"\\Videos", L"\\Videos\\Holidays", L"\\Videos\\Holidays\\Norway", L"\\Videos\\Nothing here", L"\\Music", L"\\Downloads"})
        CreateDirectoryW((root + folder).c_str(), nullptr);
    const std::map<std::wstring, uint64_t> files{
        {L"Harbour at dawn.mkv", 4'831'838'208}, {L"Mountain trip, day 1.mp4", 1'288'490'188}, {L"Mountain trip, day 2.mp4", 966'367'641}, {L"Mountain trip, day 10.mp4", 734'003'200},
        {L"Evening piano.flac", 31'457'280}, {L"Old VHS tape.mpg", 2'254'857'830}, {L"Short clip.webm", 812'340}, {L"Holidays\\Norway\\Fjord.mp4", 355'000'000},
        {L"Holidays\\Packing.mov", 77'000'000}, {L"notes.txt", 1200}};
    for (const auto& [name, size] : files) makeFile(root + L"\\Videos\\" + name, size);
    return root;
}

class Preview : public ui::Window, public CommandHost {
public:
    App app;
    LibraryView* library = nullptr;
    VideoEffectsPanel video{app, *this};
    AudioEffectsPanel audio{app, *this};
    int frames = 0;

    ~Preview() override { app.unsubscribe(listener_); }

    bool open(SIZE dips, bool show) {
        const float s = ui::monitorScale({80, 80});
        const RECT bounds{80, 80, 80 + std::lround(dips.cx * s), 80 + std::lround(dips.cy * s)};
        if (!create({.title = L"Atom Player preview", .style = WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX, .bounds = bounds})) return false;
        SetWindowPos(hwnd(), nullptr, 0, 0, bounds.right - bounds.left, bounds.bottom - bounds.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        library = root().emplace<LibraryView>(app, *this);
        video.createFor(hwnd());
        audio.createFor(hwnd());
        listener_ = app.subscribe([this](uint32_t changes) {
            library->refresh(changes);
            video.refresh(changes);
            audio.refresh(changes);
        });
        app.start(nullptr, hwnd(), WM_APP, WM_APP + 1, L"");
        paintNow();
        if (show) ShowWindow(hwnd(), SW_SHOWNOACTIVATE);
        return true;
    }

    LPARAM px(ui::Point p) const { return MAKELPARAM(std::lround(p.x * scale()), std::lround(p.y * scale())); }
    void mouse(UINT msg, ui::Point p, WPARAM keys = 0) { SendMessageW(hwnd(), msg, keys, px(p)); }
    void click(ui::Point p) {
        mouse(WM_MOUSEMOVE, p);
        mouse(WM_LBUTTONDOWN, p, MK_LBUTTON);
        mouse(WM_LBUTTONUP, p);
    }
    void rightClick(ui::Point p) {
        mouse(WM_MOUSEMOVE, p);
        mouse(WM_RBUTTONDOWN, p, MK_RBUTTON);
        mouse(WM_RBUTTONUP, p);
    }
    void doubleClick(ui::Point p) {
        click(p);
        mouse(WM_LBUTTONDBLCLK, p, MK_LBUTTON);
        mouse(WM_LBUTTONUP, p);
    }

    HWND dialogOwner() override { return hwnd(); }
    void toggleFullscreen() override {}
    void toggleLibrary() override {}
    void focusSearch() override { library->focusSearch(); }
    void escape() override {}
    void toggleVideoEffects() override { video.toggle(); }
    void toggleAudioEffects() override { audio.toggle(); }
    void showAbout() override {}
    void quit() override { destroy(); }

protected:
    void onPaint(ui::Painter&, ui::Size) override { ++frames; }
    void onLayout(ui::Size size) override { if (library) library->setBounds({0, 0, size.w, size.h}); }
    std::optional<LRESULT> onMessage(UINT msg, WPARAM w, LPARAM l) override {
        const bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
        switch (msg) {
        case WM_NCCALCSIZE: return 0;
        case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(l)->ptMaxTrackSize = {1 << 14, 1 << 14}; return 0;
        case WM_ACTIVATE: if (library) library->setWindowActive(LOWORD(w) != WA_INACTIVE); break;
        case WM_CHAR: library->onChar(static_cast<wchar_t>(w)); return 0;
        case WM_KEYDOWN:
            if (!library->onKey(w, ctrl, shift))
                if (const auto cmd = commandForKey(w, ctrl, shift, false)) runCommand(*cmd, app, *this);
            return 0;
        case WM_DESTROY: PostQuitMessage(0); break;
        }
        return std::nullopt;
    }
private:
    int listener_ = 0;
};

void pickTab(Preview& p, ui::Panel& panel, int tab) {
    const float x[] = {-100, 0, 100}, two[] = {-40, 40};
    panel.show();
    const bool three = &panel == &p.video;
    const ui::Point at{20 + 202 + (three ? x[tab] : two[tab]), 20 + 22 + 23};
    const LPARAM where = MAKELPARAM(std::lround(at.x * panel.scale()), std::lround(at.y * panel.scale()));
    SendMessageW(panel.hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, where);
    SendMessageW(panel.hwnd(), WM_LBUTTONUP, 0, where);
}

// Brings the window into the wanted state and returns the window to take a picture of.
HWND enter(Preview& p, const std::wstring& state) {
    const auto is = [&](const wchar_t* prefix) { return state.starts_with(prefix); };
    if (state == L"empty") return p.hwnd();
    if (state == L"drop-empty") return p.library->dragOver(ui::Point{500, 300}), p.hwnd();
    p.app.openPaths(kSampleFiles, App::Open::Append);
    for (const size_t known : {0, 1, 2, 5, 6, 8}) p.app.playIndex(known);
    p.app.playIndex(1);
    p.library->setWindowActive(true);
    if (is(L"list")) {
        p.click({400, 24 + 20 + 24 * 3 + 12});
        p.library->onKey(VK_DOWN, false, true);
        p.mouse(WM_MOUSEMOVE, {400, 24 + 20 + 24 * 7 + 12});
    } else if (is(L"folder") || state == L"drop-folder") {
        p.click({60, 90});                                                     // Videos
        test::pump(100);
        if (state == L"folder-inside") {
            p.doubleClick({400, 56});
            test::pump(100);
        }
        if (state == L"folder-empty") {
            p.doubleClick({400, 80});
            test::pump(100);
        }
        p.mouse(WM_MOUSEMOVE, {400, 130});
        if (state == L"drop-folder") p.library->dragOver(ui::Point{500, 300});
    } else if (is(L"search")) {
        p.library->focusSearch();
        for (const wchar_t c : std::wstring(state == L"search-none" ? L"zebra" : L"trip mount")) p.library->onChar(c);
    } else if (state == L"drop") {
        p.library->dragOver(ui::Point{500, 24 + 20 + 24 * 5});
    } else if (is(L"video-effects")) {
        VideoEffects fx = p.app.effects();
        fx.picture = {.brightness = 12, .contrast = -8, .saturation = 35, .gamma = 0, .hue = -100};
        fx.mirrorH = true;
        fx.rotation = 90;
        fx.crop = {.left = 0.12, .bottom = 0.05};
        fx.subtitleDelay = -0.15;
        if (state != L"video-effects-off") p.app.setEffects(fx);
        else p.app.stop();
        pickTab(p, p.video, is(L"video-effects-2") ? 2 : is(L"video-effects-1") || is(L"video-effects-off") ? 1 : 0);
        return p.video.hwnd();
    } else if (is(L"audio-effects")) {
        AudioSettings a{.volume = 135};
        if (state == L"audio-effects-1") a.eqEnabled = true, a.preampDb = eqPresets()[14].preampDb, a.bandsDb = eqPresets()[14].bandsDb;
        p.app.setAudio(a);
        pickTab(p, p.audio, is(L"audio-effects-") ? 1 : 0);
        return p.audio.hwnd();
    }
    return p.hwnd();
}

#include "library_checks.inl"

}  // namespace

int wmain(int argc, wchar_t** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    std::wstring shot, files, state = L"list";
    SIZE size{960, 532};                                                       // 960 x 620 without title, menu and control bar
    bool testing = false;
    std::string filter;
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i], value = i + 1 < argc ? argv[i + 1] : L"";
        if (arg == L"--shot") shot = value, ++i;
        else if (arg == L"--scale") ui::forceScale(static_cast<float>(_wtof(value.c_str()))), ++i;
        else if (arg == L"--state") state = value, ++i;
        else if (arg == L"--files") files = value, ++i;
        else if (arg == L"--size") swscanf_s(value.c_str(), L"%ldx%ld", &size.cx, &size.cy), ++i;
        else if (arg == L"--test") testing = true, filter = toUtf8(value), ++i;
    }
    int result = 0;
    sampleRoot = sampleFolders(files);
    setUserFoldersRoot(sampleRoot);
    if (testing) {
        std::string name = "app_preview";
        char* args[] = {name.data(), filter.data()};
        result = test::run(2, args);
    } else {
        Preview preview;
        if (!preview.open(size, true)) return 1;
        const HWND picture = enter(preview, state);
        if (!shot.empty()) {
            test::pump(400);
            result = !test::savePicture(picture, shot);
        } else {
            MSG msg;
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }
    ui::shutdownGraphics();
    CoUninitialize();
    return result;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) { return wmain(__argc, __wargv); }
