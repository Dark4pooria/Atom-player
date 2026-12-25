// Pictures of the glass, to look at. The film is drawn here: a sky at dusk with a sun, hills, lights and a white wall. It moves.

uint32_t mix(uint32_t a, uint32_t b, float t) {
    uint32_t result = 0;
    for (const int shift : {0, 8, 16}) result |= static_cast<uint32_t>(std::lround(part(a, shift) + (part(b, shift) - part(a, shift)) * std::clamp(t, 0.0f, 1.0f))) << shift;
    return result;
}

Film::Pixels dusk(int w, int h, float time) {
    return [=](int px, int py) {
        const float x = static_cast<float>(px) / w, y = static_cast<float>(py) / h, wide = static_cast<float>(w) / h;
        uint32_t color = y < 0.5f ? mix(0x18305E, 0xB0587A, y * 2) : mix(0xB0587A, 0xFFB060, (y - 0.5f) * 3);
        const float dx = (x - 0.62f - time * 0.1f) * wide, dy = y - 0.52f, sun = std::sqrt(dx * dx + dy * dy);
        color = mix(0xFFF6D8, color, (sun - 0.09f) * 40);
        if (y > 0.66f + 0.07f * std::sin(x * 7 + time)) color = mix(0x3A2A48, 0x1A1828, (y - 0.6f) * 3);
        if (y > 0.8f + 0.04f * std::sin(x * 13 + 2 + time * 2)) color = 0x101820;
        if (y > 0.84f && std::fmod(x * 24 + time, 1.0f) < 0.25f && std::fmod(y * 30, 1.0f) < 0.4f) color = 0xFFD890;
        if (x > 0.02f && x < 0.2f && y > 0.12f && y < 0.95f) color = std::fmod(y * 12, 1.0f) < 0.12f ? 0xB8B8C0u : 0xF6F6FAu;
        return color;
    };
}

struct BarWords : Widget {
    void paint(Painter& p) override {
        const Rect b = bounds();
        const Color ink = theme::text, quiet = theme::textSecondary;
        p.text(L"12:41", {b.x + 14, b.y + 12, 50, 16}, TextStyle::Time, ink);
        p.text(L"-48:07", {b.right() - 64, b.y + 12, 50, 16}, TextStyle::Time, quiet, Align::Right);
        const Rect track{b.x + 64, b.y + 18, b.w - 136, 4};
        p.fillRounded(track, 2, theme::trackOnGlass);
        p.fillRounded({track.x, track.y, track.w * 0.21f, 4}, 2, theme::accentBar);
        p.circle({track.x + track.w * 0.21f, track.y + 2}, 6, ink);
        const Icon icons[] = {Icon::Previous, Icon::Pause, Icon::Next};
        for (int i = 0; i < 3; ++i) p.icon(icons[i], Rect{b.x + b.w / 2 - 66 + 44 * i, b.y + 38, 44, 32}.centered(18, 18), ink);
        p.fillRounded({b.x + 14, b.y + 44, 40, 20}, 6, theme::loopPill);
        p.text(L"A-B", {b.x + 14, b.y + 44, 40, 20}, TextStyle::Small, theme::loop, Align::Center);
        p.text(L"100 %", {b.right() - 64, b.y + 44, 50, 20}, TextStyle::Small, quiet, Align::Right);
    }
};

struct TitleWords : Widget {
    void paint(Painter& p) override { p.text(L"Evening by the harbour.mkv", bounds().inset(14, 0), TextStyle::Title, theme::text, Align::Center); }
};

void paintMenu(Painter& p, Rect box) {
    const std::pair<const wchar_t*, const wchar_t*> lines[] = {
        {L"Open files\u2026", L"Ctrl+O"}, {L"Play from the start", L""}, {L"Speed", L""},
        {L"Audio effects\u2026", L"Ctrl+E"}, {L"Video effects\u2026", L"Ctrl+Shift+E"}, {L"Full screen", L"F"}};
    float y = box.y + 6;
    for (const auto& [name, keys] : lines) {
        const bool under = y > box.y + 50 && y < box.y + 80;
        if (under) p.fillRounded({box.x + 6, y, box.w - 12, 28}, 8, theme::accent);
        p.text(name, {box.x + 30, y, box.w - 40, 28}, TextStyle::Body, theme::text);
        p.text(keys, {box.x + 30, y, box.w - 48, 28}, TextStyle::Small, theme::textQuiet, Align::Right);
        y += 28;
    }
}

// A piece of the real screen, so that shadows and round corners are what the eye sees. Only when all of it is ours.
std::optional<Shot> photograph(RECT r) {
    for (int attempt = 0; attempt < 20; ++attempt, pump(500)) {
        bool ours = true;
        for (LONG y = r.top; y < r.bottom && ours; y += 8)
            for (LONG x = r.left; x < r.right && ours; x += 8) {
                DWORD process = 0;
                GetWindowThreadProcessId(WindowFromPoint({x, y}), &process);
                ours = process == GetCurrentProcessId();
            }
        if (!ours) continue;
        Shot shot{r.right - r.left, r.bottom - r.top, {}};
        BITMAPINFO info{{sizeof(BITMAPINFOHEADER), shot.w, -shot.h, 1, 32, BI_RGB}};
        void* bits = nullptr;
        const HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
        const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        const HGDIOBJ before = SelectObject(dc, bitmap);
        for (int look = 0; look < 2; ++look) {        // the first one may miss a blur that the screen does show
            DwmFlush();
            BitBlt(dc, 0, 0, shot.w, shot.h, screen, r.left, r.top, SRCCOPY);
            GdiFlush();
        }
        shot.pixels.assign(static_cast<uint32_t*>(bits), static_cast<uint32_t*>(bits) + static_cast<size_t>(shot.w) * shot.h);
        SelectObject(dc, before);
        DeleteObject(bitmap);
        DeleteDC(dc);
        ReleaseDC(nullptr, screen);
        return shot;
    }
    return std::nullopt;
}

struct Desk : Window {
    void onPaint(Painter& p, Size s) override { p.fill({0, 0, s.w, s.h}, rgb(0x9AA4B2)); }
};

int takePictures(const std::filesystem::path& folder) {
    std::filesystem::create_directories(folder);
    bool good = true;
    pretendGlass(GlassConditions{});
    for (const float scale : {1.0f, 1.5f, 2.0f}) {
        forceScale(scale);
        const auto name = [&](const wchar_t* what) { return (folder / (std::wstring(L"glass-") + what + L"-" + std::to_wstring(std::lround(scale * 100)) + L".png")).wstring(); };
        const auto px = [scale](float v) { return static_cast<int>(std::lround(v * scale)); };
        const RECT place{20, 20, 80 + px(640) + px(200), 80 + px(400) + px(200)};
        Desk desk;
        desk.create({.style = WS_POPUP, .exStyle = WS_EX_TOOLWINDOW | WS_EX_TOPMOST, .bounds = place, .activates = false});
        ShowWindow(desk.hwnd(), SW_SHOWNOACTIVATE);
        const auto shoot = [&](const wchar_t* what, bool around) {
            RECT r{80, 80, 80 + px(640), 80 + px(400)};
            if (around) r = {40, 40, r.right + px(170), r.bottom + px(170)};
            r.right = std::min(r.right, static_cast<LONG>(GetSystemMetrics(SM_CXSCREEN)));
            r.bottom = std::min(r.bottom, static_cast<LONG>(GetSystemMetrics(SM_CYSCREEN)));
            const std::optional<Shot> shot = photograph(r);
            if (!shot || !save(*shot, name(what))) good = false;
        };
        Screen screen(false, scale);
        const auto play = [&](float time) { screen.film.show(dusk(screen.film.all().right, screen.film.all().bottom, time)); };
        play(0);
        Layer* title = screen.layer({10, 10, 620, 38});
        title->emplace<TitleWords>()->setBounds(title->bounds());
        Layer* bar = screen.layer({10, 310, 620, 80});
        bar->emplace<BarWords>()->setBounds(bar->bounds());
        title->show();
        bar->show();
        screen.appear();
        shoot(L"layers", false);
        play(2);
        pump(60);
        shoot(L"layers-later", false);
        RECT main;
        GetWindowRect(screen.hwnd(), &main);
        const RECT within{main.left + px(60), main.top + px(70), main.left + px(300), main.top + px(250)};
        Popup menu(screen, within);
        menu.draw = paintMenu;
        menu.appear();
        shoot(L"popup", false);
        const int around = px(glass::menuShadow);
        SetWindowPos(menu.hwnd(), nullptr, main.right - px(110) - around, main.bottom - px(120) - around, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        pump(60);
        shoot(L"popup-half-outside", true);
        forceGlass(false);
        pump(80);
        shoot(L"solid", true);
        forceGlass(std::nullopt);
    }
    std::printf(good ? "saved\n" : "could not save\n");
    return good ? 0 : 1;
}

// ---- costs -----------------------------------------------------------------------------------------------------

void measureWords() {
    forceScale(1);
    Screen screen;
    screen.film.show(0xFFFFFFu);
    Layer* layer = screen.layer({40, 40, 240, 130});
    layer->emplace<WordsWidget>()->setBounds(layer->bounds());
    layer->show();
    screen.appear();
    const Shot shot = capture(screen.hwnd());
    std::printf("contrast over a white picture:");
    for (size_t i = 0; i < std::size(kWords); ++i) std::printf("%s %s %.2f", i ? "," : "", kWords[i].name, worstContrast(shot, 40, 40, 240, i));
    std::printf("\n");
}

int measure() {
    pretendGlass(GlassConditions{});
    measureWords();
    const auto now = [] { LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f); return 1000.0 * t.QuadPart / f.QuadPart; };
    for (const float scale : {1.0f, 2.0f}) {
        forceScale(scale);
        Screen screen(false, scale);
        Layer* bar = screen.layer({10, 310, 620, 80});
        auto* words = bar->emplace<BarWords>();
        words->setBounds(bar->bounds());
        auto* title = screen.layer({10, 10, 620, 38});
        title->emplace<TitleWords>()->setBounds(title->bounds());
        screen.appear();
        const auto median = [&](const std::function<void()>& before) {
            std::vector<double> times;
            for (int i = 0; i < 40; ++i) {
                before();
                const double start = now();
                screen.paintNow();
                times.push_back(now() - start);
                pump(20);
            }
            std::sort(times.begin(), times.end());
            return times[20];
        };
        std::printf("%3.0f %%: bar shown %.2f ms, ", scale * 100, median([&] { bar->hide(0); bar->show(); }));
        std::printf("whole bar again %.2f ms, ", median([&] { screen.invalidate(); }));
        std::printf("its words %.2f ms, ", median([&] { words->invalidate(); }));
        std::printf("the time only %.2f ms, ", median([&] { words->invalidate({24, 322, 50, 16}); }));
        std::printf("buffers %.1f MB\n", bufferBytes() / 1048576.0);
        // Two layers in one paint that waits for the screen: does each of them wait?
        title->show();
        pump(100);
        for (const bool both : {false, true}) {
            std::vector<double> times;
            for (int i = 0; i < 40; ++i) {
                words->invalidate({24, 322, 50, 16});
                if (both) title->invalidate();
                const double start = now();
                SendMessageW(screen.hwnd(), WM_PAINT, 0, 0);
                times.push_back(now() - start);
            }
            std::sort(times.begin(), times.end());
            std::printf("       painting %s without a pause: median %.1f ms\n", both ? "two layers" : "one layer", times[20]);
        }
        const int size = std::lround(500 * scale);
        Popup panel(screen, {120, 120, 120 + size, 120 + size}, glass::panelShadow);
        panel.appear();
        std::vector<double> times;
        for (int i = 0; i < 40; ++i) {
            panel.invalidate();
            const double start = now();
            panel.paintNow();
            times.push_back(now() - start);
            pump(10);
        }
        std::sort(times.begin(), times.end());
        std::printf("       a popup of 500 x 500 whole: median %.2f ms\n", times[20]);
    }
    return 0;
}
