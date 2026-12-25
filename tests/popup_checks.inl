// Behaviour of menus, dropdown lists, panels and the tooltip, part of ui_gallery.cpp. The menus really open, for a moment.

namespace {

struct Later : Widget {                           // does something while a menu is open
    std::function<void()> task;
    void in(int ms) { startTimer(ms); }
    void onTimer() override { stopTimer(); task(); }
};

TEST(a_dropdown_drops_a_choice_from_old_lines) {
    Pad pad;
    auto* box = pad.root().emplace<Dropdown>();
    box->setBounds({10, 10, 160, 22});
    box->setItems({L"Off", L"English", L"Deutsch", L"Fran\u00E7ais", L"Espa\u00F1ol"}, 1);
    std::vector<int> chosen;
    box->onSelect = [&](int i) { chosen.push_back(i); };
    auto* later = pad.root().emplace<Later>();
    const auto press = [&](const std::vector<WPARAM>& keys) { for (const WPARAM vk : keys) PostMessageW(pad.hwnd(), WM_KEYDOWN, vk, 0); };
    later->task = [&] {                           // the next file of the playlist starts
        box->setItems({L"Off"}, -1);
        press({VK_END, VK_RETURN, VK_ESCAPE});
    };
    later->in(30);
    pad.down({50, 20});
    CHECK(chosen.empty());
    CHECK_EQ(box->selected(), -1);
    pump(0);
    later->task = [&] {                           // news without other lines
        box->setItems({L"Off", L"English"}, 0);
        press({VK_END, VK_RETURN});
    };
    box->setItems({L"Off", L"English"}, 0);
    later->in(30);
    pad.down({50, 20});
    CHECK(chosen == std::vector<int>({1}));
    CHECK_EQ(menuOpen(), false);
}

TEST(menu_keyboard) {
    Pad pad;
    const auto items = sampleMenu();
    const auto choose = [&](std::vector<WPARAM> keys) { return menuWithKeys(pad.hwnd(), {200, 200}, items, std::move(keys)); };
    CHECK_EQ(choose({VK_DOWN, VK_RETURN}).id, 1);
    CHECK_EQ(choose({VK_DOWN, VK_DOWN, VK_DOWN, VK_RETURN}).id, 3);                                    // skips the line
    CHECK_EQ(choose({VK_END, VK_RETURN}).id, 6);
    CHECK_EQ(choose({VK_UP, VK_UP, VK_RETURN, VK_ESCAPE}).id, 0);                                      // a disabled item does nothing
    CHECK_EQ(choose({'A', VK_DOWN, VK_RETURN}).id, 42);                                                // the only A opens its submenu
    CHECK_EQ(choose({'A', VK_LEFT, VK_DOWN, VK_DOWN, VK_RETURN}).id, 6);
    CHECK_EQ(choose({'A', VK_ESCAPE, VK_ESCAPE}).id, 0);
    CHECK_EQ(choose({'O', 'O', VK_RETURN}).id, 2);                                                     // two start with O
    const auto step = [&](WPARAM key) { return menuWithKeys(pad.hwnd(), {200, 200}, items, {key}, nullptr, [](POINT) { return 0; }).move; };
    CHECK_EQ(step(VK_LEFT), -1);
    CHECK_EQ(step(VK_RIGHT), 1);
    CHECK_EQ(menuOpen(), false);
}

TEST(menu_closes_when_the_program_loses_the_front) {
    Pad pad;
    bool open = false;
    const MenuResult r = menuWithKeys(pad.hwnd(), {200, 200}, sampleMenu(), {VK_DOWN}, [&] {
        open = menuOpen();
        SendMessageW(pad.hwnd(), WM_ACTIVATEAPP, FALSE, 0);
    });
    CHECK(open);
    CHECK_EQ(r.id, 0);
    CHECK_EQ(menuOpen(), false);
}

TEST(menus_stay_on_the_monitor) {
    Pad pad;
    MONITORINFO monitor{sizeof monitor};
    GetMonitorInfoW(MonitorFromWindow(pad.hwnd(), MONITOR_DEFAULTTOPRIMARY), &monitor);
    std::vector<MenuItem> tall;
    for (int i = 1; i <= 120; ++i) tall.push_back({.id = i, .text = L"Track " + std::to_wstring(i)});
    const int shadow = static_cast<int>(std::lround(glass::menuShadow * pad.scale()));
    const auto inside = [&] {
        for (const HWND h : popups()) {
            RECT r;
            GetWindowRect(h, &r);
            InflateRect(&r, -shadow, -shadow);
            const RECT& w = monitor.rcWork;
            CHECK(r.left >= w.left && r.top >= w.top && r.right <= w.right && r.bottom <= w.bottom);
        }
    };
    const POINT corner{monitor.rcWork.right - 2, monitor.rcWork.bottom - 2};
    menuWithKeys(pad.hwnd(), corner, sampleMenu(), {'A'}, inside);
    menuWithKeys(pad.hwnd(), corner, tall, {VK_END}, inside);
    CHECK_EQ(menuWithKeys(pad.hwnd(), corner, tall, {VK_END, VK_RETURN}).id, 120);
}

// The light pixels of a picture on solid ground: words, ticks and arrows.
struct Ink {
    explicit Ink(const Picture& p) : picture(p) {}
    const Picture& picture;
    bool at(int x, int y) const { return (picture.at(x, y) & 255) > 0x70; }
    bool column(int x) const {
        for (int y = 0; y < picture.h; ++y) if (at(x, y)) return true;
        return false;
    }
    int last() const {
        int x = picture.w - 1;
        while (x > 0 && !column(x)) --x;
        return x;
    }
    int count() const {
        int n = 0;
        for (int y = 0; y < picture.h; ++y) for (int x = 0; x < picture.w; ++x) n += at(x, y);
        return n;
    }
};

struct SolidAtScale {                             // as on a monitor with this scale, without glass
    explicit SolidAtScale(float scale) { forceScale(scale); forceGlass(false); }
    ~SolidAtScale() { forceGlass(std::nullopt); forceScale(0); }
};

TEST(menu_lines_are_shown_in_full) {
    std::array<std::wstring, 4> texts;            // that need all of their last DIP; four widths in a row, one of them ends in the middle of a pixel
    for (int i = 0; i < 1000; ++i) {
        const std::wstring text = std::wstring(i % 10 + 1, L'i') + std::wstring(i / 10 % 10, L'n') + std::wstring(i / 100, L'a');
        const float w = measureText(text, TextStyle::Body), whole = std::ceil(w);
        if (whole - w < 0.08f) texts[static_cast<size_t>(whole) % 4] = text;
    }
    for (const float scale : {1.0f, 1.25f, 1.5f, 1.75f}) {
        const SolidAtScale as(scale);
        Pad pad;
        for (const std::wstring& text : texts) {
            const auto inkOf = [&](std::vector<MenuItem> items) {
                int ink = 0;
                menuWithKeys(pad.hwnd(), {200, 200}, items, {}, [&] {
                    for (const HWND h : popups()) ink = Ink(capture(h)).count();
                });
                return ink;
            };
            const int alone = inkOf({{.id = 1, .text = text}});
            const int beside = inkOf({{.id = 1, .text = text}, {.id = 2, .text = std::wstring(80, L'\u00A0')}});    // the same with room to spare
            CHECK(alone > 0);
            CHECK_EQ(alone, beside);
        }
    }
}

TEST(a_very_long_name_stays_in_its_menu) {
    Pad pad;
    MONITORINFO monitor{sizeof monitor};
    GetMonitorInfoW(MonitorFromWindow(pad.hwnd(), MONITOR_DEFAULTTOPRIMARY), &monitor);
    const RECT& w = monitor.rcWork;
    const SolidAtScale as(1.5f);
    const std::wstring name(600, L'W'), keys = L"Ctrl+O";
    const int shadow = std::lround(glass::menuShadow * 1.5f), beside = std::lround(measureText(keys, TextStyle::Body) * 1.5f);
    const std::vector<MenuItem> items{{.id = 1, .text = L"Tracks", .children = {{.id = 11, .text = name, .shortcut = keys}, {.id = 12, .text = L"Off"}}}};
    const auto frame = [&](HWND h) {
        RECT r;
        GetWindowRect(h, &r);
        InflateRect(&r, -shadow, -shadow);
        CHECK(r.left >= w.left && r.top >= w.top && r.right <= w.right && r.bottom <= w.bottom);
        return r;
    };
    menuWithKeys(pad.hwnd(), {w.left + 300, w.top + 100}, items[0].children, {}, [&] {
        for (const HWND h : popups()) {
            frame(h);
            const Picture picture = capture(h);
            const Ink ink(picture);
            const int start = ink.last() - beside;                                                     // of the shortcut
            for (int x = start - 12; x < start - 3; ++x) CHECK_EQ(ink.column(x), false);               // the name ends before it
            CHECK(ink.column(start - 60));
        }
    });
    for (const POINT where : {POINT{w.left + 100, w.top + 100}, POINT{w.right - 300, w.top + 100}}) {
        bool both = false;
        menuWithKeys(pad.hwnd(), where, items, {VK_DOWN, VK_RIGHT}, [&] {
            const std::vector<HWND> open = popups();
            if (open.size() != 2) return;
            both = true;
            RECT shared;
            const RECT a = frame(open[0]), b = frame(open[1]);
            CHECK_EQ(IntersectRect(&shared, &a, &b), FALSE);                                           // beside its parent, not on it
        });
        CHECK(both);
    }
}

TEST(menus_are_solid_without_glass) {
    struct White : Window {
        void onPaint(Painter& p, Size s) override { p.fill({0, 0, s.w, s.h}, rgb(0xFFFFFF)); }
    } main;
    main.create({.exStyle = WS_EX_TOOLWINDOW, .bounds = {80, 80, 80 + 800, 80 + 600}, .activates = false});
    main.paintNow();
    ShowWindow(main.hwnd(), SW_SHOWNOACTIVATE);
    pretendGlass(GlassConditions{});
    struct Look { uint32_t ground = 0, line = 0; bool white = false; };
    const auto look = [&](bool glass) {
        Look seen;
        forceGlass(glass);
        menuWithKeys(main.hwnd(), {120, 120}, sampleMenu(), {VK_DOWN, VK_DOWN, VK_DOWN}, [&] {     // the third one, after a separator
            std::vector<HWND> open = popups();
            std::erase(open, main.hwnd());
            if (open.size() != 1) return;
            const Picture menu = capture(open[0]);
            const float s = main.scale();
            const int left = std::lround((glass::menuShadow + 6) * s), top = std::lround((glass::menuShadow + 6 + 2 * 28 + 9) * s), h = std::lround(28 * s);
            seen.ground = menu.at(left - 3, top + h / 2);
            seen.line = menu.at(left + 3, top + h / 2);
            for (int y = top + 4; y < top + h - 4; ++y)
                for (int x = left + 4; x < menu.w - left - 4; ++x) seen.white |= menu.at(x, y) == 0xFFFFFF;
        });
        return seen;
    };
    const Look solid = look(false), blurred = look(true);
    forceGlass(std::nullopt);
    pretendGlass(std::nullopt);
    CHECK_EQ(solid.ground, 0x26272Bu);
    CHECK((blurred.ground & 255) > 0x50);                                                              // the white window shines through
    for (const Look& each : {solid, blurred}) {
        CHECK_EQ(each.line, 0x1570EEu);                                                                // blue under the pointer
        CHECK(each.white);                                                                             // with white words
    }
}

TEST(panel_stays_on_the_monitor_and_closes) {
    Pad pad;
    struct Plain : Panel {} panel;
    int changes = 0;
    panel.onVisibility = [&] { ++changes; };
    MONITORINFO monitor{sizeof monitor};
    GetMonitorInfoW(MonitorFromWindow(pad.hwnd(), MONITOR_DEFAULTTOPRIMARY), &monitor);
    const RECT& w = monitor.rcWork;
    SetWindowPos(pad.hwnd(), nullptr, w.left, w.top, w.right - w.left, w.bottom - w.top, SWP_NOZORDER | SWP_NOACTIVATE);   // no room beside it
    REQUIRE(panel.createPanel(pad.hwnd(), L"Audio Effects", {300, 200}));
    EnableWindow(panel.hwnd(), FALSE);            // shows without taking the focus
    panel.show();
    CHECK(panel.isShown());
    RECT r;
    GetWindowRect(panel.hwnd(), &r);
    const int around = std::lround(glass::panelShadow * panel.scale());
    InflateRect(&r, -around, -around);
    CHECK(r.left >= w.left && r.top >= w.top && r.right <= w.right && r.bottom <= w.bottom);
    const int line = r.top + std::lround(19 * panel.scale());                                          // the middle of the title
    const auto what = [&](LONG x) { return SendMessageW(panel.hwnd(), WM_NCHITTEST, 0, MAKELPARAM(x, line)); };
    CHECK_EQ(what(r.left + 5), LRESULT{HTCAPTION});
    CHECK_EQ(what(r.left - 5), LRESULT{HTTRANSPARENT});
    LONG from = r.left;
    while (from < r.right && what(from) != HTCLIENT) ++from;                                           // the title drags the panel, but not where the x is
    LONG to = from;
    while (to < r.right && what(to) == HTCLIENT) ++to;
    CHECK_NEAR((to - from) / panel.scale(), 28, 1);
    CHECK(from > (r.left + r.right) / 2 && what(to) == HTCAPTION);                                     // at the right, a little away from the edge
    const LPARAM x = MAKELPARAM((from + to) / 2 - r.left + around, line - r.top + around);
    SendMessageW(panel.hwnd(), WM_MOUSEMOVE, 0, x);
    SendMessageW(panel.hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, x);
    CHECK(panel.isShown());
    SendMessageW(panel.hwnd(), WM_LBUTTONUP, 0, x);
    CHECK_EQ(panel.isShown(), false);
    CHECK_EQ(changes, 2);
}

TEST(tooltip_waits_and_leaves) {
    Pad pad;
    auto* group = pad.root().emplace<ButtonGroup>();
    group->setItems({{.id = 1, .icon = Icon::Play, .tooltip = L"Play"}});
    group->setBounds({10, 10, 30, 22});
    pad.rest({20, 20});
    pump(300);
    CHECK_EQ(tooltipVisible(), false);
    pump(400);
    CHECK(tooltipVisible());
    pad.move({200, 200});
    CHECK_EQ(tooltipVisible(), false);
    pad.rest({20, 20});
    pad.down({20, 20});                           // a click silences it
    pad.up({20, 20});
    pump(700);
    CHECK_EQ(tooltipVisible(), false);
}

}  // namespace
