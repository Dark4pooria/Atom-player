// The library and the effects panels on a pretend App (fake_app.cpp), with sample files. Never takes the focus.
//   app_preview [--state <name>] [--scale <1.5>] [--size <960x620>]   interactive, until closed
//   app_preview --shot <file.png> [the same]                          saves a picture and exits
//   app_preview --test [name]                                         behaviour checks on hidden windows
//   --files <folder>                                                  where to put the sample files; their sizes are right on NTFS only
// States: mockup, inactive, sound, update, maximized, names, empty, list, folder[-inside|-deep|-empty], search[-none], drop, drop-empty, drop-folder,
// and those of the panels in panel_pictures.inl, among them pictures:<folder>, which saves all of them there.
#include <algorithm>
#include <array>
#include <cstdio>
#include <limits>
#include <map>
#include "app/app.h"
#include "app/commands.h"
#include "app/control_bar.h"
#include "app/effects_panels.h"
#include "app/folder_reader.h"
#include "app/library_layout.h"
#include "app/library_rows.h"
#include "app/library_sidebar.h"
#include "app/library_view.h"
#include "app/name_filter.h"
#include "app/path_bar.h"
#include "app/user_folders.h"
#include "capture.h"
#include "check.h"
#include "core/format.h"
#include "ui/internal.h"
#include "ui/layer.h"
#include <shlwapi.h>
#include <windowsx.h>
#include <winioctl.h>

namespace scene {
using namespace ui;
#include "glass_scene.inl"
}  // namespace scene

using namespace atom;
using scene::difference, scene::hex;                                             // for CHECK_COLOR

namespace {

const std::vector<std::wstring> kSampleFiles{
    L"C:\\Videos\\Harbour at dawn.mkv", L"C:\\Videos\\Family dinner, December.mp4", L"C:\\Videos\\Mountain trip, day 1.mp4", L"C:\\Videos\\Mountain trip, day 2.mp4",
    L"C:\\Videos\\Mountain trip, day 10.mp4", L"C:\\Videos\\A broken download.avi", L"C:\\Music\\Evening piano.flac", L"C:\\Videos\\Lecture 04 - Light and colour.webm",
    L"C:\\Videos\\A very long name that goes on and on until it no longer fits into its column, take 3, final cut.mov", L"C:\\Music\\Rain on the window.mp3",
    L"C:\\Videos\\Old VHS tape.mpg", L"C:\\Videos\\Birthday.m2ts",
};

// Those of the approved picture, with their lengths. The second one plays.
struct Known { const wchar_t* path; double seconds; };
constexpr Known kMockup[] = {
    {L"C:\\Videos\\Evening at the lake.mkv", 754}, {L"C:\\Videos\\Moonrise.mp4", 1325}, {L"C:\\Videos\\Harbour walk.mov", 187},
    {L"C:\\Videos\\Night train to the coast.mp4", 412}, {L"C:\\Videos\\Northern lights, take 2.mp4", 96}, {L"C:\\Music\\Birdsong.flac", 221},
    {L"C:\\Music\\Rain on the roof.mp3", 344}, {L"C:\\Videos\\Summer 2026.mp4", 263},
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

// The pretend film: the moon above water, 16:9.
uint32_t moonrise(float x, float y) {
    const auto mix = [](uint32_t a, uint32_t b, float t) {
        uint32_t result = 0;
        for (const int shift : {0, 8, 16}) result |= static_cast<uint32_t>(std::lround(scene::part(a, shift) * (1 - t) + scene::part(b, shift) * t)) << shift;
        return result;
    };
    const float dx = x - 0.32f, dy = y - 0.2f, away = std::min(1.0f, std::sqrt(dx * dx + dy * dy) / 0.8f), hill = 0.6f + 0.06f * std::sin(x * 9);
    if (std::hypot(dx * 16, dy * 9) < 0.35f) return 0xFFFFFF;
    const uint32_t sky = away < 0.35f ? mix(0x8FA6C4, 0x40587C, away / 0.35f) : mix(0x40587C, 0x14203A, (away - 0.35f) / 0.65f);
    return y > 0.71f ? mix(sky, 0x0C1424, 0.75f) : y > hill ? 0x0F1A2E : sky;
}

class Preview : public ui::Window, public CommandHost {
public:
    App app;
    LibraryView* library = nullptr;
    ControlBar* bar = nullptr;                                                   // for pictures: showBar()
    VideoEffectsPanel video{app, *this};
    AudioEffectsPanel audio{app, *this};
    int frames = 0;
    std::function<int(RECT avoid, const std::vector<ui::MenuItem>&)> onPopUp;  // instead of the real menu

    ~Preview() override { app.unsubscribe(listener_); }

    bool open(SIZE dips, bool show) {
        const float s = ui::monitorScale({80, 80});
        const RECT bounds{80, 80, 80 + std::lround(dips.cx * s), 80 + std::lround(dips.cy * s)};
        if (!create({.title = L"Atom Player preview", .style = WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX, .bounds = bounds, .transparent = true})) return false;
        SetWindowPos(hwnd(), nullptr, 0, 0, bounds.right - bounds.left, bounds.bottom - bounds.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        library = root().emplace<LibraryView>(app, *this);
        library->onMenu = [this](RECT beside) {
            if (const int id = popUp(beside, wholeMenu(app, false, true))) runCommand(static_cast<Cmd>(id), app, *this);
        };
        video.createFor(hwnd());
        audio.createFor(hwnd());
        listener_ = app.subscribe([this](uint32_t changes) {
            library->refresh(changes);
            if (bar) bar->refresh(changes, true, false);
            placeFilm();
            video.refresh(changes);
            audio.refresh(changes);
        });
        app.start(nullptr, hwnd(), WM_APP, WM_APP + 1, L"");
        paintNow();
        if (show) ShowWindow(hwnd(), SW_SHOWNOACTIVATE);
        return true;
    }

    void showBar() {
        bar = root().emplace<ControlBar>(app, *this, false);
        bar->setBounds(library->footerSlot());
        bar->refresh(kAll, true, false);
    }
    void showFilm() {                                                            // behind the hole in the sidebar
        film_.emplace(16 * 40, 9 * 40);
        film_->show([](int x, int y) { return moonrise((x + 0.5f) / (16 * 40), (y + 0.5f) / (9 * 40)); });
        placeFilm();
    }

    // Where the view says that its parts are; nothing for what is not on show.
    std::optional<ui::Rect> find(std::string_view name) const {
        std::optional<ui::Rect> found;
        library->places([&](std::string_view n, ui::Rect r) { if (n == name) found = r; });
        return found;
    }
    ui::Rect place(std::string_view name) const {
        const auto found = find(name);
        if (!found) test::fail(__FILE__, __LINE__, "not on show: " + std::string(name));
        return found.value_or(ui::Rect{});
    }
    ui::Point middle(std::string_view name) const {
        const ui::Rect r = place(name);
        return {r.x + r.w / 2, r.y + r.h / 2};
    }
    ui::Point row(int i, float down = ui::theme::row / 2) const {               // while the list is at its start
        const ui::Rect first = place("row0");
        return {first.x + first.w * 0.4f, first.y + ui::theme::row * i + down};
    }

    LPARAM px(ui::Point p) const { return MAKELPARAM(std::lround(p.x * scale()), std::lround(p.y * scale())); }
    void mouse(UINT msg, ui::Point p, WPARAM keys = 0) { SendMessageW(hwnd(), msg, keys, px(p)); }
    void hover(ui::Point p) { mouse(WM_MOUSEMOVE, p), pointer_ = p; }
    void hoverAgain() { if (pointer_) mouse(WM_MOUSEMOVE, *pointer_), paintNow(); }   // for a picture: Windows takes a pointer back that is not there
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
    int popUp(RECT avoid, const std::vector<ui::MenuItem>& items) override {
        return onPopUp ? onPopUp(avoid, items) : ui::trackMenu(hwnd(), {avoid.left, avoid.bottom}, items).id;
    }
    void showAbout() override {}
    void quit() override { destroy(); }

protected:
    void onPaint(ui::Painter&, ui::Size) override { ++frames; }
    void onLayout(ui::Size size) override {
        if (!library) return;
        library->setBounds({0, 0, size.w, size.h});
        if (bar) bar->setBounds(library->footerSlot());
        placeFilm();
    }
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
    void placeFilm() {
        if (!film_) return;
        const ui::Rect slot = library->previewSlot();
        const auto at = [this](float v) { return static_cast<LONG>(std::lround(v * scale())); };
        setPicture(slot.w > 0 ? film_->chain() : nullptr, {at(slot.x), at(slot.y), at(slot.right()), at(slot.bottom())}, film_->size());
    }
    int listener_ = 0;
    std::optional<ui::Point> pointer_;
    std::optional<scene::Film> film_;
};

HWND enterPanel(Preview&, const std::wstring& state);                          // panel_pictures.inl; null: no state of a panel

// The approved picture: 10:02 of 22:05, the whole playlist again and again.
void enterMockup(Preview& p) {
    std::vector<std::wstring> files;
    for (const Known& file : kMockup) files.push_back(file.path);
    p.app.openPaths(files, App::Open::Append);
    p.app.playIndex(1);
    auto& playlist = const_cast<Playlist&>(p.app.playlist());                   // the pretend app has lengths of its own
    for (size_t i = 0; i < playlist.size(); ++i) playlist.setDuration(playlist.at(i).id, kMockup[i].seconds);
    auto& player = const_cast<PlayerState&>(p.app.player());
    player.duration = kMockup[1].seconds;
    player.position = 602.4;
    p.app.setRepeat(RepeatMode::All);
    p.app.togglePlay();                                                          // it stays at this place
}

// Other scripts, no spaces, long times. The one with the longest time runs.
void enterNames(Preview& p) {
    const Known files[] = {
        {L"C:\\\u0631\u062D\u0644\u0629 \u0625\u0644\u0649 \u0627\u0644\u0628\u062D\u0631.mp4", 754}, {L"C:\\\u05D9\u05D5\u05DD \u05D4\u05D5\u05DC\u05D3\u05EA 2026.mkv", 3725},
        {L"C:\\\u4EAC\u90FD\u306E\u79CB\u3000\u7D05\u8449\u3068\u5BFA\u9662\u3092\u5DE1\u308B\u65C5\u3000\u7B2C\u4E8C\u56DE\u3000\u5B8C\u5168\u7248\u3000\u9AD8\u753B\u8CEA.mp4", 37'000}, {L"C:\\\uD55C\uAC15\uC758 \uBC24.mov", 0.4},
        {L"C:\\\u0E07\u0E32\u0E19\u0E40\u0E25\u0E35\u0E49\u0E22\u0E07\u0E1B\u0E35\u0E43\u0E2B\u0E21\u0E48.mp4", 187}, {L"C:\\\u041F\u043E\u0435\u0437\u0434\u043A\u0430 \U0001F600\U0001F3D4.mp3", 96},
        {L"C:\\2026-07-14_holiday_raw_camera_A_4k60_hdr_take_0031_without_any_space_in_its_name_at_all_final_final_2.mp4", 359'999}, {L"C:\\x.mp4", 360'000}};
    std::vector<std::wstring> paths;
    for (const Known& file : files) paths.push_back(file.path);
    p.app.openPaths(paths, App::Open::Append);
    p.app.playIndex(6);
    auto& playlist = const_cast<Playlist&>(p.app.playlist());
    for (size_t i = 0; i < playlist.size(); ++i) playlist.setDuration(playlist.at(i).id, files[i].seconds);
    auto& player = const_cast<PlayerState&>(p.app.player());
    player.duration = files[6].seconds;
    player.position = 300'000;
    p.app.togglePlay();
}

// Brings the window into the wanted state and returns the window to take a picture of.
HWND enter(Preview& p, const std::wstring& state) {
    const auto is = [&](const wchar_t* prefix) { return state.starts_with(prefix); };
    p.library->setWindowActive(state != L"inactive");
    if (state == L"empty") return p.hwnd();
    if (state == L"names") return enterNames(p), p.library->refresh(kAll), p.hwnd();
    if (state == L"drop-empty") return p.library->dragOver(ui::Point{500, 300}), p.hwnd();
    if (state == L"mockup" || state == L"inactive" || state == L"update" || state == L"maximized" || state == L"sound") {
        enterMockup(p);
        if (state == L"sound") p.app.playIndex(5);
        if (state == L"update") p.library->setUpdate(L"Update ready", L"Restart into version 2.1");
        if (state == L"maximized") p.library->setMaximized(true);
        if (state == L"inactive") p.click(p.row(4)), p.mouse(WM_MOUSEMOVE, p.middle("title"));
        return p.hwnd();
    }
    p.app.openPaths(kSampleFiles, App::Open::Append);
    for (const size_t known : {0, 1, 2, 5, 6, 8}) p.app.playIndex(known);
    p.app.playIndex(1);
    if (const HWND panel = enterPanel(p, state)) return panel;
    if (is(L"list")) {
        p.library->onKey(VK_HOME, false, false);
        test::pump(400);
        p.click(p.row(3));
        p.library->onKey(VK_DOWN, false, true);
        p.hover(p.row(7));
    } else if (is(L"folder") || state == L"drop-folder") {
        const auto enterRow = [&](int row) { p.doubleClick(p.row(row)), test::pump(100); };
        p.click(p.middle("nav1"));                                               // Videos
        test::pump(100);
        if (state == L"folder-inside" || state == L"folder-deep") enterRow(0);
        if (state == L"folder-deep") enterRow(0);
        if (state == L"folder-empty") enterRow(1);
        if (p.find("row0")) p.hover(state == L"folder" ? p.row(3) : p.middle("pathback"));
        if (state == L"drop-folder") p.library->dragOver(ui::Point{500, 300});
    } else if (is(L"search")) {
        p.library->focusSearch();
        for (const wchar_t c : std::wstring(state == L"search-none" ? L"zebra" : L"trip mount")) p.library->onChar(c);
    } else if (state == L"drop") {
        p.library->dragOver(p.row(5, 1));
    }
    return p.hwnd();
}

#include "library_checks.inl"

}  // namespace

#include "panel_checks.inl"
#include "panel_pictures.inl"

int wmain(int argc, wchar_t** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    std::wstring shot, files, state = L"list";
    SIZE size{960, 620};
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
        preview.showFilm();
        preview.showBar();
        if (!shot.empty()) {
            test::pump(400);
            preview.hoverAgain();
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
