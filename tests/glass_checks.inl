// The checks. They look at the pixels that Windows puts together, not at what we asked for.

struct AsWindowsSays {                            // whatever a check pretended ends with it
    AsWindowsSays() { pretendGlass(GlassConditions{}); refreshGlass(); }
    ~AsWindowsSays() { pretendGlass(GlassConditions{}); forceGlass(std::nullopt); forceScale(1); }
};

void tellSettings(const Window& w) { SendMessageW(w.hwnd(), WM_SETTINGCHANGE, 0, 0); }

TEST(two_places_are_painted_without_what_lies_between) {
    const auto is = [](const RECT& a, RECT b) { return EqualRect(&a, &b) != FALSE; };
    Region region;
    CHECK(region.empty());
    region.add(RECT{0, 600, 40, 620});                // the foot of a window, left
    region.add(RECT{900, 600, 940, 620});             // and right
    region.add(RECT{700, 100, 900, 120});             // a row far above
    CHECK(is(region.parts[0], {0, 600, 940, 620}) && is(region.parts[1], {700, 100, 900, 120}));
    region.add(RECT{700, 105, 900, 130});
    CHECK(is(region.parts[1], {700, 100, 900, 130}));
    region.add(RECT{0, 0, 1000, 700});
    CHECK(is(region.parts[0], {0, 0, 1000, 700}) && IsRectEmpty(&region.parts[1]));
}

TEST(glass_needs_all_conditions) {
    CHECK(glassAllowed({}));
    CHECK(!glassAllowed({.transparency = false}));
    CHECK(!glassAllowed({.highContrast = true}));
    CHECK(!glassAllowed({.energySaver = true}));
    CHECK(!glassAllowed({.remote = true}));
    CHECK(!glassAllowed({.blurWorks = false}));
}

TEST(glass_shows_what_is_behind_it) {
    const AsWindowsSays normal;
    Screen screen;
    screen.film.show(halves(0xE00000, 0x0000E0, 320));
    Layer* layer = screen.layer({120, 150, 400, 100});
    layer->show();
    screen.appear();
    const Shot shot = capture(screen.hwnd());
    CHECK_COLOR(shot.at(20, 20), 0xE00000u, 1);   // the film itself is untouched
    CHECK_COLOR(shot.at(620, 380), 0x0000E0u, 1);
    CHECK_COLOR(shot.at(160, 200), behindGlass(0xE00000), 3);
    CHECK_COLOR(shot.at(480, 200), behindGlass(0x0000E0), 3);
    CHECK_COLOR(shot.at(320, 200), behindGlass(0x700070), 6);
    int last = 256;                               // from red to blue without a step
    for (int x = 262; x <= 378; x += 4) {
        const int red = part(shot.at(x, 200), 16);
        CHECK(red <= last && last - red < 20 + (last == 256) * 256);
        last = red;
    }
    // Fine stripes are gone behind it, and it follows the film without any work of ours.
    const unsigned commits = compositionCommits();
    screen.film.show([](int x, int) { return x % 4 < 2 ? 0xFFFFFFu : 0u; });
    pump(80);
    const Shot stripes = capture(screen.hwnd());
    CHECK(difference(stripes.at(20, 20), stripes.at(22, 20)) == 255);
    for (int x = 200; x < 210; ++x) CHECK_COLOR(stripes.at(x, 200), behindGlass(0x808080), 3);
    CHECK_EQ(compositionCommits(), commits);
    // Our own pixels lie behind it, too, and its corners are round.
    screen.film.show(0u);
    auto* block = screen.root().emplace<Block>(rgb(0x00FF00));
    block->setBounds({0, 100, 640, 200});
    pump(80);
    const Shot covered = capture(screen.hwnd());
    CHECK_COLOR(covered.at(320, 200), behindGlass(0x00FF00), 3);
    CHECK_COLOR(covered.at(320, 101), 0x00FF00u, 60);     // only the shadow
    CHECK(part(covered.at(121, 151), 8) > part(covered.at(140, 160), 8) + 30);
}

TEST(glass_is_solid_when_windows_says_so) {
    const AsWindowsSays normal;
    Screen screen;
    screen.film.show(0xFFFFFFu);
    Layer* layer = screen.layer({120, 20, 400, 100});
    layer->show();
    screen.appear();
    Popup popup(screen, {500, 300, 640, 420});    // beside the layer
    popup.appear();
    const auto looks = [&](uint32_t expected, const char* why) {
        pump(60);
        const uint32_t onLayer = settled(screen.hwnd()).at(320, 70), onPopup = settled(popup.hwnd()).at(90, 80);
        if (difference(onLayer, expected) > 2 || difference(onPopup, expected) > 2)
            atom::test::fail(__FILE__, __LINE__, std::string(why) + ": layer " + hex(onLayer) + ", popup " + hex(onPopup) + ", expected " + hex(expected));
    };
    const uint32_t glassy = behindGlass(0xFFFFFF);
    looks(glassy, "at first");
    const std::pair<const char*, GlassConditions> reasons[] = {{"transparency effects are off", {.transparency = false}}, {"high contrast", {.highContrast = true}},
                                                               {"energy saver", {.energySaver = true}}, {"remote session", {.remote = true}}, {"no blur", {.blurWorks = false}}};
    for (const auto& [why, conditions] : reasons) {
        pretendGlass(conditions);
        tellSettings(screen);
        looks(kSolid, why);
        pretendGlass(GlassConditions{});
        tellSettings(screen);
        looks(glassy, "back again");
    }
    forceGlass(false);
    looks(kSolid, "forced to solid");
    pretendGlass(GlassConditions{.transparency = false});
    forceGlass(true);
    looks(glassy, "forced to glass");
    pretendGlass(GlassConditions{.blurWorks = false});
    forceGlass(true);
    looks(kSolid, "nothing can force a blur that does not work");
    // Changed while the window is hidden: right from the first moment.
    pretendGlass(GlassConditions{});
    forceGlass(std::nullopt);
    ShowWindow(screen.hwnd(), SW_HIDE);
    pretendGlass(GlassConditions{.remote = true});
    tellSettings(screen);
    screen.appear();
    CHECK_COLOR(capture(screen.hwnd()).at(320, 70), kSolid, 1);
}

// What Windows really answers, without changing a setting of this PC: HKEY_CURRENT_USER is another key for a moment, for us only.
TEST(the_conditions_come_from_windows) {
    pretendGlass(std::nullopt);
    Screen screen;
    screen.appear();
    const auto tell = [&](const GUID& what, DWORD value) {
        std::array<BYTE, sizeof(POWERBROADCAST_SETTING) + sizeof(DWORD)> data{};
        auto* setting = reinterpret_cast<POWERBROADCAST_SETTING*>(data.data());
        setting->PowerSetting = what;
        setting->DataLength = sizeof value;
        std::memcpy(setting->Data, &value, sizeof value);
        SendMessageW(screen.hwnd(), WM_POWERBROADCAST, PBT_POWERSETTINGCHANGE, reinterpret_cast<LPARAM>(setting));
    };
    const bool before = glassConditions().energySaver;
    const GUID energySaver{0x550e8400, 0xe29b, 0x41d4, {0xa7, 0x16, 0x44, 0x66, 0x55, 0x44, 0x00, 0x00}};
    const GUID powerSaving{0xe00958c0, 0xc213, 0x4ace, {0xac, 0x77, 0xfe, 0xcc, 0xed, 0x2e, 0xee, 0xa5}};
    for (const GUID& what : {energySaver, powerSaving}) {
        tell(energySaver, 0);
        tell(powerSaving, 0);
        CHECK(!glassConditions().energySaver);
        tell(what, 1);
        CHECK(glassConditions().energySaver);
        CHECK(!glassBlurs());
    }
    tell(powerSaving, 0);
    tell(energySaver, before);

    const std::wstring name = L"Software\\AtomPlayerTest" + std::to_wstring(GetCurrentProcessId());
    HKEY mine = nullptr, personalize = nullptr;
    REQUIRE(RegCreateKeyExW(HKEY_CURRENT_USER, name.c_str(), 0, nullptr, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &mine, nullptr) == ERROR_SUCCESS);
    RegCreateKeyExW(mine, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, nullptr, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &personalize, nullptr);
    RegOverridePredefKey(HKEY_CURRENT_USER, mine);
    for (const DWORD on : {0u, 1u, 0u}) {
        RegSetValueExW(personalize, L"EnableTransparency", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&on), sizeof on);
        tellSettings(screen);
        CHECK_EQ(glassConditions().transparency, on != 0);
    }
    RegDeleteValueW(personalize, L"EnableTransparency");
    tellSettings(screen);
    CHECK(glassConditions().transparency);        // Windows without the value has the effects
    RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
    RegCloseKey(personalize);
    RegCloseKey(mine);
    RegDeleteTreeW(HKEY_CURRENT_USER, name.c_str());
    tellSettings(screen);
    CHECK_EQ(glassConditions().remote, GetSystemMetrics(SM_REMOTESESSION) != 0);
}

// ---- words -----------------------------------------------------------------------------------------------------

double luminance(uint32_t color) {
    const auto linear = [](int v) { const double c = v / 255.0; return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
    return 0.2126 * linear(part(color, 16)) + 0.7152 * linear(part(color, 8)) + 0.0722 * linear(part(color, 0));
}

double contrast(uint32_t a, uint32_t b) {
    const double x = luminance(a), y = luminance(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

struct Words { const char* name; Color ink, pill; double needed; };

const Words kWords[] = {
    {"text", theme::text, {0, 0, 0, 0}, 4.5},
    {"textSecondary", theme::textSecondary, {0, 0, 0, 0}, 3},
    {"textQuiet", theme::textQuiet, {0, 0, 0, 0}, 3},
    {"accentText", theme::accentText, {0, 0, 0, 0}, 3},
    {"loop on loopPill", theme::loop, theme::loopPill, 3},
    {"textSecondary on controlHover", theme::textSecondary, theme::controlHover, 3},
    {"accentPillText on accentPill", theme::accentPillText, theme::accentPill, 3},
};
constexpr float kLine = 14;                       // every kind of word: its pill, and in it a block of its ink

void paintWords(Painter& p, Rect box) {
    float y = box.y + 14;
    for (const Words& words : kWords) {
        p.fill({box.x + 20, y, box.w - 40, kLine}, words.pill);
        p.fill({box.x + 60, y + 4, 40, 6}, words.ink);
        y += kLine;
    }
}

struct WordsWidget : Widget { void paint(Painter& p) override { paintWords(p, bounds()); } };

// Of the kind number `index`. The worst place counts: behind stripes the glass is not the same everywhere.
double worstContrast(const Shot& shot, int left, int top, int width, size_t index) {
    const int y = top + 14 + static_cast<int>(kLine * index);
    const uint32_t ink = shot.at(left + 80, y + 7);
    double worst = 99;
    for (int x = left + 22; x < left + width - 22; ++x) worst = std::min(worst, contrast(ink, shot.at(x, y + 2)));
    return worst;
}

void checkWords(const Shot& shot, int left, int top, int width, const char* where) {
    for (size_t i = 0; i < std::size(kWords); ++i)
        if (const double worst = worstContrast(shot, left, top, width, i); worst < kWords[i].needed)
            atom::test::fail(__FILE__, __LINE__, std::string(kWords[i].name) + " over " + where + " has only " + std::to_string(worst) + ":1");
}

TEST(words_on_glass_can_be_read) {
    const AsWindowsSays normal;
    Screen screen;
    Layer* layer = screen.layer({40, 40, 240, 130});
    layer->emplace<WordsWidget>()->setBounds(layer->bounds());
    layer->show();
    screen.appear();
    Popup popup(screen, {380, 120, 620, 250});    // 300, 40 of the window
    popup.draw = paintWords;
    popup.appear();
    const std::pair<const char*, Film::Pixels> films[] = {
        {"white", [](int, int) { return 0xFFFFFFu; }}, {"black", [](int, int) { return 0u; }},
        {"fine stripes", [](int x, int) { return x / 8 % 2 ? 0xFFFFFFu : 0u; }}, {"wide stripes", [](int x, int) { return x / 90 % 2 ? 0xFFFFFFu : 0u; }}};
    for (const bool glassy : {true, false}) {
        forceGlass(glassy);
        for (const auto& [name, pixels] : films) {
            screen.film.show(pixels);
            pump(60);
            checkWords(settled(screen.hwnd()), 40, 40, 240, (std::string(name) + ", layer").c_str());
            checkWords(settled(popup.hwnd()), 24, 24, 240, (std::string(name) + ", popup").c_str());
        }
    }
}

// ---- layers ----------------------------------------------------------------------------------------------------

TEST(a_hidden_layer_takes_no_click_and_no_memory) {
    const AsWindowsSays normal;
    Screen screen;
    auto* below = screen.root().emplace<Block>(rgb(0x204060));
    below->setBounds({0, 0, 640, 400});
    Layer* layer = screen.layer({100, 100, 300, 100});
    auto* button = layer->emplace<Block>(rgb(0xFF0000));
    button->setBounds({120, 120, 40, 40});
    screen.appear();
    const size_t without = bufferBytes();
    const unsigned commits = compositionCommits();
    button->color = rgb(0x00FF00);
    button->invalidate();
    layer->setBounds({100, 100, 320, 100});
    pump(60);
    CHECK_EQ(button->paints, 0);
    CHECK_EQ(compositionCommits(), commits);
    CHECK_EQ(bufferBytes(), without);
    screen.press(130, 130);
    screen.release(130, 130);
    CHECK_EQ(button->clicks, 0);
    CHECK_EQ(below->clicks, 1);

    layer->show();
    pump(60);
    CHECK(button->paints > 0);
    CHECK_COLOR(capture(screen.hwnd()).at(130, 130), 0x00FF00u, 0);
    CHECK_EQ(bufferBytes() - without, size_t{(320 + 64) * (100 + 64) * 4 * 2});
    screen.press(130, 130);                       // held down while the layer goes
    CHECK_EQ(button->clicks, 1);
    CHECK_EQ(below->clicks, 1);
    layer->hide(1000);
    CHECK_EQ(button->lost, 1);
    screen.release(130, 130);
    screen.press(130, 130);                       // still to be seen, but gone for the mouse
    screen.release(130, 130);
    CHECK_EQ(button->clicks, 1);
    CHECK_EQ(below->clicks, 2);
    const int paints = button->paints;
    button->invalidate();
    pump(500);
    CHECK_EQ(button->paints, paints);
    CHECK(bufferBytes() > without);
    layer->hide(1000);                            // asked again: it does not start over
    pump(770);
    CHECK_EQ(bufferBytes(), without);
    CHECK_COLOR(capture(screen.hwnd()).at(130, 130), 0x204060u, 0);
    layer->show();
    pump(60);
    layer->hide(0);
    CHECK_EQ(bufferBytes(), without);
    // The same when the part of the window that holds it goes.
    auto* group = screen.root().emplace<Widget>();
    group->setBounds({0, 0, 640, 400});
    auto* inner = group->emplace<Layer>();
    inner->setBounds({200, 200, 100, 100});
    inner->show();
    pump(60);
    CHECK(bufferBytes() > without);
    group->setVisible(false);
    pump(60);
    CHECK_EQ(bufferBytes(), without);
    group->setVisible(true);
    pump(60);
    CHECK(bufferBytes() > without);
    group->removeAllChildren();
    pump(60);
    CHECK_EQ(bufferBytes(), without);
}

// A menu row that fills itself anew stays where it is, and one that is on its way out still fades.
TEST(a_layer_may_rebuild_its_children) {
    const AsWindowsSays normal;
    Screen screen;
    Layer* layer = screen.layer({100, 100, 300, 100});
    const auto fill = [&](Color color) {
        layer->removeAllChildren();
        layer->emplace<Block>(color)->setBounds({120, 120, 40, 40});
    };
    fill(rgb(0xFF0000));
    layer->show();
    screen.appear();
    unsigned commits = compositionCommits();
    fill(rgb(0x00FF00));
    pump(60);
    CHECK_EQ(compositionCommits(), commits);      // it never left the tree
    CHECK_COLOR(capture(screen.hwnd()).at(130, 130), 0x00FF00u, 0);
    layer->hide(1500);
    commits = compositionCommits();
    fill(rgb(0x0000FF));
    pump(100);
    CHECK_EQ(compositionCommits(), commits);
}

TEST(a_layer_comes_back_with_the_part_that_holds_it) {
    const AsWindowsSays normal;
    Screen screen;
    auto* group = screen.root().emplace<Widget>();
    group->setBounds({0, 0, 640, 400});
    auto* layer = group->emplace<Layer>();
    layer->setBounds({100, 100, 200, 100});
    layer->show();
    screen.showBase(false);                       // nothing but layers has to be painted
    screen.appear();
    CHECK_COLOR(settled(screen.hwnd()).at(200, 150), behindGlass(0x808080), 3);
    const size_t with = bufferBytes();            // to take a picture makes Windows ask for a paint: count first
    group->setVisible(false);
    pump(60);
    CHECK_EQ(bufferBytes(), size_t{0});
    CHECK_COLOR(capture(screen.hwnd()).at(200, 150), 0x808080u, 1);
    group->setVisible(true);
    pump(60);
    CHECK_EQ(bufferBytes(), with);
    CHECK_COLOR(settled(screen.hwnd()).at(200, 150), behindGlass(0x808080), 3);
}

TEST(a_layer_beside_the_window_is_gone) {
    const AsWindowsSays normal;
    Screen screen;
    Layer* layer = screen.layer({100, 100, 200, 100});
    layer->show();
    screen.appear();
    const size_t with = bufferBytes();
    for (const Rect nowhere : {Rect{100, 500, 200, 100}, Rect{100, 100, 0, 0}}) {
        layer->setBounds(nowhere);
        pump(60);
        CHECK_COLOR(capture(screen.hwnd()).at(200, 150), 0x808080u, 1);
        CHECK(bufferBytes() < with);
        layer->setBounds({100, 100, 200, 100});
        pump(60);
        CHECK_COLOR(settled(screen.hwnd()).at(200, 150), behindGlass(0x808080), 3);
        CHECK_EQ(bufferBytes(), with);
    }
}

TEST(a_layer_that_has_faded_out_does_not_wait_for_another) {
    const AsWindowsSays normal;
    Screen screen;
    Layer* quick = screen.layer({40, 100, 200, 100});
    Layer* slow = screen.layer({380, 100, 200, 100});
    quick->show();
    slow->show();
    screen.appear();
    const size_t both = bufferBytes();
    quick->hide(100);
    slow->hide(3000);
    pump(600);
    CHECK_EQ(both - bufferBytes(), size_t{(200 + 64) * (100 + 64) * 4 * 2});
    quick->show();                                // and it may come back while the other one is still fading
    pump(60);
    CHECK_EQ(bufferBytes(), both);
}

TEST(two_layers_fade_apart) {
    const AsWindowsSays normal;
    Screen screen;
    screen.film.show(0u);
    Layer* a = screen.layer({40, 100, 200, 100});
    a->emplace<Block>(rgb(0xFFFFFF))->setBounds({60, 120, 100, 40});
    Layer* b = screen.layer({380, 100, 200, 100});
    b->emplace<Block>(rgb(0xFFFFFF))->setBounds({400, 120, 100, 40});
    a->show();
    b->show();
    screen.appear();
    const auto levels = [&] {
        const Shot shot = capture(screen.hwnd());
        return std::pair{part(shot.at(100, 140), 0), part(shot.at(440, 140), 0)};
    };
    CHECK(levels() == std::pair(255, 255));
    a->hide(1500);                                // long, so that a pause of the PC does not matter
    pump(300);
    auto [first, second] = levels();
    CHECK(first > 20 && first < 235);
    CHECK_EQ(second, 255);
    b->hide(1500);
    a->show(1500);                                // turns back from where it is
    pump(300);
    std::tie(first, second) = levels();
    CHECK(first > 60);
    CHECK(second > 20 && second < 235);
    pump(1400);
    CHECK(levels() == std::pair(255, 0));
    b->show(1500);
    pump(300);
    std::tie(first, second) = levels();
    CHECK_EQ(first, 255);
    CHECK(second > 20 && second < 235);
    pump(1400);
    CHECK(levels() == std::pair(255, 255));
}

TEST(a_layer_repaints_only_itself) {
    const AsWindowsSays normal;
    Screen screen;
    auto* below = screen.root().emplace<Block>(rgb(0x204060));
    below->setBounds({0, 300, 640, 100});
    Layer* a = screen.layer({40, 40, 200, 100});
    auto* dot = a->emplace<Block>(rgb(0xFFFFFF));
    dot->setBounds({60, 60, 20, 20});
    Layer* b = screen.layer({380, 40, 200, 100});
    auto* other = b->emplace<Block>(rgb(0xFFFFFF));
    other->setBounds({400, 60, 20, 20});
    a->show();
    b->show();
    screen.appear();
    const int belowPaints = below->paints, otherPaints = other->paints, paints = dot->paints;
    const unsigned commits = compositionCommits();
    dot->color = rgb(0xFF0000);
    dot->invalidate();
    pump(60);
    CHECK_EQ(dot->paints, paints + 1);
    CHECK(dot->painted.w < 60 && dot->painted.h < 60 || dot->paints == 2);      // the first change fills the other buffer, too
    dot->color = rgb(0x00FF00);
    dot->invalidate();
    pump(60);
    CHECK(dot->painted.w < 30 && dot->painted.h < 30);
    CHECK_COLOR(capture(screen.hwnd()).at(70, 70), 0x00FF00u, 0);
    below->invalidate();
    pump(60);
    CHECK_EQ(below->paints, belowPaints + 1);
    CHECK_EQ(dot->paints, paints + 2);
    CHECK_EQ(other->paints, otherPaints);
    CHECK_EQ(compositionCommits(), commits);
}

TEST(a_layer_moves_with_its_glass) {
    const AsWindowsSays normal;
    Screen screen;
    screen.film.show(halves(0xE00000, 0x0000E0, 320));
    Layer* layer = screen.layer({40, 40, 200, 100});
    layer->show();
    screen.appear();
    const unsigned commits = compositionCommits();
    layer->setBounds({400, 240, 200, 100});
    pump(60);
    CHECK_EQ(compositionCommits(), commits + 1);
    Shot shot = settled(screen.hwnd());
    CHECK_COLOR(shot.at(500, 290), behindGlass(0x0000E0), 3);
    CHECK_COLOR(shot.at(140, 90), 0xE00000u, 1);
    // A smaller window: the bar at the right edge goes with it, and its shadow is cut.
    SetWindowPos(screen.hwnd(), nullptr, 0, 0, 300, 200, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    layer->setBounds({150, 90, 140, 100});
    pump(60);
    shot = settled(screen.hwnd());
    CHECK_COLOR(shot.at(220, 140), behindGlass(0xE00000), 3);
    CHECK_COLOR(shot.at(284, 184), behindGlass(0xE00000), 4);     // not darker near the edge of the window
}

// The user drags the edge of the window: buffers have room to grow meanwhile, and the exact size again at the end.
TEST(a_bar_stays_at_the_edge_while_the_window_is_resized) {
    const AsWindowsSays normal;
    struct Sized : Screen {
        Layer* bar = nullptr;
        void onLayout(Size s) override {
            if (!bar) return;
            setPicture(film.chain(), {0, 0, std::lround(s.w), std::lround(s.h)}, film.size());
            bar->setBounds({10, s.h - 60, s.w - 20, 50});
        }
    } screen;
    screen.film.show(0xFFFFFFu);
    screen.bar = screen.layer({10, 340, 620, 50});
    screen.bar->show();
    screen.appear();
    SendMessageW(screen.hwnd(), WM_ENTERSIZEMOVE, 0, 0);
    for (int i = 1; i <= 30; ++i) {
        const int w = 640 - 11 * i, h = 400 - 6 * i;
        const unsigned commits = compositionCommits();
        SetWindowPos(screen.hwnd(), nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        CHECK_EQ(compositionCommits(), commits + 1);          // picture, bar and glass go together
        if (i % 10) continue;
        const Shot shot = capture(screen.hwnd());
        CHECK_COLOR(shot.at(w / 2, h - 35), behindGlass(0xFFFFFF), 3);
        CHECK_COLOR(shot.at(w - 14, h - 35), behindGlass(0xFFFFFF), 6);
        CHECK(part(shot.at(w - 5, h - 35), 8) > part(behindGlass(0xFFFFFF), 8) + 20);
    }
    SendMessageW(screen.hwnd(), WM_EXITSIZEMOVE, 0, 0);
    const SIZE client{640 - 330, 400 - 180};
    CHECK_EQ(bufferBytes(), static_cast<size_t>((client.cx * client.cy + client.cx * (60 + 32)) * 4 * 2));      // the shadow is cut at three edges
    CHECK_COLOR(settled(screen.hwnd()).at(150, client.cy - 35), behindGlass(0xFFFFFF), 3);
}

TEST(the_window_without_base_shows_the_picture) {
    const AsWindowsSays normal;
    Screen screen;
    screen.film.show(0x3060C0u);
    auto* sheet = screen.root().emplace<Block>(rgb(0xC0C0C0));
    sheet->setBounds({0, 0, 640, 400});
    Layer* layer = screen.layer({120, 150, 400, 100});
    layer->show();
    screen.appear();
    CHECK_COLOR(capture(screen.hwnd()).at(20, 20), 0xC0C0C0u, 40);
    CHECK_COLOR(settled(screen.hwnd()).at(320, 200), behindGlass(0xC0C0C0), 3);
    const size_t with = bufferBytes();
    screen.showBase(false);
    CHECK_EQ(with - bufferBytes(), size_t{640 * 400 * 4 * 2});
    const int paints = sheet->paints;
    sheet->invalidate();
    pump(60);
    CHECK_EQ(sheet->paints, paints);
    CHECK_COLOR(capture(screen.hwnd()).at(20, 20), 0x3060C0u, 1);
    CHECK_COLOR(settled(screen.hwnd()).at(320, 200), behindGlass(0x3060C0), 3);
    screen.showBase(true);
    pump(60);
    CHECK_COLOR(capture(screen.hwnd()).at(20, 20), 0xC0C0C0u, 1);
    CHECK_EQ(bufferBytes(), with);
    // Another view: a smaller picture, another base and another place of the layer, all in one Commit. No picture: black.
    unsigned commits = compositionCommits();
    {
        const Window::Batch together(screen);
        screen.showBase(false);
        screen.setPicture(screen.film.chain(), {320, 0, 640, 200}, screen.film.size());
        layer->setBounds({20, 220, 280, 100});
    }
    CHECK_EQ(compositionCommits(), commits + 1);
    pump(60);
    const Shot shot = settled(screen.hwnd());
    CHECK_COLOR(shot.at(620, 20), 0x3060C0u, 1);
    CHECK_COLOR(shot.at(300, 20), 0u, 0);
    CHECK_COLOR(shot.at(620, 380), 0u, 0);
    CHECK_COLOR(shot.at(160, 270), behindGlass(0), 2);
}

// Otherwise something half told would be painted for a moment.
TEST(a_batch_in_a_batch_leaves_the_painting_to_the_outer_one) {
    struct Counter : Widget {
        int paints = 0;
        void paint(Painter&) override { ++paints; }
    };
    Screen screen;
    auto* counter = screen.root().emplace<Counter>();
    counter->setBounds({0, 0, 100, 100});
    screen.showBase(true);
    screen.appear();
    screen.paintNow();
    counter->paints = 0;
    {
        const Window::Batch outer(screen);
        {
            const Window::Batch inner(screen);
            counter->invalidate();
        }
        CHECK_EQ(counter->paints, 0);
        counter->invalidate();
    }
    CHECK_EQ(counter->paints, 1);
}

TEST(a_picture_without_room_is_not_shown) {
    const AsWindowsSays normal;
    Screen screen;
    screen.film.show(0xFFFFFFu);
    screen.appear();
    screen.setPicture(screen.film.chain(), {200, 100, 200, 100});
    pump(60);
    CHECK_COLOR(capture(screen.hwnd()).at(320, 200), 0u, 0);
    screen.setPicture(screen.film.chain(), screen.film.all());
    pump(60);
    CHECK_COLOR(capture(screen.hwnd()).at(320, 200), 0xFFFFFFu, 0);
}

// While the engine still draws the small picture of the playlist view: soft, not in squares.
TEST(a_small_picture_is_enlarged_softly) {
    const AsWindowsSays normal;
    Screen screen;
    Film tiny(32, 20);
    tiny.show(halves(0xFF0000, 0x0000FF, 16));
    screen.setPicture(tiny.chain(), {0, 0, 640, 400}, tiny.size());
    screen.appear();
    const Shot shot = capture(screen.hwnd());
    CHECK_COLOR(shot.at(100, 200), 0xFF0000u, 1);
    CHECK_COLOR(shot.at(540, 200), 0x0000FFu, 1);
    CHECK_COLOR(shot.at(320, 200), 0x800080u, 40);
    CHECK_COLOR(shot.at(2, 2), 0xFF0000u, 40);
}

// ---- popups ----------------------------------------------------------------------------------------------------

// A layer has the glass that a popup in the same place has to have.
TEST(a_popup_blurs_the_main_window_at_the_right_place) {
    const AsWindowsSays normal;
    for (const float scale : {1.0f, 1.5f}) {
        forceScale(scale);
        Screen screen(false, scale);
        const auto px = [scale](float v) { return static_cast<int>(std::lround(v * scale)); };
        screen.film.show([&](int x, int y) { return (x / px(80) + y / px(80)) % 2 ? 0xE0C020u : 0x1040A0u; });
        auto* block = screen.root().emplace<Block>(rgb(0x20FF40));
        block->setBounds({300, 100, 60, 200});
        const Rect box{200, 120, 240, 160};
        Layer* model = screen.layer(box, glass::menuShadow);
        model->show();
        screen.appear();
        const Shot expected = settled(screen.hwnd());
        model->hide(0);
        RECT main;
        GetWindowRect(screen.hwnd(), &main);
        const RECT place{main.left + px(box.x), main.top + px(box.y), main.left + px(box.right()), main.top + px(box.bottom())};
        const int around = px(glass::menuShadow);
        const auto compare = [&](const Popup& popup, const char* what) {
            const Shot shot = settled(popup.hwnd());
            int worst = 0;
            const int corner = px(6);             // what is nearer lies outside the round corner
            for (int y = corner; y < px(box.h) - corner; y += 3)
                for (int x = corner; x < px(box.w) - corner; x += 3)
                    worst = std::max(worst, difference(shot.at(around + x, around + y), expected.at(px(box.x) + x, px(box.y) + y)));
            if (worst > 4) atom::test::fail(__FILE__, __LINE__, std::string(what) + " at " + std::to_string(scale) + ": differs by " + std::to_string(worst));
        };
        Popup popup(screen, place);
        popup.appear();
        compare(popup, "a popup");
        {
            Popup sub(popup, place);              // a submenu belongs to the menu, its glass shows the main window
            ShowWindow(popup.hwnd(), SW_HIDE);
            sub.appear();
            compare(sub, "a submenu");
        }
        popup.appear();
        // Main window and popup go different ways: what counts is where they are.
        SetWindowPos(screen.hwnd(), nullptr, main.left + 50, main.top + 30, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(popup.hwnd(), nullptr, place.left - around + 50, place.top - around + 30, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        pump(60);
        compare(popup, "moved");
        SetWindowPos(screen.hwnd(), nullptr, main.left, main.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(popup.hwnd(), nullptr, place.left - around, place.top - around, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        // Half outside: solid there, the blurred edge of the window in between.
        screen.showBase(false);
        screen.film.show(0xFFFFFFu);
        SetWindowPos(popup.hwnd(), nullptr, main.left - around - px(120), place.top - around, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        pump(60);
        const Shot half = settled(popup.hwnd());
        CHECK_COLOR(half.at(around + px(20), around + px(80)), kSolid, 1);
        CHECK_COLOR(half.at(around + px(220), around + px(80)), behindGlass(0xFFFFFF), 3);
        const int edge = part(half.at(around + px(120), around + px(80)), 8);
        CHECK(edge > part(kSolid, 8) + 15 && edge < part(behindGlass(0xFFFFFF), 8) - 15);
        // A layer that the popup covers is behind its glass, and fades there as well.
        Layer* bar = screen.layer({200, 120, 240, 160});
        bar->emplace<Block>(rgb(0xFF0000))->setBounds({200, 120, 240, 160});
        bar->show();
        SetWindowPos(popup.hwnd(), nullptr, place.left - around, place.top - around, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        pump(80);
        CHECK_COLOR(settled(popup.hwnd()).at(around + px(120), around + px(80)), behindGlass(0xFF0000), 5);
        bar->hide(200);
        pump(400);
        CHECK_COLOR(settled(popup.hwnd()).at(around + px(120), around + px(80)), behindGlass(0xFFFFFF), 3);
    }
}

// The popup shows them in the order they have in the window, not in the order they came.
TEST(a_popup_sees_layers_in_their_order) {
    const AsWindowsSays normal;
    Screen screen;
    Layer* lower = screen.layer({200, 100, 300, 200});
    Layer* upper = screen.layer({200, 100, 300, 200});
    lower->emplace<Block>(rgb(0xFF0000))->setBounds(lower->bounds());
    upper->emplace<Block>(rgb(0x00FF00))->setBounds(upper->bounds());
    upper->show();
    screen.appear();
    Popup popup(screen, {380, 230, 480, 330});    // 300, 150 of the window
    popup.appear();
    lower->show();
    pump(60);
    CHECK_COLOR(capture(screen.hwnd()).at(350, 200), 0x00FF00u, 0);
    CHECK_COLOR(settled(popup.hwnd()).at(24 + 50, 24 + 50), behindGlass(0x00FF00), 3);
}

TEST(a_popup_fades_with_its_glass) {
    const AsWindowsSays normal;
    Screen screen;
    screen.film.show(0xFFFFFFu);
    screen.appear();
    Popup popup(screen, {200, 200, 340, 320});
    popup.fadeTo(0, 0);
    popup.appear();
    CHECK_COLOR(capture(popup.hwnd()).at(94, 84), 0u, 0);
    popup.fadeTo(1, 1500);
    pump(300);
    const int half = part(capture(popup.hwnd()).at(94, 84), 8), full = part(behindGlass(0xFFFFFF), 8);
    CHECK(half > 8 && half < full - 6);
    pump(1400);
    CHECK_COLOR(settled(popup.hwnd()).at(94, 84), behindGlass(0xFFFFFF), 3);
}

TEST(a_new_picture_chain_reaches_every_glass) {
    const AsWindowsSays normal;
    Screen screen;
    Film second(640, 400);
    screen.film.show(0xFF0000u);
    second.show(0x00FF00u);
    Layer* layer = screen.layer({40, 40, 200, 100});
    layer->show();
    screen.appear();
    Popup popup(screen, {400, 200, 540, 320});
    popup.appear();
    CHECK_COLOR(settled(popup.hwnd()).at(90, 80), behindGlass(0xFF0000), 3);
    const auto everywhere = [&](uint32_t color) {
        pump(60);
        const Shot shot = settled(screen.hwnd());
        CHECK_COLOR(shot.at(300, 300), color, 1);
        CHECK_COLOR(shot.at(140, 90), behindGlass(color), 3);
        CHECK_COLOR(settled(popup.hwnd()).at(90, 80), behindGlass(color), 3);
    };
    unsigned commits = compositionCommits();
    screen.setPicture(second.chain(), second.all());
    CHECK_EQ(compositionCommits(), commits + 1);  // main window and popup in the same moment
    everywhere(0x00FF00);
    CHECK_EQ(screen.film.references(), 1ul);      // nobody holds the old one
    commits = compositionCommits();
    screen.setPicture(nullptr, {});
    CHECK_EQ(compositionCommits(), commits + 1);
    CHECK_EQ(second.references(), 1ul);
    everywhere(0u);
    screen.setPicture(second.chain(), {0, 0, 640, 400}, second.size());
    everywhere(0x00FF00);
}

TEST(a_change_of_the_base_reaches_a_popup) {
    const AsWindowsSays normal;
    Screen screen;
    auto* sheet = screen.root().emplace<Block>(rgb(0xFF0000));
    sheet->setBounds({0, 0, 900, 700});
    screen.appear();
    Popup popup(screen, {400, 200, 540, 320});
    popup.appear();
    CHECK_COLOR(settled(popup.hwnd()).at(90, 80), behindGlass(0xFF0000), 3);
    sheet->color = rgb(0x0000FF);
    sheet->invalidate();
    pump(60);
    CHECK_COLOR(settled(popup.hwnd()).at(90, 80), behindGlass(0x0000FF), 3);
    SetWindowPos(screen.hwnd(), nullptr, 0, 0, 800, 600, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);      // new buffers
    sheet->color = rgb(0x00FF00);
    sheet->invalidate();
    pump(60);
    CHECK_COLOR(settled(popup.hwnd()).at(90, 80), behindGlass(0x00FF00), 3);
    ShowWindow(screen.hwnd(), SW_HIDE);           // nothing behind it any more
    pump(60);
    CHECK_COLOR(capture(popup.hwnd()).at(90, 80), kSolid, 1);
}

// ---- a picture in a child window -------------------------------------------------------------------------------

// The way in which the engine draws into a window: a child of ours, switched off, and in it a window of the engine's own thread.
struct EngineWindow {
    HWND host, inner = nullptr;
    std::thread thread;
    explicit EngineWindow(HWND parent) {
        host = CreateWindowExW(0, L"Static", L"", WS_CHILD | WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS, 0, 0, 640, 400, parent, nullptr, nullptr, nullptr);
        const HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        thread = std::thread([this, ready] {
            inner = CreateWindowExW(0, L"Static", L"", WS_CHILD | WS_VISIBLE, 0, 0, 640, 400, host, nullptr, nullptr, nullptr);
            {
                ComPtr<ID3D11Device> device;
                ComPtr<ID3D11DeviceContext> context;
                ComPtr<IDXGIDevice> dxgi;
                ComPtr<IDXGIAdapter> adapter;
                ComPtr<IDXGIFactory2> factory;
                ComPtr<IDXGISwapChain1> chain;
                ComPtr<ID3D11Texture2D> back;
                ComPtr<ID3D11RenderTargetView> view;
                const DXGI_SWAP_CHAIN_DESC1 desc{640, 400, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, {1, 0}, DXGI_USAGE_RENDER_TARGET_OUTPUT, 2,
                                                 DXGI_SCALING_STRETCH, DXGI_SWAP_EFFECT_FLIP_DISCARD};
                if (SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)) &&
                    SUCCEEDED(device.As(&dxgi)) && SUCCEEDED(dxgi->GetAdapter(&adapter)) && SUCCEEDED(adapter->GetParent(IID_PPV_ARGS(&factory))) &&
                    SUCCEEDED(factory->CreateSwapChainForHwnd(device.Get(), inner, &desc, nullptr, nullptr, &chain)) && SUCCEEDED(chain->GetBuffer(0, IID_PPV_ARGS(&back))) &&
                    SUCCEEDED(device->CreateRenderTargetView(back.Get(), nullptr, &view))) {
                    const float blue[] = {0, 0, 1, 1};
                    context->ClearRenderTargetView(view.Get(), blue);
                    chain->Present(0, 0);
                }
                SetEvent(ready);
                for (MSG msg; GetMessageW(&msg, nullptr, 0, 0) > 0;) DispatchMessageW(&msg);
            }
            DestroyWindow(inner);
        });
        waitFor(ready);
        CloseHandle(ready);
    }
    ~EngineWindow() {
        PostThreadMessageW(GetThreadId(thread.native_handle()), WM_QUIT, 0, 0);
        waitFor(thread.native_handle());
        thread.join();
        DestroyWindow(host);
    }
private:
    static void waitFor(HANDLE what) {            // its windows talk to our thread meanwhile
        while (MsgWaitForMultipleObjects(1, &what, FALSE, 5000, QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1) pump(1);
    }
};

TEST(controls_lie_above_a_child_window) {
    const AsWindowsSays normal;
    Screen screen(true);
    auto* sheet = screen.root().emplace<Block>(rgb(0xC0C0C0));
    sheet->setBounds({0, 0, 100, 400});
    Layer* layer = screen.layer({200, 150, 300, 100});
    auto* button = layer->emplace<Block>(rgb(0xFF0000));
    button->setBounds({220, 170, 40, 40});
    layer->show();
    screen.setGround(false);
    screen.appear();
    const EngineWindow engine(screen.hwnd());
    pump(200);
    const Shot shot = capture(screen.hwnd());
    CHECK_COLOR(shot.at(600, 40), 0x0000FFu, 0);  // the child window
    CHECK_COLOR(shot.at(40, 40), 0xC0C0C0u, 0);   // our pixels above it
    CHECK_COLOR(shot.at(240, 190), 0xFF0000u, 0);
    CHECK_COLOR(shot.at(400, 200), kSolid, 1);    // its glass cannot show a child window
    screen.showBase(false);
    pump(60);
    CHECK_COLOR(capture(screen.hwnd()).at(40, 40), 0x0000FFu, 0);
    screen.showBase(true);
    pump(60);
    // The mouse belongs to the main window, above the child and above our pixels.
    for (const POINT client : {POINT{240, 190}, POINT{600, 40}, POINT{40, 40}}) {
        POINT at = client;
        ClientToScreen(screen.hwnd(), &at);
        HWND hit = WindowFromPoint(at);
        for (int attempt = 0; attempt < 50 && GetAncestor(hit, GA_ROOT) != screen.hwnd(); ++attempt) {
            SetWindowPos(screen.hwnd(), HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            pump(100);
            hit = WindowFromPoint(at);
        }
        char other[64]{};
        if (GetAncestor(hit, GA_ROOT) != screen.hwnd()) {
            GetClassNameA(hit, other, sizeof other);
            atom::test::fail(__FILE__, __LINE__, std::string("covered by a window of another program: ") + other);
        } else {
            CHECK(hit == screen.hwnd());
        }
    }
    // With the picture as a chain the child is covered, and the glass is glass again.
    screen.film.show(0x00FF00u);
    screen.setPicture(screen.film.chain(), screen.film.all());
    screen.setGround(true);
    pump(80);
    const Shot covered = settled(screen.hwnd());
    CHECK_COLOR(covered.at(600, 40), 0x00FF00u, 1);
    CHECK_COLOR(covered.at(400, 200), behindGlass(0x00FF00), 3);
}

// ---- trouble ---------------------------------------------------------------------------------------------------

TEST(layers_survive_device_loss) {
    const AsWindowsSays normal;
    Screen screen;
    screen.film.show(halves(0xE00000, 0x0000E0, 320));
    auto* sheet = screen.root().emplace<Block>(rgb(0x20C040));
    sheet->setBounds({0, 300, 640, 100});
    Layer* layer = screen.layer({120, 150, 400, 100});
    layer->emplace<Block>(rgb(0xFFFFFF))->setBounds({140, 170, 40, 40});
    Layer* hidden = screen.layer({40, 20, 200, 60});
    layer->show();
    screen.appear();
    Popup popup(screen, {500, 330, 640, 450});
    popup.appear();
    const Shot before = settled(screen.hwnd()), popupBefore = settled(popup.hwnd());
    const auto same = [](const Shot& a, const Shot& b) {
        int worst = 0;
        for (size_t i = 0; i < a.pixels.size(); ++i) worst = std::max(worst, difference(a.pixels[i], b.pixels[i]));
        return worst <= 2;
    };
    const size_t bytes = bufferBytes();
    for (int round = 0; round < 3; ++round) {
        const unsigned generation = devices()->generation;
        rebuildDevices();
        pump(100);
        CHECK(devices()->generation != generation);
        CHECK(same(before, settled(screen.hwnd())));
        CHECK(same(popupBefore, settled(popup.hwnd())));
        CHECK_EQ(bufferBytes(), bytes);
    }
    hidden->show();
    pump(60);
    CHECK_COLOR(settled(screen.hwnd()).at(140, 50), behindGlass(0xE00000), 4);
}

// Nothing of ours has to be painted there, but the black below the picture was made by the old device.
TEST(a_window_with_only_a_picture_survives_device_loss) {
    const AsWindowsSays normal;
    Screen screen;
    screen.showBase(false);
    screen.appear();
    const unsigned commits = compositionCommits();
    rebuildDevices();
    pump(60);
    CHECK_EQ(compositionCommits(), commits + 1);
    screen.setPicture(nullptr, {});
    pump(60);
    CHECK_COLOR(capture(screen.hwnd()).at(320, 200), 0u, 0);
}

TEST(windows_leave_nothing_behind) {
    const AsWindowsSays normal;
    const auto round = [] {
        Screen screen;
        Layer* bar = screen.layer({10, 310, 620, 80});
        Layer* sign = screen.layer({250, 100, 100, 44});
        bar->show(140);
        sign->show();
        screen.paintNow();
        ShowWindow(screen.hwnd(), SW_SHOWNOACTIVATE);
        Popup popup(screen, {200, 200, 340, 320});
        popup.paintNow();
        ShowWindow(popup.hwnd(), SW_SHOWNOACTIVATE);
        pump(20);
        bar->hide(260);
        sign->hide(160);
        CHECK_EQ(screen.film.references() > 1, true);
        screen.setPicture(nullptr, {});
        CHECK_EQ(screen.film.references(), 1ul);
        screen.setPicture(screen.film.chain(), screen.film.all());
        pump(5);
        screen.destroy();                         // while both are fading, with the popup open
        CHECK_EQ(screen.film.references(), 1ul);
    };
    const size_t bytes = bufferBytes();
    for (int i = 0; i < 5; ++i) round();
    pump(200);
    const auto count = [](DWORD what) { return GetGuiResources(GetCurrentProcess(), what); };
    const DWORD user = count(GR_USEROBJECTS), gdi = count(GR_GDIOBJECTS);
    for (int i = 0; i < 20; ++i) round();
    pump(200);
    CHECK_EQ(bufferBytes(), bytes);
    const int windows = static_cast<int>(count(GR_USEROBJECTS) - user), drawings = static_cast<int>(count(GR_GDIOBJECTS) - gdi);
    std::printf("  after 20 more rounds: windows and timers %+d, drawing objects %+d\n", windows, drawings);
    CHECK(windows < 10);                          // one left behind in each round makes 20; Windows itself keeps a few
    CHECK(drawings < 10);
}

TEST(nothing_is_committed_without_a_change) {
    const AsWindowsSays normal;
    Screen screen;
    auto* sheet = screen.root().emplace<Block>(rgb(0x20C040));
    sheet->setBounds({0, 300, 640, 100});
    Layer* layer = screen.layer({120, 150, 400, 100});
    auto* button = layer->emplace<Block>(rgb(0xFFFFFF));
    button->setBounds({140, 170, 40, 40});
    layer->show();
    screen.appear();
    Popup popup(screen, {500, 330, 640, 450});
    popup.appear();
    pump(200);
    const unsigned commits = compositionCommits();
    const int paints = button->paints, sheetPaints = sheet->paints;
    pump(300);
    screen.setPicture(screen.film.chain(), screen.film.all());
    layer->show();
    layer->setBounds(layer->bounds());
    screen.showBase(true);
    tellSettings(screen);
    forceGlass(std::nullopt);
    for (int i = 0; i < 10; ++i) {
        screen.film.show(i % 2 ? 0xFFFFFFu : 0u);
        pump(10);
    }
    CHECK_EQ(button->paints, paints);
    CHECK_EQ(sheet->paints, sheetPaints);
    for (int i = 0; i < 5; ++i) {                 // new pixels alone need no Commit
        button->invalidate();
        sheet->invalidate();
        pump(20);
    }
    CHECK_EQ(compositionCommits(), commits);
    // Moving the main window is one Commit for the popup's glass, and nobody paints.
    const int after = button->paints;
    ShowWindow(popup.hwnd(), SW_HIDE);
    pump(60);
    const unsigned alone = compositionCommits();
    SendMessageW(screen.hwnd(), WM_ENTERSIZEMOVE, 0, 0);
    SetWindowPos(screen.hwnd(), nullptr, 120, 100, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(screen.hwnd(), WM_EXITSIZEMOVE, 0, 0);
    pump(60);
    CHECK_EQ(compositionCommits(), alone);
    CHECK_EQ(button->paints, after);
}
