// Behaviour of the main window, driven by real window messages.

// How the window draws in the checks: they all run a second time with the engine in its own window.
Ways ways;

struct Fixture : Preview {
    explicit Fixture(SIZE dips = {960, 620}, Ways as = ways) : Preview(as) {
        plain = 0x3070B0;
        REQUIRE(open(GetDpiForSystem() / 96.0f, dips));
        SendMessageW(hwnd(), WM_ACTIVATEAPP, TRUE, 0);
    }
    HWND hwnd() const { return window.hwnd(); }
    HWND host() const { return hostOf(hwnd()); }
    bool shows(std::string_view name) const { return find(name).has_value(); }
    bool inVideoView() const {                              // there the picture is as wide as the window
        const std::optional<ui::Rect> shown = find("picture");
        return !shows("list") && shown && shown->w == window.size().w;
    }
    void play() {
        app.openPaths(kFiles, App::Open::PlayNow);
        app.togglePlay();                                   // paused, so that only the test moves the position
    }
    void key(WPARAM vk, HWND to = nullptr, bool alt = false) {
        const LPARAM context = alt ? KF_ALTDOWN << 16 : 0;
        handle({to ? to : hwnd(), static_cast<UINT>(alt ? WM_SYSKEYDOWN : WM_KEYDOWN), vk, 1 | context});
        handle({to ? to : hwnd(), static_cast<UINT>(alt ? WM_SYSKEYUP : WM_KEYUP), vk, 0xC0000001 | context});
    }
    void handle(const MSG& msg) {
        if (!window.handleKey(msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        pump(0);
    }
    void press(ui::Point p) {
        hover(p);
        SendMessageW(hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, px(p));
    }
    void release(ui::Point p) { SendMessageW(hwnd(), WM_LBUTTONUP, 0, px(p)); }
    void click(ui::Point p) {
        press(p);
        release(p);
    }
    void doubleClick(ui::Point p) {
        click(p);
        SendMessageW(hwnd(), WM_LBUTTONDBLCLK, MK_LBUTTON, px(p));
        release(p);
    }
    ui::Point row(int index) const {
        const ui::Rect first = place("row0");
        return {first.x + first.w * 0.4f, first.y + ui::theme::row * (index + 0.5f)};
    }
    LRESULT hit(ui::Point p) const {
        POINT at{std::lround(p.x * window.scale()), std::lround(p.y * window.scale())};
        ClientToScreen(hwnd(), &at);
        return SendMessageW(hwnd(), WM_NCHITTEST, 0, MAKELPARAM(at.x, at.y));
    }
    void wheel(ui::Point p, int notches) {
        POINT at{std::lround(p.x * window.scale()), std::lround(p.y * window.scale())};
        ClientToScreen(hwnd(), &at);
        SendMessageW(hwnd(), WM_MOUSEWHEEL, MAKEWPARAM(0, notches * WHEEL_DELTA), MAKELPARAM(at.x, at.y));
    }
    template <class Kind> const Kind& first() {              // of the widgets of this kind
        struct Open : ui::Widget { static const auto& children(const ui::Widget& w) { return w.*&Open::children_; } };
        const auto find = [](const auto& self, const ui::Widget& w) -> const Kind* {
            if (const auto* wanted = dynamic_cast<const Kind*>(&w)) return wanted;
            for (const auto& child : Open::children(w)) if (const auto* wanted = self(self, *child)) return wanted;
            return nullptr;
        };
        return *find(find, window.root());
    }
    std::wstring searchText() { return first<ui::SearchField>().text(); }
    void drop(const std::vector<std::wstring>& names) {   // as Explorer does with WM_DROPFILES
        std::wstring list;
        for (const std::wstring& name : names) list += name + L'\0';
        list += L'\0';
        const HGLOBAL files = GlobalAlloc(GHND, sizeof(DROPFILES) + list.size() * 2);
        REQUIRE(files != nullptr);
        auto* head = static_cast<DROPFILES*>(GlobalLock(files));
        head->pFiles = sizeof(DROPFILES);
        head->fWide = TRUE;
        memcpy(head + 1, list.data(), list.size() * 2);
        GlobalUnlock(files);
        SendMessageW(hwnd(), WM_DROPFILES, reinterpret_cast<WPARAM>(files), 0);      // the window frees it
    }
    LRESULT copyData(ULONG_PTR kind, const std::wstring& block, size_t bytes) const {
        COPYDATASTRUCT data{kind, static_cast<DWORD>(bytes), const_cast<wchar_t*>(block.data())};
        return SendMessageW(hwnd(), WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data));
    }
};

std::wstring here(const wchar_t* name) {                    // full path of a file in the current folder
    wchar_t path[MAX_PATH];
    GetFullPathNameW(name, MAX_PATH, path, nullptr);
    return path;
}

TEST(command_line_takes_files_and_known_switches_only) {
    const CommandLine c = parseCommandLine(L"player.exe \"a b.mkv\" --new-window --nonsense --log=C:\\x.log --data-dir=C:\\d C:\\v\\c.mp4 D:\\");
    CHECK(c.newWindow);
    CHECK_EQ(c.logFile, std::wstring(L"C:\\x.log"));
    CHECK_EQ(c.dataDir, std::wstring(L"C:\\d"));
    REQUIRE(c.paths.size() == 3);
    CHECK_EQ(c.paths[0], here(L"a b.mkv"));
    CHECK_EQ(c.paths[1], std::wstring(L"C:\\v\\c.mp4"));
    CHECK_EQ(c.paths[2], std::wstring(L"D:\\"));
}

TEST(command_line_refuses_addresses_and_devices) {
    CHECK(parseCommandLine(L"p http://example.com/a.mp4 \\\\.\\PhysicalDrive0 \\\\.\\pipe\\x \\\\?\\GLOBALROOT\\Device\\x concat:C:\\a.mp4|C:\\b.mp4 C:\\a.mp4:stream nul").paths.empty());
}

TEST(command_line_feed_must_be_this_computer) {
    CHECK_EQ(parseCommandLine(L"p --update-feed=http://127.0.0.1:8123/latest").updateFeed, std::wstring(L"http://127.0.0.1:8123/latest"));
    for (const wchar_t* bad : {L"http://127.0.0.1.example.com/", L"http://127.0.0.1@example.com/", L"http://127.0.0.1:80@example.com/", L"https://example.com/",
                               L"https://api.github.com/repos/x/y/releases/latest", L"http://localhost/", L"file:///C:/x"})
        CHECK_EQ(parseCommandLine((std::wstring(L"p --update-feed=") + bad).c_str()).updateFeed, std::wstring());
}

TEST(paths_survive_the_way_to_the_other_window) {
    const std::vector<std::wstring> paths{L"C:\\a.mp4", L"C:\\b c\\\u00FCber.mkv"};
    const std::wstring block = packPaths(paths);
    CHECK(unpackPaths(std::as_bytes(std::span(block))) == paths);
    CHECK(unpackPaths(std::as_bytes(std::span(block).first(block.size() - 1))) == paths);     // the last end may be missing
}

TEST(left_and_right_always_skip) {
    Fixture f;
    f.play();
    f.app.seekFraction(0.5, false);
    double at = f.app.displayPosition();
    const auto skips = [&](HWND to = nullptr) {
        f.key(VK_RIGHT, to);
        CHECK_NEAR(f.app.displayPosition(), at + 10, 0.01);
        f.key(VK_RIGHT, to);
        f.key(VK_LEFT, to);
        f.key(VK_LEFT, to);
        CHECK_NEAR(f.app.displayPosition(), at, 0.01);
    };
    skips();                                                // video view
    f.window.toggleLibrary();
    skips();                                                // list
    f.window.focusSearch();
    f.key('A');
    skips();                                                // search field with text
    f.key(VK_MENU, nullptr, true);
    skips();                                                // menu bar
    f.window.toggleAudioEffects();
    const HWND panel = FindWindowW(nullptr, L"Audio Effects");
    REQUIRE(panel != nullptr);
    skips(panel);
    f.key(VK_ESCAPE);                                       // of the menu row
    f.press(f.middle("volume"));                            // the slider is held
    at = f.app.displayPosition();
    skips();
    f.release(f.middle("volume"));
}

TEST(letters_belong_to_the_focused_search_field) {
    Fixture f;
    f.play();
    f.window.focusSearch();
    CHECK(!f.inVideoView());
    f.key('M');
    f.key(VK_SPACE);
    CHECK(!f.app.muted());
    CHECK(f.app.player().paused);
    f.key(VK_ESCAPE);                                       // clears
    f.key(VK_ESCAPE);                                       // leaves
    f.key('M');
    f.key(VK_SPACE);
    CHECK(f.app.muted());
    CHECK(!f.app.player().paused);
}

TEST(the_search_field_takes_every_kind_of_character) {
    Fixture f;
    f.play();
    f.window.focusSearch();
    const std::wstring other = L"[\u00EA\u65E5\u672C";      // from AltGr, a dead accent and an input method
    for (const wchar_t c : other) SendMessageW(f.hwnd(), WM_CHAR, c, 1);
    CHECK_EQ(f.searchText(), other);
    const double speed = f.app.player().speed;
    f.key(VK_OEM_6);                                        // a dead accent on German and French keyboards
    f.key(VK_OEM_4);
    CHECK_EQ(f.app.player().speed, speed);
    f.key(VK_ESCAPE);
    f.key('A');
    f.key('B');
    CHECK_EQ(f.searchText(), std::wstring(L"ab"));          // each key once
    f.key(VK_ESCAPE);
    f.key(VK_ESCAPE);
    SendMessageW(f.hwnd(), WM_CHAR, L'x', 1);
    CHECK_EQ(f.searchText(), std::wstring());               // without the focus every letter is a command
    f.key(VK_OEM_6);
    CHECK(f.app.player().speed > speed);
}

TEST(input_methods_only_while_searching) {
    Fixture f;
    const auto allowed = [&] {
        const HIMC context = ImmGetContext(f.hwnd());
        ImmReleaseContext(f.hwnd(), context);
        return context != nullptr;
    };
    f.play();
    f.key('L');
    CHECK(!allowed());                                      // else it takes the letters that are commands
    f.window.focusSearch();
    CHECK(allowed());
    f.key(VK_ESCAPE);
    CHECK(!allowed());
    f.window.focusSearch();
    f.key(VK_F11);
    CHECK(!allowed());
    f.key(VK_ESCAPE);
}

TEST(the_view_follows_what_the_user_does) {
    Fixture f;
    CHECK(f.shows("open") && !f.shows("picture"));
    f.play();
    CHECK(f.inVideoView());
    f.key('L');
    CHECK(!f.inVideoView());
    CHECK(f.shows("picture"));                              // small, in the sidebar
    f.key('N');
    CHECK(!f.inVideoView());                                // the next file does not disturb
    f.doubleClick(f.row(3));
    CHECK_EQ(f.app.playlist().current(), size_t{3});
    CHECK(f.inVideoView());
    f.key('L');
    f.click(f.middle("picture"));
    CHECK(f.inVideoView());
    f.key('S');
    CHECK(f.shows("list"));
    CHECK(!f.shows("picture"));
}

// Also with automatic updates: after two failed attempts the program waits for a click.
TEST(an_update_that_waits_for_the_user_has_a_button) {
    Fixture f;
    f.play();
    using Stage = UpdateStatus::Stage;
    for (const bool list : {false, true}) {
        if (list) f.key('L');
        CHECK(!f.shows("update"));
        for (const Stage stage : {Stage::Available, Stage::Downloading, Stage::Ready, Stage::Idle}) {
            const_cast<UpdateStatus&>(f.app.updater().status()) = {.stage = stage, .newVersion = "2.1.0"};
            for (const bool automatic : {true, false}) {
                f.app.setAutoUpdate(automatic);
                CHECK_EQ(f.shows("update"), stage == Stage::Available || stage == Stage::Ready);
            }
        }
    }
}

TEST(a_removed_file_does_not_open_the_video_view) {
    Fixture f;
    f.play();
    f.key('L');
    f.click(f.row(0));
    f.key(VK_DELETE);
    CHECK_EQ(f.app.playlist().size(), kFiles.size() - 1);
    CHECK(!f.app.stopped());
    CHECK(!f.inVideoView());
}

TEST(full_screen_covers_the_monitor_and_comes_back) {
    Fixture f;
    f.play();
    MONITORINFO monitor{sizeof monitor};
    GetMonitorInfoW(MonitorFromWindow(f.hwnd(), MONITOR_DEFAULTTONEAREST), &monitor);
    for (const bool maximized : {false, true}) {
        if (maximized) ShowWindow(f.hwnd(), SW_SHOWMAXIMIZED);
        RECT before, now, video;
        GetWindowRect(f.hwnd(), &before);
        f.key('F');
        GetWindowRect(f.hwnd(), &now);
        video = f.window.toScreen(f.place("picture"));
        f.key(VK_ESCAPE);
        CHECK(EqualRect(&now, &monitor.rcMonitor) != FALSE);
        CHECK(EqualRect(&video, &monitor.rcMonitor) != FALSE);
        GetWindowRect(f.hwnd(), &now);
        CHECK(EqualRect(&now, &before) != FALSE);
        CHECK((IsZoomed(f.hwnd()) != FALSE) == maximized);
    }
}

TEST(leaving_full_screen_finds_a_monitor_that_is_there) {
    for (const bool maximized : {false, true}) {
        Fixture f;
        f.play();
        SetWindowPos(f.hwnd(), nullptr, 30000, 200, 900, 600, SWP_NOZORDER | SWP_NOACTIVATE);      // on a screen that is gone by now
        if (maximized) SetWindowLongPtrW(f.hwnd(), GWL_STYLE, GetWindowLongPtrW(f.hwnd(), GWL_STYLE) | WS_MAXIMIZE);
        f.key('F');
        f.key(VK_ESCAPE);
        const HMONITOR monitor = MonitorFromWindow(f.hwnd(), MONITOR_DEFAULTTONULL);
        REQUIRE(monitor != nullptr);
        MONITORINFO info{sizeof info};
        GetMonitorInfoW(monitor, &info);
        RECT shown, both;
        GetClientRect(f.hwnd(), &shown);
        MapWindowPoints(f.hwnd(), nullptr, reinterpret_cast<POINT*>(&shown), 2);
        UnionRect(&both, &shown, &info.rcWork);
        CHECK(EqualRect(&both, &info.rcWork) != FALSE);                                            // all of it can be seen
        if (maximized) CHECK(std::abs((shown.right - shown.left) - (info.rcWork.right - info.rcWork.left)) <= 2);
    }
}

TEST(a_maximised_window_fills_the_work_area) {
    Fixture f;
    ShowWindow(f.hwnd(), SW_SHOWMAXIMIZED);
    MONITORINFO monitor{sizeof monitor};
    GetMonitorInfoW(MonitorFromWindow(f.hwnd(), MONITOR_DEFAULTTONEAREST), &monitor);
    RECT client;
    GetClientRect(f.hwnd(), &client);
    MapWindowPoints(f.hwnd(), nullptr, reinterpret_cast<POINT*>(&client), 2);
    for (const auto edge : {&RECT::left, &RECT::top, &RECT::right, &RECT::bottom}) CHECK(std::abs(client.*edge - monitor.rcWork.*edge) <= 2);
}

TEST(the_frame_behaves_like_a_window) {
    Fixture f;
    const auto edges = [&] {
        CHECK_EQ(f.hit({300, 1}), LRESULT{HTTOP});
        CHECK_EQ(f.hit({1, 1}), LRESULT{HTTOPLEFT});
        CHECK_EQ(f.hit({-4, 300}), LRESULT{HTLEFT});
        CHECK_EQ(f.hit({300, 300}), LRESULT{HTCLIENT});
        CHECK_EQ(f.hit(f.middle("close")), LRESULT{HTCLIENT});
        CHECK_EQ(f.hit(f.middle("minimize")), LRESULT{HTCLIENT});
        CHECK_EQ(f.hit(f.middle("maximize")), LRESULT{HTMAXBUTTON});
        CHECK_EQ(f.hit(f.middle("menu")), LRESULT{HTCLIENT});
    };
    edges();
    const ui::Rect open = f.place("open"), search = f.place("search"), folder = f.place("menu");
    CHECK_EQ(f.hit({(folder.right() + search.x) / 2, open.y + open.h / 2}), LRESULT{HTCAPTION});     // between the tools
    CHECK_EQ(f.hit({60, 28}), LRESULT{HTCAPTION});          // the head of the sidebar
    f.play();
    edges();
    CHECK_EQ(f.hit(f.middle("title")), LRESULT{HTCAPTION});
    SetWindowPos(f.hwnd(), nullptr, 0, 0, 10, 10, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    RECT client;
    GetClientRect(f.hwnd(), &client);
    CHECK_EQ(client.right, std::lround(480 * f.window.scale()));
    CHECK_EQ(client.bottom, std::lround(320 * f.window.scale()));
}

TEST(the_place_is_remembered_and_corrected) {
    RECT r;
    {
        Fixture f;
        SetWindowPos(f.hwnd(), nullptr, 90, 80, 700, 500, SWP_NOZORDER | SWP_NOACTIVATE);
        ShowWindow(f.hwnd(), SW_SHOWMAXIMIZED);
        SendMessageW(f.hwnd(), WM_CLOSE, 0, 0);
        const Settings& s = f.app.settings();
        CHECK(s.maximized);
        CHECK(s.windowX == 90 && s.windowY == 80 && s.windowW == 700 && s.windowH == 500);
        r = WindowFrame::startBounds(s);
        CHECK(r.left == 90 && r.top == 80 && r.right == 790 && r.bottom == 580);
    }
    Settings lost;
    lost.windowX = lost.windowY = 90000;
    lost.windowW = lost.windowH = 700;
    r = WindowFrame::startBounds(lost);
    CHECK(MonitorFromRect(&r, MONITOR_DEFAULTTONULL) != nullptr);
    lost.windowX = INT_MAX - 5;
    r = WindowFrame::startBounds(lost);
    CHECK(MonitorFromRect(&r, MONITOR_DEFAULTTONULL) != nullptr);
}

TEST(files_from_a_second_start_play) {
    Fixture f;
    f.play();
    const size_t before = f.app.playlist().size();
    const std::wstring block = packPaths({L"C:\\Videos\\New one.mp4", L"C:\\Videos\\New two.mp4"});
    Sleep(1);
    CHECK_EQ(f.copyData(MainWindow::kOpenFilesCopyData, block, block.size() * 2), LRESULT{TRUE});
    pump(0);
    CHECK_EQ(f.app.playlist().size(), before + 2);
    CHECK_EQ(f.app.playlist().current(), before);
}

TEST(a_dropped_file_plays_even_right_after_a_start) {
    Fixture f;
    f.play();
    const std::wstring block = packPaths({L"C:\\Videos\\First.mp4"});
    f.copyData(MainWindow::kOpenFilesCopyData, block, block.size() * 2);
    pump(0);
    const size_t before = f.app.playlist().size();
    f.drop({L"C:\\Videos\\Dropped.mp4"});
    CHECK_EQ(f.app.playlist().size(), before + 1);
    CHECK_EQ(f.app.playlist().current(), before);
}

// Dropped names that may not be opened get the same answer as from anywhere else, instead of nothing at all.
TEST(refused_dropped_names_are_answered) {
    Fixture f;
    f.play();
    const size_t before = f.app.playlist().size();
    REQUIRE(f.app.notice().empty());
    f.drop({L"\\\\.\\pipe\\x", L"\\\\.\\PhysicalDrive0", L"http://example.com/a.mp4"});
    CHECK_EQ(f.app.playlist().size(), before);
    CHECK_EQ(f.app.notice(), std::wstring(L"Only files on this PC or in shared folders can be opened."));
}

// A bare stream of pictures has no times. Its timeline takes no clicks: the engine could not go there.
TEST(a_file_without_times_has_no_timeline_to_click) {
    Fixture f;
    f.app.openPaths({L"C:\\Videos\\Camera.h264", L"C:\\Videos\\Harbour at dawn.mkv"}, App::Open::PlayNow);
    f.app.togglePlay();
    REQUIRE(!f.app.player().seekable);
    REQUIRE(f.app.player().duration > 0);                   // known, and still nothing to click
    REQUIRE(f.shows("track"));
    const ui::Rect bar = f.place("track");
    const double at = f.app.displayPosition();
    f.click({bar.x + bar.w * 0.7f, bar.y + bar.h / 2});
    CHECK_NEAR(f.app.displayPosition(), at, 1e-9);
    f.app.playIndex(1);                                     // with times the same click moves
    f.app.togglePlay();
    REQUIRE(f.app.player().seekable);
    f.click({bar.x + bar.w * 0.7f, bar.y + bar.h / 2});
    CHECK(f.app.displayPosition() > at + 60);
}

TEST(strange_data_from_other_programs_changes_nothing) {
    Fixture f;
    f.play();
    const size_t before = f.app.playlist().size();
    const ULONG_PTR kind = MainWindow::kOpenFilesCopyData;
    const std::wstring good = packPaths({L"C:\\a.mp4"}), huge(4 << 20, L'a'), longPath = std::wstring(L"C:\\") + std::wstring(40000, L'a') + L'\0';
    CHECK_EQ(f.copyData(0, good, good.size() * 2), LRESULT{FALSE});
    CHECK_EQ(f.copyData(kind + 1, good, good.size() * 2), LRESULT{FALSE});
    CHECK_EQ(f.copyData(kind, good, good.size() * 2 - 1), LRESULT{FALSE});
    CHECK_EQ(f.copyData(kind, huge, huge.size() * 2), LRESULT{FALSE});
    CHECK_EQ(f.copyData(kind, longPath, longPath.size() * 2), LRESULT{FALSE});
    const std::wstring address = std::wstring(L"http://example.com/a.mp4") + L'\0';
    CHECK_EQ(f.copyData(kind, address, address.size() * 2), LRESULT{FALSE});
    pump(0);
    CHECK_EQ(f.app.playlist().size(), before);
}

TEST(the_mouse_on_the_video_and_media_keys_work) {
    Fixture f;
    f.play();
    const ui::Point film{300, 200};
    const LONG_PTR style = GetWindowLongPtrW(f.hwnd(), GWL_STYLE);
    f.click(film);
    CHECK(f.app.player().paused && f.inVideoView());        // a click does nothing
    const int volume = f.app.audio().volume;
    f.wheel(film, 1);
    CHECK_EQ(f.app.audio().volume, volume + 5);
    f.doubleClick(film);
    pump(0);
    CHECK(GetWindowLongPtrW(f.hwnd(), GWL_STYLE) != style);
    f.doubleClick(film);
    pump(0);
    CHECK_EQ(GetWindowLongPtrW(f.hwnd(), GWL_STYLE), style);
    const size_t current = f.app.playlist().current();
    SendMessageW(f.hwnd(), WM_APPCOMMAND, 0, MAKELPARAM(0, APPCOMMAND_MEDIA_PLAY_PAUSE));
    CHECK(!f.app.player().paused);
    SendMessageW(f.hwnd(), WM_APPCOMMAND, 0, MAKELPARAM(0, APPCOMMAND_MEDIA_NEXTTRACK));
    CHECK_EQ(f.app.playlist().current(), current + 1);
    SendMessageW(f.hwnd(), WM_APPCOMMAND, 0, MAKELPARAM(0, APPCOMMAND_MEDIA_STOP));
    CHECK(f.app.stopped());
}

// It floats: the film stays where it is.
TEST(alt_shows_the_menu_bar_over_the_video) {
    Fixture f;
    f.play();
    CHECK(!f.shows("menu0"));
    f.key(VK_MENU, nullptr, true);
    REQUIRE(f.shows("menu0") && f.shows("menu6"));
    CHECK(f.place("menu0").y >= f.place("close").bottom());
    CHECK(f.inVideoView());
    f.key(VK_ESCAPE);
    CHECK(!f.shows("menu0"));
    CHECK(f.inVideoView());
    f.key('L');
    f.key(VK_MENU, nullptr, true);
    CHECK(f.shows("menu0") && f.shows("list"));             // the same over the list
    f.key('L');
    CHECK(!f.shows("menu0"));
}

TEST(closing_ends_the_program_even_under_an_open_menu) {
    Fixture f;
    f.play();
    PostMessageW(f.hwnd(), WM_RBUTTONDOWN, MK_RBUTTON, f.px({300, 200}));
    PostMessageW(f.hwnd(), WM_RBUTTONUP, 0, f.px({300, 200}));
    static HWND main;
    main = f.hwnd();
    const UINT_PTR timer = SetTimer(nullptr, 0, 200, [](HWND, UINT, UINT_PTR id, DWORD) {
        KillTimer(nullptr, id);
        CHECK(ui::menuOpen());
        PostMessageW(main, WM_CLOSE, 0, 0);
    });
    CHECK(timer != 0);
    MSG msg;
    const ULONGLONG start = GetTickCount64();
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
    CHECK_EQ(msg.message, UINT{WM_QUIT});
    CHECK(GetTickCount64() - start < 900);
    CHECK(!IsWindow(main));
}
