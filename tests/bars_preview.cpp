// The control bars, the glass title, the menu row and the sign over a pretend film, on a pretend App (fake_app.cpp). Never takes the focus.
//   bars_preview [--state <name>] [--scale <1.5>] [--size <680x410>]   interactive, until closed
//   bars_preview --shot <file.png> [the same]                          saves a picture and exits
//   bars_preview --pictures <folder>                                   every state at 100, 150 and 200 %
//   bars_preview --test [name]                                         behaviour checks
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include "app/control_bar.h"
#include "app/glass_title.h"
#include "app/menu_bar.h"
#include "app/sign.h"
#include "check.h"
#include "core/format.h"
#include "ui/internal.h"
#include "ui/layer.h"
#include <dwmapi.h>
#include <wincodec.h>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

using namespace atom;
using namespace ui;

namespace {

#include "glass_scene.inl"

// ---- the film: the lake of the mockup --------------------------------------------------------------------------

struct Stop { float at; uint32_t color; };

uint32_t mix(uint32_t a, uint32_t b, float t) {
    uint32_t result = 0;
    for (const int shift : {0, 8, 16}) result |= static_cast<uint32_t>(std::lround(part(a, shift) + (part(b, shift) - part(a, shift)) * std::clamp(t, 0.0f, 1.0f))) << shift;
    return result;
}

uint32_t along(std::initializer_list<Stop> stops, float at) {
    const Stop* before = stops.begin();
    for (const Stop& stop : stops) {
        if (at < stop.at) return mix(before->color, stop.color, (at - before->at) / (stop.at - before->at));
        before = &stop;
    }
    return before->color;
}

bool inside(std::initializer_list<Point> corners, float x, float y) {
    bool in = false;
    const Point* b = corners.end() - 1;
    for (const Point& a : corners) {
        if ((a.y > y) != (b->y > y) && x < (b->x - a.x) * (y - a.y) / (b->y - a.y) + a.x) in = !in;
        b = &a;
    }
    return in;
}

uint32_t lake(float x, float y) {                 // 680 x 410
    uint32_t color = along({{0, 0x35364A}, {.45f, 0x735A6B}, {.85f, 0xE29565}, {1, 0xF3AE6C}}, y / 265);
    const float dx = x / 680 - .6f, dy = y / 265 - .95f;
    color = mix(0xFFC877, color, std::sqrt(dx * dx + dy * dy) / .6f);
    if (y >= 262) color = along({{0, 0xC08C68}, {.5f, 0x6D5460}, {1, 0x262639}}, (y - 262) / 148);
    if (inside({{50, 262}, {110, 240}, {160, 226}, {215, 232}, {250, 214}, {300, 205}, {330, 210}, {365, 176}, {400, 196}, {430, 188}, {455, 180}, {490, 208}, {530, 214}, {575, 232}, {630, 262}}, x, y)) color = 0x6B5876;
    if (inside({{50, 262}, {110, 280}, {160, 291}, {215, 286}, {250, 300}, {300, 308}, {330, 304}, {365, 331}, {400, 315}, {430, 321}, {455, 328}, {490, 305}, {530, 300}, {575, 286}, {630, 262}}, x, y)) color = mix(color, 0x54465F, .8f);
    if (inside({{0, 204}, {40, 226}, {72, 246}, {112, 262}, {72, 274}, {40, 290}, {0, 308}}, x, y)) color = 0x37324A;
    if (inside({{430, 262}, {500, 255}, {560, 240}, {612, 224}, {650, 236}, {680, 230}, {680, 292}, {650, 288}, {612, 294}, {560, 281}, {500, 268}}, x, y)) color = 0x1F1D2E;
    return color;
}

Film::Pixels lakeOf(int w, int h) {
    const float scale = std::max(w / 680.0f, h / 410.0f);
    return [=](int x, int y) { return lake((x + .5f - w / 2.0f) / scale + 340, (y + .5f - h / 2.0f) / scale + 205); };
}

// ---- the window ------------------------------------------------------------------------------------------------

using Places = std::map<std::string, Rect, std::less<>>;
template <class T> Places placesOf(const T& bar) {
    Places all;
    bar.places([&](std::string_view name, Rect r) { all.emplace(name, r); });
    return all;
}

Point middle(Rect r) { return {r.x + r.w / 2, r.y + r.h / 2}; }

enum class Form { Video, List };                  // over the film, or the footer of the list's sheet

struct Stage : Window, CommandHost {
    App app;
    const Form form;
    Film film;
    GlassTitle* title;
    GlassBar* bar;
    ControlBar* footer = nullptr;
    MenuBar* menus;
    Sign* sign;
    Rect sheet{};
    bool effects = false, full = false, realMenus = false;
    int popUps = 0, lists = 0, fulls = 0, updates = 0, shut = 0;
    std::vector<MenuItem> popped;

    static SIZE scaled(SIZE dips) {
        const float s = monitorScale({80, 80});
        return {std::lround(dips.cx * s), std::lround(dips.cy * s)};
    }

    explicit Stage(SIZE dips = {680, 410}, Form as = Form::Video) : form(as), film(scaled(dips).cx, scaled(dips).cy) {
        const SIZE px = scaled(dips);
        create({.title = L"Atom Player bars", .style = WS_POPUP, .exStyle = WS_EX_TOOLWINDOW, .bounds = {80, 80, 80 + px.cx, 80 + px.cy},
                .transparent = form == Form::Video, .activates = false});
        SetWindowPos(hwnd(), nullptr, 0, 0, px.cx, px.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (form == Form::Video) {
            film.show(lakeOf(px.cx, px.cy));
            setPicture(film.chain(), film.all());
        } else {
            footer = root().emplace<ControlBar>(app, *this, false);
        }
        title = root().emplace<GlassTitle>();
        bar = root().emplace<GlassBar>(app, *this);
        menus = root().emplace<MenuBar>();
        sign = root().emplace<Sign>();
        title->onPlaylist = [this] { ++lists; };
        title->onUpdate = [this] { ++updates; };
        title->onMenu = [this](RECT beside) { popUp(beside, wholeMenu(app, full, false)); };
        title->onScroll = [this](const MouseEvent& e) { return bar->controls().onWheel(e); };
        title->captions().onButton = [this](CaptionButtons::Button) { ++shut; };
        menus->groups = [this] { return buildMenus(app, full, false); };
        menus->onCommand = [this](Cmd cmd) { runCommand(cmd, app, *this); };
        menus->setTitles(menus->groups());
        if (form == Form::Video) {
            title->show();
            bar->show();
        }
        listener_ = app.subscribe([this](uint32_t changes) {
            controls().refresh(changes, form == Form::List, full);
            if (changes & (kPlaylist | kCurrent)) title->setTitle(app.title());
            if (changes & kMessage) sign->say(app.message());
        });
        app.start(nullptr, hwnd(), WM_APP, WM_APP + 1, L"");
        arrange();
        paintNow();
        ShowWindow(hwnd(), SW_SHOWNOACTIVATE);
    }
    ~Stage() override { app.unsubscribe(listener_); }

    ControlBar& controls() const { return footer ? *footer : bar->controls(); }

    void arrange() {
        const Size s = size();
        constexpr float in = theme::glassInset;
        title->setBounds({in, in, s.w - 2 * in, theme::glassTitle});
        bar->setBounds({in, s.h - in - theme::glassBar, s.w - 2 * in, theme::glassBar});
        if (form == Form::Video) return sign->place({0, 0, s.w, s.h}, true, menus->shown()), menus->setBounds({in, 2 * in + theme::glassTitle, s.w - 2 * in, MenuBar::kHeight});
        sheet = Rect{0, 0, s.w, s.h}.inset(theme::margin, theme::margin);
        footer->setBounds({sheet.x + 1, sheet.bottom() - theme::footer - 1, sheet.w - 2, theme::footer});       // as LibraryView::footerSlot()
        menus->setBounds({sheet.x, sheet.y + theme::toolbar - 8, sheet.w, MenuBar::kHeight});
        sign->place({sheet.x, sheet.y, sheet.w, sheet.h - theme::footer}, false);
    }

    // The mockup's film: 04:55 of 12:34, the section between 30 and 56 %.
    void playFilm(bool section = false) {
        app.openPaths({L"C:\\Videos\\Harbour at dawn.mkv", L"C:\\Videos\\Evening at the lake.mkv", L"C:\\Videos\\Fjord.mp4"}, App::Open::Append);
        app.playIndex(1);
        length(754);
        if (section) {
            for (const double at : {0.30, 0.56}) {
                app.seekFraction(at, false);
                app.pressAb();
            }
        }
        at(295);
    }
    PlayerState& player() { return const_cast<PlayerState&>(app.player()); }
    void length(double seconds) { player().duration = seconds; }
    void at(double seconds) {
        app.seekFraction(seconds / app.player().duration, false);
        controls().refresh(kAll, form == Form::List, full);
    }

    LPARAM px(Point p) const { return MAKELPARAM(std::lround(p.x * scale()), std::lround(p.y * scale())); }
    void mouse(UINT msg, Point p, WPARAM keys = 0) { SendMessageW(hwnd(), msg, keys, px(p)); }
    void click(Point p) {
        mouse(WM_MOUSEMOVE, p);
        mouse(WM_LBUTTONDOWN, p, MK_LBUTTON);
        mouse(WM_LBUTTONUP, p);
    }
    void wheel(Point p, int notches) {
        const RECT at = toScreen({p.x, p.y, 1, 1});
        SendMessageW(hwnd(), WM_MOUSEWHEEL, MAKEWPARAM(0, notches * WHEEL_DELTA), MAKELPARAM(at.left, at.top));
    }

    HWND dialogOwner() override { return hwnd(); }
    void toggleFullscreen() override {
        ++fulls;
        full = !full;
        controls().refresh(0, form == Form::List, full);
    }
    void toggleLibrary() override { ++lists; }
    void focusSearch() override {}
    void escape() override {}
    void toggleVideoEffects() override { toggleEffects(); }
    void toggleAudioEffects() override { toggleEffects(); }
    void showAbout() override {}
    void quit() override { destroy(); }
    bool effectsOpen() const override { return effects; }
    int popUp(RECT avoid, const std::vector<MenuItem>& items) override {
        ++popUps;
        popped = items;
        return realMenus ? trackMenuBeside(hwnd(), avoid, items, nullptr, 0).id : 0;
    }

protected:
    void onPaint(Painter& p, Size s) override {
        if (form == Form::Video) return;
        p.fill({0, 0, s.w, s.h}, theme::window);
        const Rect foot = footer->bounds();
        constexpr float above = theme::sheetRadius + 3;      // below the clip: only the outer corners are round
        p.gradient(sheet, theme::sheetRadius, theme::sheetTop, theme::sheet);
        p.pushClip(foot);
        p.gradient({foot.x, foot.y - above, foot.w, foot.h + above}, theme::sheetRadius - 1, theme::sheet, theme::sheetBottom);
        p.popClip();
        p.line({foot.x, foot.y + 0.5f}, {foot.right(), foot.y + 0.5f}, theme::hairlineStrong);
        p.strokeRounded(sheet, theme::sheetRadius, theme::sheetEdge);
    }
    std::optional<LRESULT> onMessage(UINT msg, WPARAM w, LPARAM l) override {
        switch (msg) {
        case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(l)->ptMaxTrackSize = {1 << 14, 1 << 14}; return 0;
        case WM_KEYDOWN:
            if (const auto cmd = commandForKey(w, GetKeyState(VK_CONTROL) < 0, GetKeyState(VK_SHIFT) < 0, false)) runCommand(*cmd, app, *this);
            return 0;
        case WM_DESTROY: PostQuitMessage(0); break;
        }
        return std::nullopt;
    }
private:
    void toggleEffects() {
        effects = !effects;
        controls().refresh(0, form == Form::List, full);
    }
    int listener_ = 0;
};

// ---- states ----------------------------------------------------------------------------------------------------

struct Scene { const wchar_t* name; SIZE size; Form form = Form::Video; };
constexpr Scene kScenes[] = {
    {L"mockup", {680, 410}}, {L"wide", {1920, 1080}}, {L"small", {480, 320}}, {L"back", {680, 410}}, {L"paused", {680, 410}}, {L"mute", {680, 410}},
    {L"one-file", {680, 410}}, {L"no-repeat", {680, 410}}, {L"a-only", {680, 410}}, {L"white", {680, 410}}, {L"black", {680, 410}}, {L"solid", {680, 410}}, {L"boost", {680, 410}},
    {L"update", {680, 410}}, {L"update-small", {480, 320}}, {L"inactive", {680, 410}}, {L"menu-row", {680, 410}}, {L"menu-row-white", {680, 410}}, {L"volume-sign", {680, 410}},
    {L"warning", {680, 410}}, {L"hover-forward", {680, 410}}, {L"hover-repeat", {680, 410}}, {L"hover-track", {680, 410}}, {L"hover-close", {680, 410}}, {L"long-name", {680, 410}},
    {L"long-film", {680, 410}}, {L"sound", {680, 410}},
    {L"footer-960", {790, 180}, Form::List}, {L"footer-680", {510, 180}, Form::List}, {L"footer-480", {430, 180}, Form::List}, {L"footer-stopped", {790, 180}, Form::List},
    {L"footer-hover", {790, 180}, Form::List}, {L"footer-sign", {790, 180}, Form::List}, {L"footer-boost", {790, 180}, Form::List},
};

void movePointer(Stage& s, const std::wstring& state) {
    const auto over = [&](const auto& bar, std::string_view name) { s.mouse(WM_MOUSEMOVE, middle(placesOf(bar).find(name)->second)); };
    if (state == L"hover-forward" || state == L"footer-hover") over(s.controls(), "forward");
    if (state == L"hover-repeat") over(s.controls(), "repeat");
    if (state == L"hover-track") over(s.controls(), "track");
    if (state == L"hover-close") over(*s.title, "close");
    if (state.starts_with(L"menu-row")) over(*s.menus, "menu2");
}

void enter(Stage& s, const std::wstring& state) {
    const auto is = [&](const wchar_t* prefix) { return state.starts_with(prefix); };
    forceGlass(state != L"solid");
    if (state == L"footer-stopped") return;
    if (is(L"white") || state == L"menu-row-white") s.film.show(0xFFFFFFu);
    if (is(L"black")) s.film.show(0x000000u);
    s.playFilm(!is(L"footer") && state != L"no-repeat" && state != L"a-only" && state != L"long-film");
    if (state == L"a-only") s.app.seekFraction(0.30, false), s.app.pressAb(), s.at(295);
    if (state == L"long-film") s.length(8 * 3600 + 754), s.at(3 * 3600 + 295);
    if (state == L"sound") s.player().hasVideo = false;
    s.app.setVolume(is(L"footer") ? 60 : 75);
    s.app.setRepeat(state == L"one-file" ? RepeatMode::One : state == L"no-repeat" || is(L"footer") ? RepeatMode::Off : RepeatMode::All);
    s.player().speed = 0;                                             // stands still, shown as playing
    s.effects = state != L"no-repeat" && !is(L"footer");
    s.controls().refresh(kAll, s.form == Form::List, false);
    s.sign->hide(0);

    if (state == L"paused") s.app.togglePlay();
    if (state == L"mute") s.app.toggleMute();
    if (state == L"boost" || state == L"footer-boost") s.app.setVolume(120);
    if (is(L"update")) s.title->setUpdate(L"Update ready", L"Restart into Atom Player 2.0.1");
    if (state == L"inactive") s.title->setActive(false);
    if (is(L"menu-row")) {
        s.menus->show();
        s.menus->focus(true);
        s.arrange();
    }
    if (state == L"volume-sign") s.app.changeVolume(5);
    if (state == L"warning")
        s.sign->say({.kind = Message::Kind::Warning, .text = L"Skipped A very long name that goes on and on until it no longer fits into its line, take 3, final cut.mov: it cannot be played", .ms = 60'000});
    if (state == L"long-name") s.title->setTitle(L"A very long name that goes on and on until it no longer fits between the tile and the buttons, take 3, final cut.mov");
    const bool skips = state == L"mockup" || state == L"wide" || state == L"small" || state == L"white" || state == L"black" || state == L"solid" || state == L"footer-sign";
    if (skips) s.at(285), s.app.skip(10);
    if (state == L"back") s.at(325), s.app.skip(-10), s.app.skip(-10), s.app.skip(-10);
    movePointer(s, state);
}

bool takePicture(const Scene& scene, const std::wstring& path) {
    Stage stage(scene.size, scene.form);
    enter(stage, scene.name);
    pump(300);                                    // the compositor draws the blur of a new layer a few frames later
    movePointer(stage, scene.name);               // once more: Windows soon sees that no pointer is there
    stage.paintNow();
    return save(settled(stage.hwnd()), path);
}

int takePictures(const std::filesystem::path& folder) {
    std::filesystem::create_directories(folder);
    int bad = 0;
    for (const float scale : {1.0f, 1.5f, 2.0f}) {
        forceScale(scale);
        for (const Scene& scene : kScenes) bad += !takePicture(scene, (folder / (std::wstring(scene.name) + L"-" + std::to_wstring(std::lround(scale * 100)) + L".png")).wstring());
    }
    std::printf("%d pictures not saved\n", bad);
    return bad != 0;
}

#include "bars_checks.inl"

}  // namespace

int wmain(int argc, wchar_t** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    std::wstring shot, pictures, state = L"mockup";
    std::string filter;
    std::optional<SIZE> size;
    bool testing = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i], value = i + 1 < argc ? argv[i + 1] : L"";
        if (arg == L"--shot") shot = value, ++i;
        else if (arg == L"--pictures") pictures = value, ++i;
        else if (arg == L"--scale") forceScale(static_cast<float>(_wtof(value.c_str()))), ++i;
        else if (arg == L"--state") state = value, ++i;
        else if (arg == L"--size") swscanf_s(value.c_str(), L"%ldx%ld", &size.emplace().cx, &size->cy), ++i;
        else if (arg == L"--test") testing = true, filter = toUtf8(value), ++i;
    }
    Scene scene{state.c_str(), {680, 410}};
    for (const Scene& known : kScenes) if (state == known.name) scene = known;
    if (size) scene.size = *size;
    int result = 0;
    if (testing) {
        forceScale(1);
        std::string name = "bars_preview";
        char* args[] = {name.data(), filter.data()};
        result = atom::test::run(2, args);
    } else if (!pictures.empty()) {
        result = takePictures(pictures);
    } else if (!shot.empty()) {
        result = !takePicture(scene, shot);
    } else {
        Stage stage(scene.size, scene.form);
        stage.realMenus = true;
        enter(stage, state);
        for (MSG msg; GetMessageW(&msg, nullptr, 0, 0) > 0;) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    forceGlass(std::nullopt);
    shutdownGraphics();
    CoUninitialize();
    return result;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) { return wmain(__argc, __wargv); }
