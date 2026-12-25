// The states of app_preview that show a panel: video-effects[-1|-2|-off] (the number is the page; off: without a video),
// audio-effects[-off] (off: 100 % and no equalizer). And pictures:<folder>, which takes the pictures of everything on glass at 100, 150 and 200 %
// over a pretend film: menu, list, panels, tooltip. They are pieces of the real screen, taken only where all of it is ours.
#include "ui/controls.h"
#include "window_shot.h"

namespace {

void clickInside(ui::Panel& panel, ui::Point at) {
    const LPARAM where = MAKELPARAM(std::lround(at.x * panel.scale()), std::lround(at.y * panel.scale()));
    SendMessageW(panel.hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, where);
    SendMessageW(panel.hwnd(), WM_LBUTTONUP, 0, where);
}

// ---- pictures over a film --------------------------------------------------------------------------------------

std::optional<test::Shot> photograph(RECT r) {
    for (int attempt = 0; attempt < 20; ++attempt, test::pump(500)) {
        bool ours = true;
        for (LONG y = r.top; y < r.bottom && ours; y += 8)
            for (LONG x = r.left; x < r.right && ours; x += 8) {
                DWORD process = 0;
                GetWindowThreadProcessId(WindowFromPoint({x, y}), &process);
                ours = process == GetCurrentProcessId();
            }
        if (!ours) continue;
        test::Shot shot{r, {}};
        BITMAPINFO info{{sizeof(BITMAPINFOHEADER), shot.width(), -shot.height(), 1, 32, BI_RGB}};
        void* bits = nullptr;
        const HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
        const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        const HGDIOBJ before = SelectObject(dc, bitmap);
        for (int look = 0; look < 2; ++look) {        // the first one may miss the blur of a menu's list that the screen does show
            DwmFlush();
            BitBlt(dc, 0, 0, shot.width(), shot.height(), screen, r.left, r.top, SRCCOPY);
            GdiFlush();
        }
        const auto* from = static_cast<const uint32_t*>(bits);
        shot.pixels.assign(from, from + static_cast<size_t>(shot.width()) * shot.height());
        SelectObject(dc, before);
        DeleteObject(bitmap);
        DeleteDC(dc);
        ReleaseDC(nullptr, screen);
        return shot;
    }
    return std::nullopt;
}

// The main window of these pictures: a film that fills it, at dusk as in the mockup or with a white wall.
struct Stage : ui::Window, CommandHost {
    static constexpr ui::Size kSize{600, 480};
    App app;
    VideoEffectsPanel video{app, *this};
    AudioEffectsPanel audio{app, *this};
    AboutPanel about;
    NoticePanel notice;
    bool bright = false;

    explicit Stage(float s) {
        create({.title = L"panel pictures", .exStyle = WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
                .bounds = {40, 40, 40 + std::lround(kSize.w * s), 40 + std::lround(kSize.h * s)}, .activates = false});
        video.createFor(hwnd());
        audio.createFor(hwnd());
        about.createFor(hwnd(), [](Cmd) {});
        notice.createFor(hwnd());
        app.subscribe([this](uint32_t news) {
            video.refresh(news);
            audio.refresh(news);
        });
        app.start(nullptr, hwnd(), WM_APP, WM_APP + 1, L"");
        app.openPaths({L"C:\\Videos\\Evening at the lake.mkv"}, App::Open::Append);
        app.playIndex(0);
        paintNow();
        ShowWindow(hwnd(), SW_SHOWNOACTIVATE);
    }
    void film(bool white) {
        bright = white;
        invalidate();
        paintNow();
    }
    // At the place of the window that a picture wants, with the panel's box there.
    void lay(ui::Panel& panel, float x, float y) {
        EnableWindow(panel.hwnd(), FALSE);                                          // shows without taking the focus
        panel.show();
        EnableWindow(panel.hwnd(), TRUE);
        RECT r;
        GetWindowRect(hwnd(), &r);
        const float s = scale(), around = ui::glass::panelShadow;
        SetWindowPos(panel.hwnd(), HWND_TOPMOST, r.left + std::lround((x - around) * s), r.top + std::lround((y - around) * s), 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        test::pump(350);
    }
    void clickPage(int i) { clickInside(video, middle(all<ui::Segments>(video.root()).at(0)->segmentBounds(i))); }

    HWND dialogOwner() override { return hwnd(); }
    void toggleFullscreen() override {}
    void toggleLibrary() override {}
    void focusSearch() override {}
    void escape() override {}
    void toggleVideoEffects() override {}
    void toggleAudioEffects() override {}
    void showAbout() override {}
    void quit() override {}

protected:
    void onPaint(ui::Painter& p, ui::Size s) override {
        using namespace ui;
        const Rect all{0, 0, s.w, s.h};
        p.gradient({0, 0, s.w, s.h * 0.75f}, 0, rgb(0x4B3F5E), rgb(0xE0A062));
        p.fill({0, s.h * 0.75f, s.w, s.h * 0.25f}, rgb(0x17151F));
        p.circle({s.w * 0.7f, s.h * 0.6f}, s.h * 0.07f, rgb(0xFFF0CC));
        p.pushClip(all);
        p.circle({s.w * 0.15f, s.h * 1.1f}, s.h * 0.45f, rgb(0x5A4868));
        p.circle({s.w * 0.75f, s.h * 1.45f}, s.h * 0.72f, rgb(0x241F33));
        p.popClip();
        if (!bright) return;
        p.fill({s.w * 0.08f, 0, s.w * 0.55f, s.h}, rgb(0xF6F6FA));
        for (float y = 30; y < s.h; y += 46) p.fill({s.w * 0.08f, y, s.w * 0.55f, 5}, rgb(0xB8B8C0));
    }
};

// Opens a menu with these keys, does something while it is open and closes it.
void whileMenuIsOpen(std::vector<WPARAM> keys, std::function<void()> task, const std::function<void()>& open) {
    static std::vector<WPARAM> script;
    static std::function<void()> then;
    script = std::move(keys);
    then = std::move(task);
    SetTimer(nullptr, 0, 60, [](HWND, UINT, UINT_PTR id, DWORD) {
        KillTimer(nullptr, id);
        for (const WPARAM vk : script) PostMessageW(nullptr, WM_KEYDOWN, vk, 0);
        SetTimer(nullptr, 0, 400, [](HWND, UINT, UINT_PTR last, DWORD) {
            KillTimer(nullptr, last);
            std::exchange(then, nullptr)();
            ui::dismissMenus();
        });
    });
    open();
}

bool takePanelPictures(const std::wstring& folder) {
    bool good = true;
    ui::pretendGlass(ui::GlassConditions{});
    for (const float scale : {1.0f, 1.5f, 2.0f}) {
        ui::forceScale(scale);
        Stage stage(scale);
        const auto save = [&](const std::wstring& what) {
            RECT r;
            GetWindowRect(stage.hwnd(), &r);
            const auto shot = photograph(r);
            const bool saved = shot && test::savePng(*shot, folder + L"\\" + what + L"-" + std::to_wstring(std::lround(scale * 100)) + L".png");
            if (!saved) std::printf("no picture: %s\n", toUtf8(what).c_str());
            good &= saved;
        };
        const auto menu = [&](const std::wstring& what) {
            RECT r;
            GetWindowRect(stage.hwnd(), &r);
            const POINT at{r.left + std::lround(28 * scale), r.top + std::lround(28 * scale)};
            whileMenuIsOpen({VK_DOWN, VK_DOWN, VK_RIGHT, VK_DOWN, VK_DOWN}, [&] { save(what); }, [&] { ui::trackMenu(stage.hwnd(), at, wholeMenu(stage.app, false, false)); });
        };
        const auto panel = [&](ui::Panel& which, const std::wstring& what, float x = 90, float y = 36) {
            stage.lay(which, x, y);
            save(what);
            which.hide();
        };
        const auto list = [&](ui::Panel& which, const std::wstring& what) {
            stage.lay(which, 90, 20);
            whileMenuIsOpen({VK_DOWN, VK_DOWN}, [&] { save(what); }, [&] { clickInside(which, middle(all<ui::Dropdown>(which.root()).at(0)->bounds())); });
            which.hide();
        };

        stage.film(true);
        menu(L"menu");
        stage.film(false);
        stage.app.setAudio({.volume = 150, .eqEnabled = true, .preampDb = eqPresets()[14].preampDb, .bandsDb = eqPresets()[14].bandsDb});
        panel(stage.audio, L"audio");
        stage.lay(stage.audio, 90, 36);
        const ui::Slider& band = AudioParts(stage).band(3);
        const auto mouse = [&](UINT msg, double db, WPARAM keys) {
            const ui::Point at = band.pointAt(db);
            SendMessageW(stage.audio.hwnd(), msg, keys, MAKELPARAM(std::lround(at.x * scale), std::lround(at.y * scale)));
        };
        mouse(WM_MOUSEMOVE, 2, 0);
        mouse(WM_LBUTTONDOWN, 2, MK_LBUTTON);
        mouse(WM_MOUSEMOVE, 9, MK_LBUTTON);
        test::pump(150);
        save(L"audio-bubble");
        mouse(WM_LBUTTONUP, 9, 0);
        stage.audio.hide();
        ui::hideTooltip();
        stage.app.setAudio({});
        panel(stage.audio, L"audio-off");
        VideoEffects fx;
        fx.picture = {.brightness = 12, .contrast = -8, .saturation = 35, .gamma = 0, .hue = -100};
        fx.mirrorH = true;
        fx.rotation = 90;
        fx.crop = {.left = 0.12, .bottom = 0.05};
        fx.subtitleDelay = -0.15;
        stage.app.setEffects(fx);
        for (int i = 0; i < 3; ++i) {
            stage.clickPage(i);
            panel(stage.video, L"video-" + std::to_wstring(i + 1));
        }
        stage.clickPage(1);
        list(stage.video, L"list");
        panel(stage.about, L"about", 120);
        stage.notice.say(L"Atom Player 2.0.0 is up to date.");
        stage.notice.hide();
        panel(stage.notice, L"notice", 120, 120);
        stage.notice.say(L"This copy of Atom Player is not installed, so it cannot update itself. New versions are at github.com/example-name/Atom-player/releases.");
        stage.notice.hide();
        panel(stage.notice, L"notice-long", 120, 120);

        ui::forceGlass(false);
        stage.film(true);
        menu(L"solid-menu");
        stage.app.setAudio({.volume = 150, .eqEnabled = true, .preampDb = eqPresets()[14].preampDb, .bandsDb = eqPresets()[14].bandsDb});
        panel(stage.audio, L"solid-audio");
        stage.clickPage(0);
        panel(stage.video, L"solid-video");
        ui::forceGlass(std::nullopt);
    }
    std::printf("%s\n", good ? "all pictures saved" : "some pictures are missing");
    return good;
}

// Opens the panel that the state names, over the playing sample files, and returns its window. Null: not a state of a panel.
HWND enterPanel(Preview& p, const std::wstring& state) {
    const auto is = [&](const wchar_t* prefix) { return state.starts_with(prefix); };
    if (is(L"pictures:")) {
        PostQuitMessage(!takePanelPictures(state.substr(9)));
        return p.hwnd();
    }
    if (is(L"video-effects")) {
        VideoEffects fx = p.app.effects();
        fx.picture = {.brightness = 12, .contrast = -8, .saturation = 35, .gamma = 0, .hue = -100};
        fx.mirrorH = true;
        fx.rotation = 90;
        fx.crop = {.left = 0.12, .bottom = 0.05};
        fx.subtitleDelay = -0.15;
        if (state != L"video-effects-off") p.app.setEffects(fx);
        else p.app.stop();
        const int page = is(L"video-effects-2") ? 2 : is(L"video-effects-1") || is(L"video-effects-off") ? 1 : 0;
        p.video.show();
        clickInside(p.video, middle(all<ui::Segments>(p.video.root()).at(0)->segmentBounds(page)));
        return p.video.hwnd();
    }
    if (is(L"audio-effects")) {
        if (state != L"audio-effects-off") p.app.setAudio({.volume = 150, .eqEnabled = true, .preampDb = eqPresets()[14].preampDb, .bandsDb = eqPresets()[14].bandsDb});
        p.audio.show();
        return p.audio.hwnd();
    }
    return nullptr;
}

}  // namespace
