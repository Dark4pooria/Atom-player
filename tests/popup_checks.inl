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
    const int shadow = static_cast<int>(std::lround(16 * pad.scale()));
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
    InflateRect(&r, -std::lround(20 * panel.scale()), -std::lround(20 * panel.scale()));
    CHECK(r.left >= w.left && r.top >= w.top && r.right <= w.right && r.bottom <= w.bottom);
    CHECK_EQ(SendMessageW(panel.hwnd(), WM_NCHITTEST, 0, MAKELPARAM(r.left + 150, r.top + 8)), LRESULT{HTCAPTION});
    CHECK_EQ(SendMessageW(panel.hwnd(), WM_NCHITTEST, 0, MAKELPARAM(r.left - 5, r.top + 8)), LRESULT{HTTRANSPARENT});
    const LPARAM x = MAKELPARAM(std::lround((20 + 11) * panel.scale()), std::lround((20 + 11) * panel.scale()));
    SendMessageW(panel.hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, x);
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
