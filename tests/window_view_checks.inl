// The two views, the life of the bars, the short way of the arrow keys and the ways in which the picture is drawn.

constexpr uint32_t kFilm = 0x3070B0, kSolidGlass = 0x26272B;

// What Windows says of the real mouse is lost meanwhile: it lies somewhere, and in full screen on our window. That of the checks is sent, not posted.
struct OnlyOurMouse {
    const HHOOK hook = SetWindowsHookExW(WH_GETMESSAGE, [](int code, WPARAM w, LPARAM l) -> LRESULT {
        MSG& msg = *reinterpret_cast<MSG*>(l);
        for (const UINT real : {WM_MOUSEMOVE, WM_MOUSELEAVE, WM_NCMOUSEMOVE, WM_NCMOUSELEAVE}) if (code == HC_ACTION && msg.message == real) msg.message = WM_NULL;
        return CallNextHookEx(nullptr, code, w, l);
    }, nullptr, GetCurrentThreadId());
    ~OnlyOurMouse() { UnhookWindowsHookEx(hook); }
};

struct Film : Fixture {                                     // plays, video view, bars on show
    OnlyOurMouse ours;
    explicit Film(SIZE dips = {960, 620}, Ways as = ways) : Fixture(dips, as) {
        app.openPaths(kFiles, App::Open::PlayNow);
        playAt(0, 42.5);
        pump(0);
    }
    bool bars() const { return shows("play") && shows("title"); }
    uint32_t colorAt(ui::Point p) const { return colorsAt({p}).front(); }
    std::vector<uint32_t> colorsAt(const std::vector<ui::Point>& points) const {     // on the screen, all in one picture
        RECT window_;
        GetWindowRect(hwnd(), &window_);
        const auto shot = scene::capture(hwnd());
        std::vector<uint32_t> colors;
        for (const ui::Point p : points) {
            POINT at{std::lround(p.x * window.scale()), std::lround(p.y * window.scale())};
            ClientToScreen(hwnd(), &at);
            colors.push_back(shot.at(at.x - window_.left, at.y - window_.top));
        }
        return colors;
    }
    void resize(int w, int h) {
        SetWindowPos(hwnd(), nullptr, 0, 0, std::lround(w * window.scale()), std::lround(h * window.scale()), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        pump(0);
    }
    // Until the bars are gone or the time is up. `rest`: where the mouse stays; Windows reports it again and again.
    double secondsWithBars(double limit, std::optional<ui::Point> rest = {}) {
        const double begin = log::nowMs();
        while (bars() && log::nowMs() - begin < limit * 1000) {
            if (rest) hover(*rest);
            pump(10);
        }
        return (log::nowMs() - begin) / 1000;
    }
    ui::Point bare() const {                                // glass of the bar without a button
        const ui::Rect play = place("play");
        return {play.x - 90, play.y + play.h / 2};
    }
    ui::Point onFilm() const {                              // where the real mouse is, if it is there: in full screen Windows speaks of it, too
        POINT mouse;
        GetCursorPos(&mouse);
        ScreenToClient(hwnd(), &mouse);
        const ui::Point p{mouse.x / window.scale(), mouse.y / window.scale()};
        const ui::Size size = window.size();
        return p.x > 0 && p.x < size.w - 10 && p.y > 100 && p.y < size.h - 130 ? p : ui::Point{300, 200};
    }
    double at() const { return app.displayPosition(); }
};

struct Pretend {                                            // conditions that this PC does not have
    explicit Pretend(const ui::GlassConditions& conditions) { set(conditions); }
    ~Pretend() { set({}); ui::pretendGlass(std::nullopt); }
    void set(const ui::GlassConditions& conditions) { ui::pretendGlass(conditions); ui::refreshGlass(); }
};

// ---- the bars --------------------------------------------------------------------------------------------------

TEST(bars_leave_and_come_back) {
    Film f;
    for (const bool full : {false, true}) {
        if (full) f.key('F');
        const ui::Point film = f.onFilm();
        f.hover(film);
        CHECK(f.bars());
        CHECK_NEAR(f.secondsWithBars(4), 2.5, 0.3);
        pump(300);                                          // the fade
        CHECK(!f.shows("close") && !f.shows("play") && !f.shows("track"));
        if (!ways.engineWindow) CHECK_COLOR(f.colorAt({60, 30}), kFilm, 2);        // nothing is left of them
        f.hover(film);                                      // the mouse has not moved: Windows only says so once more
        CHECK(!f.bars());
        f.hover({film.x + 10, film.y});
        CHECK(f.bars());
        pump(170);
        if (!ways.engineWindow) CHECK(difference(f.colorAt(f.bare()), kFilm) > 20);
    }
}

TEST(a_resting_mouse_does_not_keep_the_bars_but_one_on_them_does) {
    Film f;
    f.hover({300, 200});
    CHECK_NEAR(f.secondsWithBars(4, ui::Point{300, 200}), 2.5, 0.3);
    f.hover({310, 200});
    const ui::Point bare = f.bare(), title = f.middle("title");
    CHECK(f.secondsWithBars(3.2, bare) >= 3.2);
    CHECK(f.secondsWithBars(3.2, title) >= 3.2);
    f.hover({300, 200});
    CHECK_NEAR(f.secondsWithBars(4), 2.5, 0.3);
}

// The bar goes away from below the mouse, and the mouse does not move.
TEST(the_button_for_full_screen_does_not_keep_the_bars) {
    for (const bool list : {false, true}) {
        Film f;
        if (list) f.key('L');
        const ui::Point button = f.middle("full");
        for (const double begin = log::nowMs(); log::nowMs() - begin < 2700; pump(10)) f.hover(button);
        POINT at{std::lround(button.x * f.window.scale()), std::lround(button.y * f.window.scale())};
        ClientToScreen(f.hwnd(), &at);
        f.click(button);
        REQUIRE(f.window.size().w > 1000 && f.bars());
        ScreenToClient(f.hwnd(), &at);
        const ui::Point rest{at.x / f.window.scale(), at.y / f.window.scale()};
        CHECK(rest.y < f.place("track").y - 20);            // on the film now
        CHECK_NEAR(f.secondsWithBars(4, rest), 2.5, 0.3);
    }
}

// Between the film and the title Windows says "it has left" of the one after it has reported the other.
TEST(the_mouse_on_the_title_keeps_the_bars_however_it_got_there) {
    Film f;
    const ui::Point title = f.middle("title");
    POINT at{std::lround(title.x * f.window.scale()), std::lround(title.y * f.window.scale())};
    ClientToScreen(f.hwnd(), &at);
    f.hover({300, 200});
    SendMessageW(f.hwnd(), WM_NCMOUSEMOVE, HTCAPTION, MAKELPARAM(at.x, at.y));
    SendMessageW(f.hwnd(), WM_MOUSELEAVE, 0, 0);
    CHECK(f.secondsWithBars(3.2) >= 3.2);
    f.hover(f.bare());                                      // and the other way round
    SendMessageW(f.hwnd(), WM_NCMOUSELEAVE, 0, 0);
    CHECK(f.secondsWithBars(3.2) >= 3.2);
    SendMessageW(f.hwnd(), WM_MOUSELEAVE, 0, 0);            // out of the window
    CHECK_NEAR(f.secondsWithBars(4), 2.5, 0.3);
}

TEST(bars_stay_while_paused) {
    Film f;
    f.hover({300, 200});
    f.secondsWithBars(4);
    CHECK(!f.bars());
    f.app.togglePlay();                                     // by a key: the mouse rests
    CHECK(f.bars());
    CHECK(f.secondsWithBars(3.2) >= 3.2);
    f.app.togglePlay();
    CHECK_NEAR(f.secondsWithBars(4), 2.5, 0.3);
}

TEST(bars_stay_with_the_menu_row_and_a_drag) {
    Film f;
    f.key(VK_MENU, nullptr, true);
    CHECK(f.secondsWithBars(3) >= 3);
    f.key(VK_ESCAPE);
    f.press(f.middle("volume"));
    CHECK(f.secondsWithBars(3) >= 3);
    f.release(f.middle("volume"));
    CHECK(f.secondsWithBars(3) >= 3);                       // the mouse is still on the bar
    f.hover({300, 200});
    CHECK_NEAR(f.secondsWithBars(4), 2.5, 0.3);
}

TEST(a_sound_file_keeps_its_bars_in_the_video_view) {
    Film f;
    f.playAt(kSound, 20);
    REQUIRE(!f.shows("list"));
    CHECK(!f.shows("picture"));
    CHECK(f.secondsWithBars(3) >= 3);
}

TEST(a_hidden_bar_takes_no_click) {
    Film f;
    const ui::Point play = f.middle("play"), close = f.middle("close"), list = f.middle("switch");
    f.secondsWithBars(4);
    REQUIRE(!f.bars());
    for (const ui::Point p : {play, close, list}) {
        CHECK_EQ(f.hit(p), LRESULT{HTCLIENT});
        SendMessageW(f.hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, f.px(p));       // a touch brings no move before
        f.release(p);
    }
    pump(50);
    CHECK(!f.player().paused && IsWindow(f.hwnd()) && f.inVideoView());
}

// A touch on the hidden title: the move that calls the bars and the press arrive together, and nobody has seen the button.
TEST(a_button_of_the_title_has_to_be_seen_before_it_is_pressed) {
    Film f;
    const ui::Point close = f.middle("close"), list = f.middle("switch"), maximize = f.middle("maximize"), forward = f.middle("forward");
    const auto rest = [&f] {
        f.hover({300, 200});
        f.secondsWithBars(4);
        pump(300);
        return !f.bars();
    };
    for (const ui::Point p : {close, list}) {
        REQUIRE(rest());
        f.click(p);
        CHECK(f.bars());
        pump(50);
        REQUIRE(IsWindow(f.hwnd()));
        CHECK(f.inVideoView());
    }
    REQUIRE(rest());
    POINT at{std::lround(maximize.x * f.window.scale()), std::lround(maximize.y * f.window.scale())};
    ClientToScreen(f.hwnd(), &at);
    for (const UINT msg : {WM_NCMOUSEMOVE, WM_NCLBUTTONDOWN, WM_NCLBUTTONUP}) SendMessageW(f.hwnd(), msg, HTMAXBUTTON, MAKELPARAM(at.x, at.y));
    pump(50);
    CHECK(f.bars() && !IsZoomed(f.hwnd()));
    REQUIRE(rest());
    f.click(forward);                                       // skipping is always at once
    CHECK_NEAR(f.at(), 52.5, 0.01);
    pump(200);
    f.click(list);
    CHECK(!f.inVideoView());
}

TEST(without_bars_everything_else_works) {
    Film f({960, 620}, {.bare = true, .engineWindow = ways.engineWindow});
    f.hover({300, 200});
    f.hover({310, 210});
    CHECK(!f.bars() && !f.shows("play"));
    f.key(VK_RIGHT);
    CHECK_NEAR(f.at(), 52.5, 0.01);
    CHECK(!f.shows("sign"));
    f.key('L');
    CHECK(f.shows("list") && f.shows("play"));              // the bar of the list is no floating one
    f.key('L');
    f.key('F');
    f.key(VK_ESCAPE);
    CHECK(f.inVideoView());
}

TEST(an_open_panel_lights_its_button) {
    Film f;
    f.window.toggleAudioEffects();
    CHECK(f.window.effectsOpen());
    f.key(VK_ESCAPE);
    CHECK(!f.window.effectsOpen());
    f.key('L');
    f.window.toggleVideoEffects();
    CHECK(f.window.effectsOpen());
    f.window.toggleVideoEffects();
    CHECK(!f.window.effectsOpen());
}

TEST(the_mouse_works_on_bare_glass) {
    Film f;
    const int volume = f.app.audio().volume;
    f.wheel(f.bare(), 1);
    f.wheel(f.middle("title"), 1);
    CHECK_EQ(f.app.audio().volume, volume + 10);
    f.key(VK_MENU, nullptr, true);
    const ui::Rect last = f.place("menu6");
    f.wheel({last.x + 5, last.y + 5}, -1);
    CHECK_EQ(f.app.audio().volume, volume + 5);
    f.key(VK_ESCAPE);
    static int menus;
    menus = 0;
    for (const ui::Point p : {f.bare(), ui::Point{300, 200}}) {
        const UINT_PTR timer = SetTimer(nullptr, 0, 80, [](HWND, UINT, UINT_PTR id, DWORD) {
            KillTimer(nullptr, id);
            menus += ui::menuOpen();
            EnumThreadWindows(GetCurrentThreadId(), [](HWND window, LPARAM) -> BOOL { return SendMessageW(window, WM_CANCELMODE, 0, 0), TRUE; }, 0);
        });
        CHECK(timer != 0);
        SendMessageW(f.hwnd(), WM_RBUTTONDOWN, MK_RBUTTON, f.px(p));
        SendMessageW(f.hwnd(), WM_RBUTTONUP, 0, f.px(p));
    }
    CHECK_EQ(menus, 2);
}

// ---- the frame -------------------------------------------------------------------------------------------------

TEST(the_close_button_reaches_the_corner_when_maximised) {
    Film f;
    ShowWindow(f.hwnd(), SW_SHOWMAXIMIZED);
    for (const bool list : {false, true}) {
        if (list) f.key('L');
        const ui::Size size = f.window.size();
        CHECK_EQ(f.hit({size.w - 1, 0}), LRESULT{HTCLIENT});
        f.press({size.w - 1, 0});
        f.release({300, 300});                              // changed our mind
        pump(50);
        CHECK(IsZoomed(f.hwnd()) != FALSE && IsWindowVisible(f.hwnd()) != FALSE);
    }
    f.click({f.window.size().w - 1, 0});
    pump(300);
    CHECK(!IsWindow(f.hwnd()));
}

TEST(the_maximise_button_offers_snap_layouts_in_both_views) {
    Film f;
    for (const bool list : {false, true}) {
        if (list) f.key('L');
        const ui::Point button = f.middle("maximize");
        CHECK_EQ(f.hit(button), LRESULT{HTMAXBUTTON});      // Windows shows its layouts for this answer
        for (const bool zoomed : {true, false}) {
            const ui::Point now = f.middle("maximize");
            CHECK_EQ(f.hit(now), LRESULT{HTMAXBUTTON});
            SendMessageW(f.hwnd(), WM_NCLBUTTONDOWN, HTMAXBUTTON, 0);
            SendMessageW(f.hwnd(), WM_NCMOUSEMOVE, HTMAXBUTTON, 0);
            SendMessageW(f.hwnd(), WM_NCLBUTTONUP, HTMAXBUTTON, 0);
            pump(50);
            CHECK_EQ(IsZoomed(f.hwnd()) != FALSE, zoomed);
        }
    }
    f.key('L');
    f.secondsWithBars(4);
    CHECK_EQ(f.hit({960 - 90, 30}), LRESULT{HTCLIENT});     // none while the bars are away
}

TEST(the_buttons_of_the_window_work_in_full_screen) {
    Film f;
    f.key('F');
    f.hover({300, 200});
    f.click(f.middle("maximize"));                          // here it leads back into the window
    pump(50);
    CHECK(f.window.size().w < 1000 && f.inVideoView());
}

// ---- views -----------------------------------------------------------------------------------------------------

TEST(a_double_click_on_the_small_picture_stays_in_the_window) {
    Film f;
    f.key('L');
    f.doubleClick(f.middle("picture"));
    pump(0);
    CHECK(f.inVideoView());
    CHECK(f.window.size().w < 1000);
}

TEST(the_playlist_opens_where_the_film_is) {
    std::vector<std::wstring> many;
    for (int i = 1; i <= 30; ++i) many.push_back(std::format(L"C:\\Videos\\Part {}.mp4", i));
    const auto seen = [](Fixture& f) {
        const auto& list = f.first<ui::ListView>();
        const ui::Rect row = list.rowBounds(f.app.playlist().current()), area = list.bounds();
        return area.h > 0 && row.y >= area.y - 0.5f && row.bottom() <= area.bottom() + 0.5f;
    };
    for (const SIZE dips : {SIZE{680, 500}, {960, 620}, {480, 320}}) {
        Fixture f(dips);
        f.app.openPaths(many, App::Open::PlayNow);
        pump(0);
        REQUIRE(f.inVideoView());                           // the list has never been on show
        f.key('L');
        CHECK(seen(f));
        CHECK(f.shows("row0"));
    }
    Film f;
    f.app.openPaths(many, App::Open::PlayNow);
    f.key('L');
    f.key('L');
    f.app.playIndex(18);
    f.resize(680, 420);
    f.key('L');
    CHECK(seen(f));
}

TEST(the_menu_row_takes_the_tooltip_away) {
    Film f({480, 320});
    f.hover(f.middle("menu"));
    for (const double begin = log::nowMs(); !ui::tooltipVisible() && log::nowMs() - begin < 1500;) pump(10);
    REQUIRE(ui::tooltipVisible());
    f.key(VK_MENU, nullptr, true);
    CHECK(f.shows("menu6"));
    CHECK(!ui::tooltipVisible());
}

// The engine's order: while the film plays one more old frame, the new size, and a frame in it when the film's next one is due. Paused:
// the new size and at once the frame.
TEST(the_watch_knows_the_first_frame_in_the_new_size) {
    constexpr UINT kThere = WM_APP + 1;
    const HWND ear = CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    REQUIRE(ear);
    const auto hears = [ear](double ms) {
        MSG m;
        for (const double begin = log::nowMs(); log::nowMs() - begin < ms; Sleep(1))
            if (PeekMessageW(&m, ear, kThere, kThere, PM_REMOVE)) return true;
        return false;
    };
    const auto liesAs = [](IDXGISwapChain1* chain, const ui::Fit& fit) {
        ui::ComPtr<IDXGISwapChain2> two;
        DXGI_MATRIX_3X2_F m{};
        return SUCCEEDED(chain->QueryInterface(IID_PPV_ARGS(&two))) && SUCCEEDED(two->GetMatrixTransform(&m)) &&
               std::abs(m._11 - fit.sx) < 1e-4f && std::abs(m._22 - fit.sy) < 1e-4f && std::abs(m._31 - fit.x) < 1e-2f && std::abs(m._32 - fit.y) < 1e-2f;
    };
    for (int round = 0; round < 10; ++round) {
        for (const bool playing : {false, true}) {
            scene::Film film(200, 100);
            film.show(kFilm);
            const FilmPlace place{{20, 30, 84, 66}, 2.0f};
            const ui::Fit placed = place.of({200, 100}), then = place.of({64, 36}).then(placed.back());
            const PictureWatch::Frame old{{200, 100}};
            PictureWatch watch;
            watch.begin(film.chain(), {64, 36}, place, placed, old, playing, ear, kThere);
            if (playing) film.show(kFilm);
            film.resize(64, 36);
            if (playing) CHECK(!hears(50));
            CHECK(watch.frame() == old || !playing);
            CHECK(liesAs(film.chain(), then));              // before the frame is there: both reach the screen as one
            film.chain()->Present(0, 0);                    // nothing is drawn: both fall between two looks of the watch
            CHECK(hears(40));
            CHECK(watch.frame() == (PictureWatch::Frame{{64, 36}, then}));
            watch.end();
            CHECK(liesAs(film.chain(), then));              // so do all the next ones
        }
    }
    DestroyWindow(ear);
}

// Paused in the wrong moment: the engine's one frame came before the watch had seen its size. Or the size never comes.
TEST(the_watch_ends_with_the_truth) {
    const HWND ear = CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    REQUIRE(ear);
    const auto hears = [ear](double ms) {
        MSG m;
        for (const double begin = log::nowMs(); log::nowMs() - begin < ms; Sleep(1))
            if (PeekMessageW(&m, ear, WM_APP + 1, WM_APP + 1, PM_REMOVE)) return true;
        return false;
    };
    const FilmPlace place{{20, 30, 84, 66}, 2.0f};
    const ui::Fit placed = place.of({200, 100});
    const PictureWatch::Frame old{{200, 100}};
    for (const bool comes : {true, false}) {
        scene::Film film(200, 100);
        film.show(kFilm);
        PictureWatch watch;
        watch.begin(film.chain(), {64, 36}, place, placed, old, true, ear, WM_APP + 1);
        if (comes) film.resize(64, 36);                     // and no frame after it
        CHECK(hears(comes ? 700 : 2300));
        const PictureWatch::Frame now = watch.frame();
        CHECK_EQ(now.size.cx, comes ? 64l : 200l);
        CHECK(now.matrix == ui::Fit{});
    }
    DestroyWindow(ear);
}

// The engine has not begun with the first size when the second one follows. So the first frame has the right size already, and then come others.
TEST(both_sizes_of_two_quick_changes_pass) {
    if (ways.engineWindow) return;
    for (const char* keys : {"LL", "FF"}) {
        for (const int frameMs : {42, 180}) {
            Film f;
            f.right = 0xB07030;
            f.showFrame();
            f.frameMs = 1;                                  // drawFilm() then shows the last frame in the old size
            pump(350);
            fakeEngine.step = true;
            for (const char* k = keys; *k; ++k) f.key(*k);
            CHECK_EQ(fakeEngine.steps.size(), 2u);
            std::string wrong;
            for (int frame = 0; frame < 7; ++frame) {
                if (fakeEngine.steps.empty()) f.showFrame();
                f.app.onPlayerMessage();
                pump(frameMs);
                const ui::Rect shown = f.place("picture");
                const std::vector<uint32_t> colors = f.colorsAt({{shown.w * 0.05f, shown.h / 2}, {shown.w * 0.49f, shown.h / 2}, {shown.w * 0.51f, shown.h / 2}, {shown.w * 0.95f, shown.h / 2}});
                for (size_t i = 0; i < colors.size(); ++i)
                    if (difference(colors[i], i > 1 ? *f.right : kFilm) > 3) { wrong += std::format(" frame {}:{}:{:06x}", frame, i, colors[i]); break; }
            }
            std::printf("     %s, a frame each %d ms:%s\n", keys, frameMs, wrong.empty() ? " always right" : wrong.c_str());
            CHECK(wrong.empty());
        }
    }
}

// The second of two quick changes comes while the engine draws for the first: no frame may meet the matrix of another size, however short.
TEST(a_new_watch_leaves_no_gap) {
    const HWND ear = CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    REQUIRE(ear);
    scene::Film film(200, 100);
    film.show(kFilm);
    const FilmPlace whole{{0, 0, 200, 100}, 2.0f}, card{{20, 30, 84, 66}, 2.0f};
    const PictureWatch::Frame old{{200, 100}};
    PictureWatch watch;
    watch.begin(film.chain(), {64, 36}, card, card.of({200, 100}), old, true, ear, WM_APP + 1);
    film.resize(64, 36);                                    // the engine is that far and shows its frame any moment
    ui::ComPtr<IDXGISwapChain2> two;
    REQUIRE(SUCCEEDED(film.chain()->QueryInterface(IID_PPV_ARGS(&two))));
    const auto unscaled = [&two] {
        DXGI_MATRIX_3X2_F m{};
        return FAILED(two->GetMatrixTransform(&m)) || m._11 == 1;
    };
    for (const double begin = log::nowMs(); unscaled() && log::nowMs() - begin < 1000;) Sleep(1);
    std::atomic<int> gaps = 0;
    std::jthread eye([&](std::stop_token stop) {
        while (!stop.stop_requested()) gaps += unscaled();
    });
    for (int i = 0; i < 200; ++i) {
        const FilmPlace& place = i % 2 ? card : whole;
        watch.begin(film.chain(), i % 2 ? SIZE{64, 36} : SIZE{200, 100}, place, place.of({200, 100}), old, true, ear, WM_APP + 1);
        Sleep(1);
    }
    eye = {};
    CHECK_EQ(gaps.load(), 0);
    watch.end();
    DestroyWindow(ear);
}

// The list in a small window and the film in a large one, again and again: each time the frames take a scale with them.
TEST(the_scale_of_the_frames_stays_in_bounds) {
    if (ways.engineWindow) return;
    Film f({480, 320});
    f.right = 0xB07030;
    f.app.togglePlay();
    for (int i = 0; i < 12; ++i) {
        f.key('L');
        f.resize(500, 330);
        pump(20);
        f.key('L');
        f.resize(1300, 800);
        pump(20);
    }
    f.key('L');
    f.key('L');
    pump(100);
    ui::ComPtr<IDXGISwapChain2> two;
    DXGI_MATRIX_3X2_F m{};
    REQUIRE(SUCCEEDED(f.film->chain()->QueryInterface(IID_PPV_ARGS(&two))) && SUCCEEDED(two->GetMatrixTransform(&m)));
    CHECK(m._11 > 0.01f && m._11 < 100);
    const ui::Rect shown = f.place("picture");
    const std::vector<uint32_t> colors = f.colorsAt({{shown.w * 0.49f, 300}, {shown.w * 0.51f, 300}});
    CHECK_COLOR(colors[0], kFilm, 3);
    CHECK_COLOR(colors[1], *f.right, 3);
}

TEST(the_view_changes_without_a_black_frame) {
    if (ways.engineWindow) return;                          // a window of the engine cannot do that
    constexpr uint32_t kRight = 0xB07030;
    for (const int late : {0, 40}) {
        Film f;
        f.right = kRight;
        f.showFrame();
        f.frameMs = late;
        if (!late) f.app.togglePlay();                      // only then the engine shows the frame at once
        CHECK_EQ(f.app.player().paused, !late);
        pump(300);
        std::string wrong;
        const PlayerState& player = f.app.player();
        const float shape = static_cast<float>(player.videoWidth) / player.videoHeight;
        for (const std::string changes : {"L", "L", "F", "F", "L", "L", "LL", "FF", "LF", "LL", "F"}) {         // two: the second comes before the frame of the first
            for (size_t n = 0; n < changes.size(); ++n) {
                f.key(changes[n]);
                const std::optional<ui::Rect> shown = f.find("picture");
                REQUIRE(shown);
                const float w = std::min(shown->w, shown->h * shape), h = w / shape, x = shown->x + shown->w / 2, y = shown->y + shown->h / 2;
                const std::vector<ui::Point> points{{x - w * 0.1f, y}, {x + w * 0.1f, y}, {x - w * 0.47f, y - h * 0.2f}, {x + w * 0.47f, y - h * 0.2f}, {x - w * 0.3f, y + h * 0.2f}, {x + w * 0.3f, y - h * 0.3f}};
                const bool quick = n + 1 < changes.size();
                const double begin = log::nowMs();
                while (log::nowMs() - begin < (quick ? 25 : late + 150)) {
                    f.lateFrame();
                    pump(1);
                    const double at = log::nowMs();
                    const std::vector<uint32_t> colors = f.colorsAt(points);
                    for (size_t i = 0; i < points.size(); ++i)
                        if (difference(colors[i], i % 2 ? kRight : kFilm) > 3) { wrong += std::format(" {}+{:.0f}ms:{}:{:06x}", changes, at - begin, i, colors[i]); break; }
                }
            }
        }
        std::printf("     frame after %d ms:%s\n", late, wrong.empty() ? " always right" : wrong.c_str());
        CHECK(wrong.empty());
        CHECK(fakeEngine.size.cx == fakeEngine.asked.cx && fakeEngine.size.cy == fakeEngine.asked.cy);
    }
}

// The place of a window and its pixels reach the screen on two ways. Between them the monitor is covered.
TEST(full_screen_comes_and_goes_behind_a_curtain) {
    if (ways.engineWindow) return;                          // the engine draws in no other window
    static int moves, covered;
    static const auto curtains = [](HWND main) {
        const std::vector<HWND> above = floating(main);
        return std::ranges::count_if(above, [main](HWND hwnd) {
            MONITORINFO info{sizeof info};
            RECT r;
            GetMonitorInfoW(MonitorFromWindow(main, MONITOR_DEFAULTTONEAREST), &info);
            GetWindowRect(hwnd, &r);
            return EqualRect(&r, &info.rcMonitor) && !(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST);
        });
    };
    const auto look = [](HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) -> LRESULT {
        if (msg == WM_WINDOWPOSCHANGING && !(reinterpret_cast<WINDOWPOS*>(l)->flags & SWP_NOSIZE)) ++moves, covered += curtains(hwnd) == 1;
        return DefSubclassProc(hwnd, msg, w, l);
    };
    Film f;
    f.app.togglePlay();
    SetWindowSubclass(f.hwnd(), look, 1, 0);
    const HWND front = GetForegroundWindow();
    for (const char* keys : {"F", "F", "F", "L", "F", "\x1B"}) {
        moves = covered = 0;
        f.key(static_cast<unsigned char>(*keys));
        CHECK(moves > 0);
        CHECK_EQ(covered, moves);
        CHECK_EQ(curtains(f.hwnd()), 0);
    }
    CHECK(GetForegroundWindow() == front);
    RemoveWindowSubclass(f.hwnd(), look, 1);
}

// While the engine has not drawn the new size yet, its old picture fills the new place.
TEST(the_engine_gets_the_size_of_the_place) {
    Film f;
    const auto is = [&](std::string_view name) {
        const ui::Rect place = f.place(name);
        CHECK_NEAR(fakeEngine.asked.cx, place.w * f.window.scale(), 1);
        CHECK_NEAR(fakeEngine.asked.cy, place.h * f.window.scale(), 1);
    };
    is("picture");
    f.key('L');
    is("picture");                                          // the small one, at once
    f.key('F');
    is("picture");
    CHECK_EQ(fakeEngine.asked.cx, long{GetSystemMetrics(SM_CXSCREEN)});
    f.key(VK_ESCAPE);
    is("picture");
    SetWindowPos(f.hwnd(), nullptr, 0, 0, 800, 500, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    pump(20);
    is("picture");
}

// An engine without a film draws nothing, so its picture never gets the new size. Nobody may wait for that.
TEST(an_empty_window_waits_for_no_frame) {
    if (ways.engineWindow) return;
    const auto busyMs = [] {
        FILETIME created, ended, kernel, user;
        GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user);
        const auto ms = [](const FILETIME& t) { return (static_cast<uint64_t>(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 1e4; };
        return ms(kernel) + ms(user);
    };
    Fixture f;
    pump(300);
    fakeEngine.step = true;
    SetWindowPos(f.hwnd(), nullptr, 0, 0, 800, 500, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    pump(60);                                               // the window draws itself
    const double before = busyMs();
    pump(150);
    const double busy = busyMs() - before;
    std::printf("     %.0f ms of work in 150 ms\n", busy);
    CHECK(busy < 50);
    fakeEngine.step = false;
    fakeEngine.steps.clear();
}

TEST(the_base_is_given_back_in_the_video_view) {
    Film f({960, 620}, {.bare = true});                     // no bars: only what the views need
    pump(100);
    const size_t video = ui::bufferBytes();
    f.key('L');
    pump(100);
    const size_t list = ui::bufferBytes(), window = static_cast<size_t>(f.window.size().w * f.window.size().h * f.window.scale() * f.window.scale()) * 4;
    CHECK(list >= video + window);
    f.key('L');
    pump(100);
    CHECK_EQ(ui::bufferBytes(), video);
}

TEST(the_engine_may_fall_back_to_its_own_window) {
    if (ways.engineWindow) return;
    Film f;
    CHECK(!IsWindowVisible(f.host()));
    fakeEngine.onSize = {};                                 // the composition is not possible any more
    f.app.onPlayerMessage();
    CHECK(IsWindowVisible(f.host()) != FALSE);
    CHECK(f.bars() && f.inVideoView());
    f.key(VK_RIGHT);
    CHECK_NEAR(f.at(), 52.5, 0.01);
    f.key('L');
    RECT shown;
    GetWindowRect(f.host(), &shown);
    const RECT card = f.window.toScreen(f.place("picture"));
    CHECK(std::abs(shown.left - card.left) <= 1 && std::abs(shown.right - card.right) <= 1 && std::abs(shown.bottom - card.bottom) <= 1);
}

TEST(energy_saver_while_playing_turns_the_glass_solid) {
    if (ways.engineWindow) return;                          // there it always is
    Pretend windows({});
    Film f;
    f.app.togglePlay();                                     // so that the bars stay
    pump(350);
    const ui::Point bare = f.bare();
    CHECK(difference(f.colorAt(bare), kSolidGlass) > 8);
    windows.set({.energySaver = true});
    pump(50);
    CHECK_COLOR(f.colorAt(bare), kSolidGlass, 3);
    f.key(VK_RIGHT);
    CHECK_NEAR(f.at(), 52.5, 0.01);
    windows.set({});
    pump(350);
    CHECK(difference(f.colorAt(bare), kSolidGlass) > 8);
}

TEST(closing_lets_go_of_the_picture_first) {
    if (ways.engineWindow) return;
    Film f;
    static ULONG held;
    held = 0;
    pump(50);
    CHECK(f.film->references() > 1);
    fakeEngine.onEnd = [&f] { held = f.film->references(); };                   // the engine is about to end
    SendMessageW(f.hwnd(), WM_CLOSE, 0, 0);
    CHECK_EQ(held, 1ul);
}

// ---- arrow keys ------------------------------------------------------------------------------------------------

TEST(arrow_keys_skip_ten_seconds_in_every_view) {
    for (const wchar_t* where : {L"video", L"full", L"list", L"menu row", L"search", L"panel"}) {
        Film f;
        const std::wstring name = where;
        HWND to = nullptr;
        if (name == L"full") f.key('F');
        if (name == L"list") f.key('L');
        if (name == L"menu row") f.key(VK_MENU, nullptr, true);
        if (name == L"search") f.window.focusSearch(), f.key('A');
        if (name == L"panel") f.window.toggleAudioEffects(), to = FindWindowW(nullptr, L"Audio Effects");
        f.key(VK_RIGHT, to);
        CHECK_NEAR(f.at(), 52.5, 0.001);
        f.key(VK_RIGHT, to);
        f.key(VK_RIGHT, to);
        CHECK_NEAR(f.at(), 72.5, 0.001);
        CHECK_EQ(f.app.message().text, std::wstring(L"+30 s"));
        CHECK(f.shows("sign"));
        for (int i = 0; i < 3; ++i) f.key(VK_LEFT, to);
        CHECK_NEAR(f.at(), 42.5, 0.001);
        CHECK_EQ(f.app.message().text, std::wstring(L"\u221230 s"));
    }
}

TEST(arrow_keys_while_bars_fade) {
    Film f;
    f.hover({300, 200});
    f.secondsWithBars(4);
    REQUIRE(!f.bars());
    f.key(VK_RIGHT);                                        // while they go
    CHECK_NEAR(f.at(), 52.5, 0.001);
    CHECK(f.shows("sign") && !f.bars());                    // the sign says it, the bars stay away
    pump(300);
    f.hover({310, 200});
    f.key(VK_LEFT);                                         // while they come
    CHECK_NEAR(f.at(), 42.5, 0.001);
    CHECK(f.bars());
}

struct Watcher : ui::Widget {                               // counts how often its place is painted
    int paints = 0;
    void paint(ui::Painter&) override { ++paints; }
    bool hitTest(ui::Point) const override { return false; }
};

TEST(an_arrow_key_takes_the_short_path) {
    for (const std::string where : {"list", "video", "no bars"}) {
        Film f;
        f.app.seekFraction(0, false);
        if (where == "list") f.key('L');
        if (where == "no bars") f.secondsWithBars(4);
        auto* others = f.window.root().emplace<Watcher>();
        const ui::Rect list = f.window.size().w > 0 && f.shows("list") ? f.place("list") : ui::Rect{0, 0, 10, 10};
        const float first = 3 * ui::theme::row;             // the first one plays
        others->setBounds({list.x, list.y + first, list.w, std::max(1.0f, list.h - first)});
        pump(200);
        f.key(VK_RIGHT);                                    // after a change of everything the second buffer still needs all of it
        others->paints = 0;
        std::vector<double> times;
        for (int i = 0; i < 60; ++i) {
            const double begin = log::nowMs();
            f.handle({f.hwnd(), WM_KEYDOWN, VK_RIGHT, 1 | (i ? 1 << 30 : 0)});
            f.window.paintNow();
            times.push_back(log::nowMs() - begin);
            pump(20);
        }
        f.handle({f.hwnd(), WM_KEYUP, VK_RIGHT, 0xC0000001});
        CHECK_NEAR(f.at(), 610, 0.001);
        CHECK_EQ(others->paints, 0);
        std::ranges::sort(times);
        std::printf("     %s: %.2f ms in the middle, %.2f ms at most\n", where.c_str(), times[times.size() / 2], times.back());
        CHECK(times[times.size() / 2] < 8);
    }
}

// ---- places ----------------------------------------------------------------------------------------------------

TEST(nothing_overlaps_or_is_cut) {
    struct Room { int w, h; };
    const auto freeSize = [](HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) -> LRESULT {      // larger than the screen
        const LRESULT result = DefSubclassProc(hwnd, msg, w, l);
        if (msg == WM_GETMINMAXINFO) reinterpret_cast<MINMAXINFO*>(l)->ptMaxTrackSize = {1 << 14, 1 << 14};
        return result;
    };
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f, 3.0f}) {
        ui::forceScale(scale);
        Film f;
        SetWindowSubclass(f.hwnd(), freeSize, 1, 0);
        const auto room = [&](const std::string& what) {
            std::vector<std::pair<std::string, ui::Rect>> parts;
            const ui::Size size = f.window.size();
            f.window.places([&](std::string_view name, ui::Rect r) {
                if (r.x < -0.5f || r.y < -0.5f || r.right() > size.w + 0.5f || r.bottom() > size.h + 0.5f) test::fail(__FILE__, __LINE__, what + ": " + std::string(name) + " is cut");
                static const std::set<std::string_view> grounds{"card", "list", "picture", "sign"};         // others lie on them
                if (!grounds.contains(name)) parts.emplace_back(name, r);
            });
            for (size_t a = 0; a < parts.size(); ++a)
                for (size_t b = a + 1; b < parts.size(); ++b) {
                    const ui::Rect &x = parts[a].second, &y = parts[b].second;
                    const float wide = std::min(x.right(), y.right()) - std::max(x.x, y.x), high = std::min(x.bottom(), y.bottom()) - std::max(x.y, y.y);
                    if (wide > 0.6f && high > 0.6f) test::fail(__FILE__, __LINE__, what + ": " + parts[a].first + " over " + parts[b].first);
                }
        };
        for (const Room dips : {Room{480, 320}, {680, 500}, {680, 410}, {960, 620}, {1920, 1080}, {3840, 2160}}) {
            const int w = std::lround(dips.w * scale), h = std::lround(dips.h * scale);
            if (w > 3840) continue;
            RECT outer, inner;
            GetWindowRect(f.hwnd(), &outer);
            GetClientRect(f.hwnd(), &inner);
            SetWindowPos(f.hwnd(), nullptr, 0, 0, w + outer.right - outer.left - inner.right, h + outer.bottom - outer.top - inner.bottom, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            GetClientRect(f.hwnd(), &inner);
            CHECK_EQ(inner.right, long{w});
            CHECK_EQ(inner.bottom, long{h});
            for (const bool list : {false, true}) {
                if (f.shows("list") != list) f.key('L');
                f.key(VK_RIGHT);
                for (const bool menus : {false, true}) {
                    if (menus) f.key(VK_MENU, nullptr, true);
                    char what[80];
                    std::snprintf(what, sizeof what, "%s %d x %d at %.2f%s", list ? "list" : "video", dips.w, dips.h, scale, menus ? " with the menu row" : "");
                    CHECK(f.shows("play") && f.shows("close"));
                    if (!menus || !list) room(what);        // over the list it lies on the title
                    if (menus) f.key(VK_ESCAPE);
                }
            }
        }
        RemoveWindowSubclass(f.hwnd(), freeSize, 1);
    }
    ui::forceScale(0);
}

// ---- the engine's own window -----------------------------------------------------------------------------------

TEST(the_engine_window_way_looks_and_works_the_same) {
    static const std::set<std::string_view> again{
        "left_and_right_always_skip", "letters_belong_to_the_focused_search_field", "the_search_field_takes_every_kind_of_character", "the_view_follows_what_the_user_does",
        "an_update_that_waits_for_the_user_has_a_button", "a_removed_file_does_not_open_the_video_view", "full_screen_covers_the_monitor_and_comes_back",
        "leaving_full_screen_finds_a_monitor_that_is_there", "a_maximised_window_fills_the_work_area", "the_frame_behaves_like_a_window", "a_dropped_file_plays_even_right_after_a_start",
        "a_file_without_times_has_no_timeline_to_click", "the_mouse_on_the_video_and_media_keys_work", "alt_shows_the_menu_bar_over_the_video", "closing_ends_the_program_even_under_an_open_menu",
        "bars_leave_and_come_back", "bars_stay_while_paused", "a_hidden_bar_takes_no_click", "without_bars_everything_else_works", "the_mouse_works_on_bare_glass",
        "the_close_button_reaches_the_corner_when_maximised", "the_maximise_button_offers_snap_layouts_in_both_views", "the_buttons_of_the_window_work_in_full_screen",
        "a_double_click_on_the_small_picture_stays_in_the_window", "the_engine_gets_the_size_of_the_place", "arrow_keys_skip_ten_seconds_in_every_view", "arrow_keys_while_bars_fade"};
    size_t found = 0;
    ways.engineWindow = true;
    for (const test::Case& check : test::cases()) {
        if (!again.contains(check.name)) continue;
        ++found;
        const int before = test::failures;
        check.body();
        if (test::failures != before) std::printf("  ^ %s with the engine's own window\n", check.name);
    }
    CHECK_EQ(found, again.size());
    {
        Film f;                                             // glass over a child window cannot blur: solid, and the picture shows beside it
        f.app.togglePlay();
        pump(300);
        CHECK_COLOR(f.colorAt(f.bare()), kSolidGlass, 3);
        CHECK(IsWindowVisible(f.host()) != FALSE);
        CHECK(difference(f.colorAt({300, 200}), 0) > 40);
    }
    ways = {};
}
