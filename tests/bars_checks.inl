// Behaviour of the bars, part of bars_preview.cpp. Nobody here knows a number of the look: the bars say where their parts are.

using Names = std::set<std::string, std::less<>>;

Names namesOf(const Places& places) {
    Names names;
    for (const auto& [name, r] : places) names.insert(name);
    return names;
}

std::string joined(const Names& names) {
    std::string all;
    for (const std::string& name : names) all += (all.empty() ? "" : " ") + name;
    return all;
}

bool overlap(Rect a, Rect b) {
    constexpr float kTouching = .01f;
    return a.x + kTouching < b.right() && b.x + kTouching < a.right() && a.y + kTouching < b.bottom() && b.y + kTouching < a.bottom();
}
bool within(Rect inner, Rect outer) {
    constexpr float kRounded = .01f;
    return inner.x >= outer.x - kRounded && inner.y >= outer.y - kRounded && inner.right() <= outer.right() + kRounded && inner.bottom() <= outer.bottom() + kRounded;
}

void checkNothingOverlaps(const Places& places, Rect bar, const std::string& where) {
    for (auto a = places.begin(); a != places.end(); ++a) {
        if (!within(a->second, bar)) atom::test::fail(__FILE__, __LINE__, a->first + " leaves the bar, " + where);
        for (auto b = std::next(a); b != places.end(); ++b)
            if (overlap(a->second, b->second)) atom::test::fail(__FILE__, __LINE__, a->first + " lies on " + b->first + ", " + where);
    }
}

// What is still there has everything that leaves later beside it.
void checkOrder(const Places& places, std::initializer_list<const char*> leaving, const std::string& where) {
    bool still = false;
    for (const char* name : leaving) {
        const bool here = places.contains(name);
        if (still && !here) atom::test::fail(__FILE__, __LINE__, std::string(name) + " left too early, " + where);
        still |= here;
    }
}

// How near the pixels of a place come to a colour, 0: it is there.
int nearest(const Shot& shot, Rect r, Color color, float scale) {
    const auto wanted = static_cast<uint32_t>(std::lround(color.r * 255) << 16 | std::lround(color.g * 255) << 8 | std::lround(color.b * 255));
    int best = 255;
    for (int y = static_cast<int>(r.y * scale); y < r.bottom() * scale; ++y)
        for (int x = static_cast<int>(r.x * scale); x < r.right() * scale; ++x) best = std::min(best, difference(shot.at(x, y), wanted));
    return best;
}

bool samePixels(const Shot& a, const Shot& b, Rect r, float scale) {
    for (int y = static_cast<int>(r.y * scale); y < r.bottom() * scale; ++y)
        for (int x = static_cast<int>(r.x * scale); x < r.right() * scale; ++x)
            if (a.at(x, y) != b.at(x, y)) return false;
    return true;
}

struct Scaled {                                   // letters are thin at 100 %, colours are sure at 300
    explicit Scaled(float scale) { forceScale(scale); }
    ~Scaled() { forceScale(1); }
};
struct SolidGlass {
    SolidGlass() { forceGlass(false); }
    ~SolidGlass() { forceGlass(true); }
};

TEST(the_right_controls_leave_first) {
    Stage film({1920, 400}), list({1920, 400}, Form::List);
    for (Stage* stage : {&film, &list}) {
        stage->playFilm();
        const bool floating = stage->form == Form::Video;
        for (const auto& [volume, seconds] : {std::pair{85, 754.0}, {120, 754.0}, {120, 9 * 3600.0}, {85, 100 * 3600.0}}) {
            stage->app.setVolume(volume);
            stage->length(seconds);
            stage->at(300);
            for (float width = floating ? 1900.0f : 1736.0f; width >= (floating ? 460 : 416); width -= 20) {
                const Rect bar = floating ? Rect{10, 300, width, theme::glassBar} : Rect{7, 300, width, theme::footer};
                floating ? stage->bar->setBounds(bar) : stage->footer->setBounds(bar);
                const Places places = placesOf(stage->controls());
                const std::string where = (floating ? "floating " : "footer ") + std::to_string(std::lround(width)) + ", volume " + std::to_string(volume);
                checkNothingOverlaps(places, bar, where);
                for (const char* name : {"back", "play", "forward", "track", "speaker", "volume", "full"})
                    if (!places.contains(name)) atom::test::fail(__FILE__, __LINE__, std::string(name) + " has gone, " + where);
                CHECK_EQ(places.contains("previous"), places.contains("next"));
                CHECK(places.at("track").w >= 90);
                if (floating) {
                    checkOrder(places, {"percent", "previous", "sliders", "subtitles"}, where);
                    CHECK(places.contains("time") && places.contains("left") && places.contains("repeat") && places.contains("ab") && places.contains("stop"));
                    CHECK_NEAR(middle(places.at("play")).x, middle(bar).x, 0.5);
                } else {
                    checkOrder(places, {"previous", "switch", "ab", "sliders", "left", "stop", "time"}, where);
                }
            }
        }
    }
    list.app.setVolume(85);
    list.length(754);
    list.at(300);
    const auto row = [&](float width) {
        list.footer->setBounds({7, 300, width, theme::footer});
        return placesOf(*list.footer);
    };
    const Places wide = row(776), mockup = row(496), narrow = row(416);
    CHECK_EQ(joined(namesOf(wide)), "ab back forward full left next play previous sliders speaker stop switch time track volume");
    CHECK_EQ(joined(namesOf(mockup)), "back forward full left play sliders speaker stop time track volume");
    CHECK_EQ(joined(namesOf(narrow)), "back forward full play speaker stop time track volume");
    CHECK(wide.at("volume").w > mockup.at("volume").w);
    CHECK_EQ(mockup.at("volume").w, narrow.at("volume").w);
}

// A small window has no card with the picture: there the button is the only way back to the film that can be seen.
TEST(the_way_back_to_the_film_leaves_last_in_a_small_window) {
    Stage list({480, 320}, Form::List);
    list.playFilm();
    list.footer->keepWayToVideo(true);
    for (const auto& [volume, seconds] : {std::pair{85, 754.0}, {120, 754.0}, {120, 9 * 3600.0}}) {
        list.app.setVolume(volume);
        list.length(seconds);
        list.at(300);
        for (float width = 640; width >= 416; width -= 8) {
            const Rect bar{7, 200, width, theme::footer};
            list.footer->setBounds(bar);
            const Places places = placesOf(list.controls());
            const std::string where = "small footer " + std::to_string(std::lround(width));
            checkNothingOverlaps(places, bar, where);
            checkOrder(places, {"previous", "ab", "sliders", "left", "stop", "time", "switch"}, where);
            REQUIRE(places.contains("switch") && places.at("track").w >= 90);
        }
    }
    list.app.setVolume(85);
    list.length(754);
    list.at(300);
    list.footer->setBounds({7, 200, 416, theme::footer});
    CHECK_EQ(joined(namesOf(placesOf(*list.footer))), "back forward full play speaker switch time track volume");
}

TEST(every_state_of_the_repeat_and_ab_buttons) {
    const Scaled large(3);
    const SolidGlass solid;
    Stage stage;
    stage.playFilm();
    const Places places = placesOf(stage.controls());
    const Rect repeat = places.at("repeat"), ab = places.at("ab");
    const auto look = [&] {
        stage.mouse(WM_MOUSEMOVE, {5, 5});
        stage.paintNow();
        return capture(stage.hwnd());
    };
    const auto says = [&](Rect r) { return stage.controls().tooltipAt(middle(r)); };
    const auto is = [&](const Shot& shot, Rect r, Color color) { return nearest(shot, r, color, stage.scale()) < 12; };

    const Shot off = look();
    CHECK_EQ(says(repeat), std::wstring(L"Repeat: off (R)"));
    CHECK(is(off, repeat, theme::glyph) && !is(off, repeat, theme::accentText));
    stage.click(middle(repeat));
    const Shot one = look();
    CHECK(stage.app.playlist().repeat() == RepeatMode::One);
    CHECK_EQ(says(repeat), std::wstring(L"Repeat: this file (R)"));
    CHECK(is(one, repeat, theme::accentText) && !is(one, repeat, theme::glyph));
    stage.click(middle(repeat));
    const Shot all = look();
    CHECK(stage.app.playlist().repeat() == RepeatMode::All);
    CHECK_EQ(says(repeat), std::wstring(L"Repeat: whole playlist (R)"));
    CHECK(is(all, repeat, theme::accentText) && !samePixels(one, all, repeat, stage.scale()));
    stage.click(middle(repeat));
    CHECK(stage.app.playlist().repeat() == RepeatMode::Off);

    CHECK_EQ(says(ab), std::wstring(L"Repeat a section: set point A (B)"));
    CHECK(is(off, ab, theme::textSecondary) && !is(off, ab, theme::loop));
    stage.click(middle(ab));
    const Shot half = look();
    CHECK(stage.app.loop().stage() == AbLoop::Stage::ASet);
    CHECK_EQ(says(ab), std::wstring(L"Set point B (B)"));
    CHECK(is(half, ab, theme::loop));
    stage.at(400);
    stage.click(middle(ab));
    const Shot on = look();
    CHECK(stage.app.loop().active());
    CHECK_EQ(says(ab), std::wstring(L"End the A-B repeat (B)"));
    CHECK(is(on, ab, theme::loop) && !samePixels(half, on, ab, stage.scale()));
    CHECK(is(on, places.at("track"), theme::loop));                    // its flags stand on the track
    stage.click(middle(ab));
    CHECK(stage.app.loop().stage() == AbLoop::Stage::Off);
    CHECK(!is(look(), places.at("track"), theme::loop));

    stage.app.stop();
    const Shot stopped = look();
    CHECK(!is(stopped, ab, theme::textSecondary) && !is(stopped, places.at("forward"), theme::glyph));
}

// Everything that a click can change.
std::string everything(Stage& s, const Rect left) {
    const PlayerState& p = s.app.player();
    return std::format("{} {} {} {} {} {} {} {} {} {} {} {}", p.loaded, p.paused, std::lround(p.position), s.app.playlist().current(), static_cast<int>(s.app.playlist().repeat()),
                       static_cast<int>(s.app.loop().stage()), s.app.audio().volume, s.app.muted(), s.popUps, s.lists, s.fulls, toUtf8(s.controls().tooltipAt(middle(left))));
}

TEST(a_click_works_on_the_whole_control) {
    for (const Form form : {Form::Video, Form::List}) {
        Stage stage({1000, 400}, form);
        stage.playFilm();
        const Places places = placesOf(stage.controls());
        for (const auto& [name, r] : places) {
            CHECK(r.h >= 22);
            if (name == "time") continue;
            CHECK(r.w >= 22);
            std::vector<Point> points{middle(r), {r.x + 1, middle(r).y}, {r.right() - 1, middle(r).y}, {middle(r).x, r.y + 1}, {middle(r).x, r.bottom() - 1}};
            if (name != "play")                                         // round
                for (const float x : {r.x + 1, r.right() - 1})
                    for (const float y : {r.y + 1, r.bottom() - 1}) points.push_back({x, y});
            for (const Point p : points) {
                stage.app.playIndex(1);
                stage.length(754);
                stage.at(295);
                stage.app.setVolume(63);
                const std::string before = everything(stage, places.at("left"));
                stage.click(p);
                if (everything(stage, places.at("left")) == before)
                    atom::test::fail(__FILE__, __LINE__, name + " does nothing at " + std::to_string(p.x - r.x) + ", " + std::to_string(p.y - r.y));
            }
        }
    }
}

TEST(the_wheel_works_everywhere_on_a_bar) {
    for (const Form form : {Form::Video, Form::List}) {
        Stage stage({790, 410}, form);
        stage.playFilm();
        const auto turns = [&](Point p) {
            stage.app.setVolume(50);
            stage.wheel(p, 1);
            return stage.app.audio().volume == 55;
        };
        const Rect bar = stage.controls().bounds();
        CHECK(turns({bar.x + 3, bar.y + 3}));
        for (const auto& [name, r] : placesOf(stage.controls())) if (!turns(middle(r))) atom::test::fail(__FILE__, __LINE__, "no wheel over " + name);
        for (const auto& [name, r] : placesOf(*stage.title)) if (!turns(middle(r))) atom::test::fail(__FILE__, __LINE__, "no wheel over " + name);
    }
}

TEST(the_volume_follows_the_pointer_past_100) {
    for (const Form form : {Form::Video, Form::List}) {
        Stage stage({1000, 400}, form);
        stage.playFilm();
        stage.app.setVolume(80);
        const Rect slider = placesOf(stage.controls()).at("volume");
        Slider likeIt(0, 200, 100, 5);
        likeIt.setBounds(slider);
        const auto at = [&](double value) { return likeIt.pointAt(value); };
        stage.mouse(WM_MOUSEMOVE, at(80));
        stage.mouse(WM_LBUTTONDOWN, at(80), MK_LBUTTON);
        for (double value = 85; value <= 150; value += 5) {
            stage.mouse(WM_MOUSEMOVE, at(value), MK_LBUTTON);
            CHECK_NEAR(stage.app.audio().volume, value, 2);
        }
        CHECK(placesOf(stage.controls()).contains("percent"));
        CHECK_EQ(placesOf(stage.controls()).at("volume").x, slider.x);  // or the next move would leap to 200 %
        stage.mouse(WM_LBUTTONUP, at(150));
        CHECK_NEAR(stage.app.audio().volume, 150, 2);

        stage.app.setVolume(80);                                        // a double click is 100 %, also above it
        stage.click(at(160));
        stage.mouse(WM_LBUTTONDBLCLK, at(160), MK_LBUTTON);
        stage.mouse(WM_LBUTTONUP, at(160));
        CHECK_EQ(stage.app.audio().volume, 100);
    }
}

TEST(a_click_on_bare_glass_does_nothing) {
    Stage stage;
    stage.playFilm();
    const Rect left = placesOf(stage.controls()).at("left"), bar = stage.bar->bounds();
    const std::string before = everything(stage, left);
    stage.click({bar.x + 3, middle(bar).y});
    CHECK_EQ(everything(stage, left), before);
    stage.menus->show();
    stage.arrange();
    const Rect row = stage.menus->bounds();
    CHECK(stage.menus->onMouseDown({.pos = {row.x + 1, middle(row).y}, .left = true}));
}

TEST(quick_taps_change_one_sign) {
    Stage stage;
    stage.playFilm();
    const Sign& sign = *stage.sign;
    CHECK(!sign.shown());
    std::vector<Rect> boxes;
    for (const wchar_t* text : {L"+10 s", L"+20 s", L"+30 s"}) {
        stage.app.skip(10);
        CHECK(sign.shown());
        CHECK_EQ(sign.message().text, std::wstring(text));
        boxes.push_back(sign.bounds());
        pump(150);
    }
    CHECK_EQ(sign.message().detail, std::wstring(L"05:25 / 12:34"));
    const float across = middle(boxes[0]).x;
    CHECK(across > stage.size().w / 2);                                 // forward: right of the middle
    for (const Rect& box : boxes) {
        CHECK_NEAR(middle(box).x, across, 0.01);
        CHECK(box.w >= boxes[0].w && box.w < boxes[0].w + 8);
    }
    pump(700);                                                          // the first tap alone would have ended by now
    CHECK(sign.shown());
    pump(800);
    CHECK(!sign.shown());

    stage.app.skip(-10);
    CHECK_EQ(sign.message().text, std::wstring(L"\u221210 s"));
    CHECK_NEAR(middle(sign.bounds()).x, stage.size().w - across, 0.6);  // back: as far to the left
    stage.app.toggleMute();                                             // another message takes its place
    CHECK(sign.shown());
    CHECK_EQ(sign.message().text, std::wstring(L"Sound off"));
    CHECK_EQ(placesOf(sign).size(), 1u);
    stage.sign->hide(0);
    stage.app.playIndex(0);                                             // tells of everything, old messages too
    CHECK(!sign.shown());
}

TEST(a_tap_while_the_sign_leaves_brings_it_back_whole) {
    const SolidGlass solid;
    Stage stage;
    stage.playFilm();
    stage.app.changeVolume(5);
    stage.paintNow();
    pump(100);
    stage.sign->hide(160);
    pump(90);
    stage.paintNow();
    const unsigned commits = compositionCommits();
    stage.app.skip(10);
    CHECK(compositionCommits() == commits || !GetUpdateRect(stage.hwnd(), nullptr, FALSE));    // or the old words would flare up for a frame
    const Shot at = capture(stage.hwnd());
    pump(300);                                                          // longer than the leaving would have taken
    const Rect box = stage.sign->bounds();
    CHECK(stage.sign->shown());
    CHECK(samePixels(at, capture(stage.hwnd()), box, 1));
    CHECK(nearest(at, box, theme::text, 1) < 12);
}

TEST(the_sign_shows_the_loudspeaker_of_the_bar) {
    const Scaled large(3);
    const SolidGlass solid;
    Stage stage;
    stage.playFilm();
    const auto picture = [&](int percent, const wchar_t* text) {
        stage.app.setVolume(percent);
        stage.sign->hide(0);
        stage.sign->say({.kind = Message::Kind::Volume, .text = text});
        stage.paintNow();
        return capture(stage.hwnd());
    };
    const Shot none = picture(0, L"Volume 0 %"), low = picture(30, L"Volume 30 %"), high = picture(80, L"Volume 80 %");
    Rect icon = stage.sign->bounds();
    icon.w = icon.h;                                                    // the words begin behind it
    icon = icon.inset(6, 6);
    CHECK(!samePixels(none, low, icon, 3));
    CHECK(!samePixels(low, high, icon, 3));
}

TEST(a_warning_is_red_and_not_yellow_like_a_section) {
    const Scaled large(3);
    const SolidGlass solid;
    Stage stage;
    stage.playFilm();
    stage.sign->say({.kind = Message::Kind::Warning, .text = L"This file has no times."});
    stage.paintNow();
    const Shot shot = capture(stage.hwnd());
    CHECK(nearest(shot, stage.sign->bounds(), theme::danger, 3) < 12);
    CHECK(nearest(shot, stage.sign->bounds(), theme::loop, 3) > 40);
}

TEST(the_sign_is_there_within_a_frame) {
    Stage stage;
    stage.playFilm();
    pump(100);
    const auto now = [] { LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f); return 1000.0 * t.QuadPart / f.QuadPart; };
    std::vector<double> times;
    for (int i = 0; i < 15; ++i) {
        stage.sign->hide(0);
        stage.at(300);
        stage.paintNow();
        pump(20);
        const Shot before = i == 0 ? capture(stage.hwnd()) : Shot{};
        const double start = now();
        SendMessageW(stage.hwnd(), WM_KEYDOWN, VK_RIGHT, 0);
        stage.paintNow();                                               // what the next message in the queue brings
        times.push_back(now() - start);
        if (i > 0) continue;
        const Shot after = capture(stage.hwnd());                       // whole at once, it does not fade in
        const Shot later = (pump(200), settled(stage.hwnd()));
        const Rect box = stage.sign->bounds();
        CHECK(!samePixels(before, after, box, 1));
        CHECK(samePixels(after, later, box, 1));
    }
    std::ranges::sort(times);
    std::printf("     key to sign: median %.1f ms, worst %.1f ms\n", times[7], times.back());
    CHECK(times[7] < 16);
}

TEST(a_message_never_lies_on_the_title) {
    using Kind = Message::Kind;
    const std::wstring name(200, L'm');
    const Message messages[] = {{Kind::Forward, L"+10 s", L"04:55 / 12:34"}, {Kind::Back, L"\u22121230 s", L"10:04:55 / 12:34:56"}, {Kind::Start, L"Start", L"00:00 / 12:34"},
                                {Kind::End, L"End", L"12:34 / 12:34"}, {Kind::Volume, L"Volume 85 %"}, {Kind::Track, L"Subtitles: " + name},
                                {Kind::Warning, L"Skipped " + name + L": it cannot be played"}};
    for (const SIZE size : {SIZE{480, 320}, {680, 410}, {1920, 1080}}) {
        Stage stage(size);
        stage.playFilm();
        const Rect all{0, 0, stage.size().w, stage.size().h};
        for (const bool row : {false, true}) {
            row ? stage.menus->show() : stage.menus->hide(0);
            stage.arrange();
            for (const Message& message : messages) {
                stage.sign->say(message);
                const Rect sign = stage.sign->bounds();
                CHECK(within(sign, all));
                CHECK(!overlap(sign, stage.title->bounds()));
                CHECK(!overlap(sign, stage.bar->bounds()));
                CHECK(!row || !overlap(sign, stage.menus->bounds()));
            }
        }
    }
    Stage list({790, 300}, Form::List);
    list.playFilm();
    for (const Message& message : messages) {
        list.sign->say(message);
        const Rect sign = list.sign->bounds();
        CHECK(within(sign, list.sheet) && sign.bottom() < list.footer->bounds().y);
        CHECK_NEAR(middle(sign).x, middle(list.sheet).x, 0.5);
    }
}

TEST(the_menu_row_floats_and_walks) {
    Stage stage;
    stage.playFilm();
    CHECK(placesOf(*stage.menus).empty());
    const Places before = placesOf(stage.controls());
    stage.menus->show();
    stage.arrange();
    const Rect row = stage.menus->bounds();
    CHECK(row.y >= stage.title->bounds().bottom() && row.x == stage.title->bounds().x && row.w < stage.title->bounds().w);
    for (const auto& [name, r] : placesOf(stage.controls())) CHECK(r.x == before.at(name).x && r.y == before.at(name).y);
    const Places titles = placesOf(*stage.menus);
    CHECK_EQ(titles.size(), 7u);
    checkNothingOverlaps(titles, row, "menu row");

    const auto look = [&] {
        stage.paintNow();
        return capture(stage.hwnd());
    };
    const Shot quiet = look();
    stage.menus->focus(true);                                           // Alt: the first title waits
    const Shot waiting = look();
    CHECK(!samePixels(quiet, waiting, titles.at("menu0"), 1) && samePixels(quiet, waiting, titles.at("menu1"), 1));
    CHECK_EQ(stage.menus->byLetter(L'P').value_or(99), 1u);

    int asked = 0, closed = 0;
    std::vector<WPARAM> keys;
    std::vector<Cmd> commands;
    stage.menus->onClosed = [&] { ++closed; };
    stage.menus->onCommand = [&](Cmd cmd) { commands.push_back(cmd); };
    stage.menus->groups = [&] {
        ++asked;
        for (const WPARAM key : std::exchange(keys, {})) PostMessageW(nullptr, WM_KEYDOWN, key, 0);
        return buildMenus(stage.app, false, false);
    };
    keys = {VK_RIGHT, VK_RIGHT, VK_DOWN, VK_RETURN};                    // File, Playback, Audio: its first line
    stage.menus->open(0);
    CHECK_EQ(asked, 3);
    CHECK_EQ(closed, 1);
    CHECK(commands == std::vector{Cmd::VolumeUp});
    CHECK(!stage.menus->focused());
    keys = {VK_LEFT, VK_ESCAPE};                                        // from the first round to the last
    stage.click(middle(titles.at("menu0")));
    CHECK_EQ(asked, 5);
    CHECK_EQ(closed, 2);
    CHECK_EQ(commands.size(), 1u);
}

TEST(bars_say_their_places) {
    const SolidGlass solid;
    Stage stage;
    stage.playFilm(true);
    stage.title->setUpdate(L"Update ready", L"Restart");
    stage.paintNow();
    const Places controls = placesOf(stage.controls()), title = placesOf(*stage.title);
    CHECK_EQ(joined(namesOf(controls)), "ab back forward full left next play previous repeat sliders speaker stop subtitles time track volume");
    CHECK_EQ(joined(namesOf(title)), "close maximize menu minimize switch title update");
    checkNothingOverlaps(controls, stage.bar->bounds(), "floating bar");
    checkNothingOverlaps(title, stage.title->bounds(), "glass title");
    const auto across = [&](const char* name) { return middle(title.at(name)).x; };
    CHECK(across("minimize") - across("switch") > across("maximize") - across("minimize"));     // two groups
    const Shot shot = capture(stage.hwnd());
    const auto is = [&](Rect r, Color color) { return nearest(shot, r, color, 1) < 12; };
    CHECK(is(controls.at("play"), theme::accent));
    CHECK(is(controls.at("track"), theme::accentBar));
    CHECK(is(controls.at("volume"), theme::volumeFillOnGlass));
    for (const char* name : {"back", "forward", "previous", "next", "stop", "subtitles", "speaker", "full", "time"}) CHECK(is(controls.at(name), theme::text));
    for (const char* name : {"menu", "switch", "minimize", "maximize", "close", "title"}) CHECK(is(title.at(name), theme::text));

    CHECK(placesOf(*stage.sign).contains("sign"));                      // of the section
    stage.title->hide(0);
    CHECK(placesOf(*stage.title).empty());
    CHECK(!stage.title->isDragArea(middle(title.at("title"))));
}

TEST(the_title_moves_the_window_where_it_is_empty) {
    Stage stage;
    stage.playFilm();
    const Rect glass = stage.title->bounds();
    const Places places = placesOf(*stage.title);
    CHECK(stage.title->isDragArea(middle(places.at("title"))));
    CHECK(stage.title->isDragArea({glass.x + 2, glass.y + 2}));
    for (const char* name : {"menu", "switch", "minimize", "maximize", "close"}) CHECK(!stage.title->isDragArea(middle(places.at(name))));
    stage.click(middle(places.at("menu")));
    CHECK_EQ(stage.popped.size(), 7u);
    stage.click(middle(places.at("switch")));
    CHECK_EQ(stage.lists, 1);

    const Point corner{stage.size().w - 1, 0};                          // of the screen, when the window fills it
    using Button = CaptionButtons::Button;
    CHECK(!stage.title->hitTest(corner));
    stage.title->setMaximized(true);
    CHECK(stage.title->hitTest(corner) && stage.title->captions().buttonAt(corner) == Button::Close);
    CHECK_NEAR(placesOf(*stage.title).at("close").x, places.at("close").x, 0.01);
    CHECK_NEAR(placesOf(*stage.title).at("close").y, places.at("close").y, 0.01);
    stage.click(corner);
    CHECK_EQ(stage.shut, 1);
}

TEST(an_update_gives_way_to_a_point) {
    const Scaled large(2);
    const SolidGlass solid;
    Stage wide, narrow({480, 320});
    for (Stage* stage : {&wide, &narrow}) {
        stage->playFilm();
        stage->title->setTitle(std::wstring(300, L'm'));
        stage->paintNow();
        CHECK(!placesOf(*stage->title).contains("update"));
        const Rect menu = placesOf(*stage->title).at("menu");
        CHECK(nearest(capture(stage->hwnd()), menu, theme::accentBar, 2) >= 12);
        stage->title->setUpdate(L"Update ready", L"Restart");
        stage->paintNow();
        CHECK_EQ(placesOf(*stage->title).contains("update"), stage == &wide);
        CHECK_EQ(nearest(capture(stage->hwnd()), menu, theme::accentBar, 2) < 12, stage == &narrow);
    }
    wide.click(middle(placesOf(*wide.title).at("update")));
    CHECK_EQ(wide.updates, 1);
}

TEST(the_effects_button_is_lit_while_a_panel_is_open) {
    const Scaled large(2);
    const SolidGlass solid;
    Stage stage;
    stage.playFilm();
    const Rect sliders = placesOf(stage.controls()).at("sliders");
    const auto lit = [&] {
        stage.paintNow();
        return nearest(capture(stage.hwnd()), sliders, theme::accentText, 2) < 12;
    };
    CHECK(!lit());
    stage.toggleVideoEffects();
    CHECK(lit());
    stage.click(middle(sliders));
    CHECK_EQ(stage.popped.size(), 2u);
    stage.click(middle(placesOf(stage.controls()).at("subtitles")));
    CHECK(stage.popped.size() > 2);
}

TEST(every_icon_says_its_key) {
    Stage film({1000, 400}), list({1000, 400}, Form::List);
    for (Stage* stage : {&film, &list}) {
        stage->playFilm();
        for (const auto& [name, r] : placesOf(stage->controls())) {
            if (name == "time" || name == "track" || name == "left") continue;
            const std::wstring tip = stage->controls().tooltipAt(middle(r));
            if (!tip.ends_with(L')')) atom::test::fail(__FILE__, __LINE__, name + " says \"" + toUtf8(tip) + "\"");
        }
    }
    CHECK_EQ(film.controls().tooltipAt(middle(placesOf(film.controls()).at("forward"))), std::wstring(L"Forward 10 seconds (Right)"));

    const auto ofTitle = [](const Stage& stage, const char* name) { return stage.title->tooltipAt(middle(placesOf(*stage.title).at(name))); };
    CHECK_EQ(ofTitle(film, "menu"), std::wstring(L"Menu (Alt)"));
    CHECK_EQ(ofTitle(film, "switch"), std::wstring(L"Playlist (L)"));
    Stage narrow({480, 320});                                           // the blue point says what it stands for
    narrow.title->setUpdate(L"Update ready", L"Restart into Atom Player 2.0.1");
    CHECK_EQ(ofTitle(narrow, "menu"), std::wstring(L"Menu (Alt). Update ready: see Help"));
}

// The line of the file in the list shows its time at once, and both are on show together.
TEST(the_clock_does_not_wait_for_the_next_look) {
    Stage stage({1000, 400}, Form::List);
    stage.playFilm();
    const auto shows = [&](double seconds) {                // is there something new to paint?
        ValidateRect(stage.hwnd(), nullptr);
        stage.app.seekFraction(seconds / 754, false);
        return GetUpdateRect(stage.hwnd(), nullptr, FALSE) != 0;
    };
    pump(150);
    CHECK(shows(299.90));
    CHECK(!shows(299.96));                                  // ten times a second are enough
    CHECK(shows(300.01));
}

TEST(long_names_are_cut) {
    const SolidGlass solid;
    const std::wstring arabic = L"\u0645\u0633\u0627\u0621 \u0639\u0646\u062F \u0627\u0644\u0628\u062D\u064A\u0631\u0629 ", japanese = L"\u6E56\u306E\u307B\u3068\u308A\u306E\u5915\u66AE\u308C";
    for (const SIZE size : {SIZE{480, 320}, {680, 410}}) {
        Stage stage(size);
        stage.playFilm();
        const Rect name = placesOf(*stage.title).at("title"), menu = placesOf(*stage.title).at("menu");
        for (const std::wstring& part : {std::wstring(L"m"), arabic, japanese}) {
            std::wstring title;
            while (title.size() < 300) title += part;
            stage.title->setTitle(title);
            stage.paintNow();
            const Shot shot = capture(stage.hwnd());
            CHECK(nearest(shot, name, theme::text, 1) < 40);
            CHECK(name.right() < menu.x);
            for (float x = name.right() + 1; x < menu.x; ++x)
                for (float y = name.y + 2; y < name.bottom() - 2; ++y) CHECK_COLOR(shot.at(static_cast<int>(x), static_cast<int>(y)), kSolid, 0);
        }
    }
}

TEST(a_bar_repaints_only_what_has_changed) {
    Stage stage;
    stage.playFilm();
    pump(1400);                                                         // the sign has gone
    stage.app.togglePlay();
    pump(100);
    ValidateRect(stage.hwnd(), nullptr);
    const auto stale = [&] { return GetUpdateRect(stage.hwnd(), nullptr, FALSE) != 0; };
    CHECK(!stale());
    stage.controls().refresh(kAll, false, false);
    stage.controls().refresh(kPosition, false, false);
    stage.title->setTitle(stage.app.title());
    stage.title->setUpdate({}, {});
    CHECK(!stale());
    stage.app.seekFraction(.6, false);
    CHECK(stale());
}
