// Behaviour of the library view, driven by real window messages on a window that is never shown.

struct Library : Preview {
    explicit Library(std::vector<std::wstring> files = {L"C:\\a one.mkv", L"C:\\b two.mkv", L"C:\\c three.mkv", L"C:\\d four.mkv", L"C:\\e five.mkv"}) {
        open({960, 620}, false);
        app.openPaths(files, App::Open::Append);
        library->setWindowActive(true);
        settle();
    }
    void settle() { test::pump(120); paintNow(); }   // folders arrive from their thread
    void type(const std::wstring& text) { for (const wchar_t c : text) library->onChar(c); }
    bool key(WPARAM vk, bool ctrl = false, bool shift = false) { return library->onKey(vk, ctrl, shift); }
    void go(const char* entry) { click(middle(entry)); settle(); }              // of the sidebar
    void size(int w, int h) { SetWindowPos(hwnd(), nullptr, 0, 0, std::lround(w * scale()), std::lround(h * scale()), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); }
    void appear() { showFilm(), ShowWindow(hwnd(), SW_SHOWNOACTIVATE), library->setWindowActive(true), test::pump(200); }
    std::string order() const { std::string s; for (size_t i = 0; i < app.playlist().size(); ++i) s += static_cast<char>(app.playlist().at(i).title[0]); return s; }
    std::string playing() const { const size_t i = app.playlist().current(); return i == Playlist::npos ? "" : toUtf8(app.playlist().at(i).title); }
};

std::vector<std::string> names(const FolderListing& listing) {
    std::vector<std::string> all;
    for (const FolderEntry& e : listing.entries) all.push_back(toUtf8(e.name));
    return all;
}

FolderListing readFolder(std::vector<std::wstring> trail) {
    std::optional<FolderListing> answer;
    FolderReader reader([&](FolderListing l) { answer = std::move(l); });
    reader.read(std::move(trail));
    for (int i = 0; i < 400 && !answer; ++i) test::pump(10);
    return answer.value_or(FolderListing{.problem = L"no answer"});
}

TEST(search_words_in_any_order_and_case) {
    CHECK(NameFilter(L"  ").matches(L"anything"));
    CHECK(NameFilter(L"  ").empty());
    CHECK(NameFilter(L"TRIP mount").matches(L"Mountain trip, day 1.mp4"));
    CHECK(!NameFilter(L"trip lake").matches(L"Mountain trip, day 1.mp4"));
    CHECK(NameFilter(L"\u00DCBER").matches(L"\u00FCber den Wolken.mkv"));
}

TEST(folder_is_read_in_natural_order) {
    const FolderListing videos = readFolder({sampleRoot + L"\\Videos"});
    const std::vector<std::string> expected{"Holidays", "Nothing here", "Evening piano.flac", "Harbour at dawn.mkv", "Mountain trip, day 1.mp4",
                                            "Mountain trip, day 2.mp4", "Mountain trip, day 10.mp4", "Old VHS tape.mpg", "Short clip.webm"};
    CHECK(names(videos) == expected);
    CHECK(videos.problem.empty());
    REQUIRE(videos.entries.size() == expected.size());
    CHECK(videos.entries[0].kind == FolderEntry::Kind::Folder);
    CHECK(videos.entries[2].kind == FolderEntry::Kind::Sound);
    CHECK(videos.entries[3].kind == FolderEntry::Kind::Video);
    CHECK(videos.entries[3].size > 0);
}

TEST(folder_problems_in_plain_words) {
    CHECK(readFolder({sampleRoot + L"\\Gone"}).problem == L"It was moved, renamed or deleted.");
    CHECK(readFolder({sampleRoot + L"\\Videos\\notes.txt"}).problem == L"It was moved, renamed or deleted.");
    CHECK(readFolder({sampleRoot + L"\\Videos\\Nothing here"}).problem.empty());
}

TEST(a_dropped_read_never_answers) {
    int answers = 0;
    std::wstring last;
    FolderReader reader([&](FolderListing l) { ++answers; last = l.path; });
    for (int i = 0; i < 50; ++i) reader.read({sampleRoot + (i % 2 ? L"\\Music" : L"\\Videos")});
    test::pump(200);
    CHECK_EQ(answers, 1);
    CHECK(last == sampleRoot + L"\\Music");
    reader.read({sampleRoot + L"\\Videos"});
    reader.cancel();
    test::pump(100);
    CHECK_EQ(answers, 1);
}

TEST(links_that_lead_back_are_hidden) {
    const std::wstring videos = sampleRoot + L"\\Videos", loop = videos + L"\\Holidays\\Loop", aside = videos + L"\\Holidays\\Aside";
    _wsystem((L"mklink /J \"" + loop + L"\" \"" + videos + L"\" >nul 2>nul").c_str());
    _wsystem((L"mklink /J \"" + aside + L"\" \"" + sampleRoot + L"\\Music\" >nul 2>nul").c_str());
    const bool made = GetFileAttributesW(loop.c_str()) != INVALID_FILE_ATTRIBUTES;
    if (made) CHECK(names(readFolder({videos, videos + L"\\Holidays"})) == std::vector<std::string>({"Aside", "Norway", "Packing.mov"}));
    RemoveDirectoryW(loop.c_str());                  // the links only
    RemoveDirectoryW(aside.c_str());
    if (!made) std::printf("  this drive has no links\n");
    if (!made) throw test::Skip{};
}

// A link can name a folder on any computer. Windows would sign in there as soon as somebody looks at its target.
TEST(symbolic_links_are_left_out) {
    const std::wstring folder = sampleRoot + L"\\Videos\\Holidays", toFolder = folder + L"\\Far away", toFile = folder + L"\\Far away.mp4";
    constexpr DWORD kPlainUser = SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE;
    const bool made = CreateSymbolicLinkW(toFolder.c_str(), (sampleRoot + L"\\Music").c_str(), SYMBOLIC_LINK_FLAG_DIRECTORY | kPlainUser) &&
                      CreateSymbolicLinkW(toFile.c_str(), (sampleRoot + L"\\Videos\\Harbour at dawn.mkv").c_str(), kPlainUser);
    if (made) CHECK(names(readFolder({sampleRoot + L"\\Videos", folder})) == std::vector<std::string>({"Norway", "Packing.mov"}));
    RemoveDirectoryW(toFolder.c_str());              // the links only
    DeleteFileW(toFile.c_str());
    if (!made) std::printf("  symbolic links need developer mode here\n");
    if (!made) throw test::Skip{};
}

TEST(double_click_and_enter_play) {
    Library lib;
    lib.doubleClick(lib.row(2));
    CHECK_EQ(lib.playing(), std::string("c three.mkv"));
    CHECK(lib.key(VK_DOWN));
    CHECK(lib.key(VK_RETURN));
    CHECK_EQ(lib.playing(), std::string("d four.mkv"));
}

TEST(delete_removes_the_selection) {
    Library lib;
    lib.click(lib.row(1));
    lib.key(VK_DOWN, false, true);
    CHECK(lib.key(VK_DELETE));
    CHECK_EQ(lib.order(), std::string("ade"));
    lib.key(VK_DELETE);                              // the next one is selected by then
    CHECK_EQ(lib.order(), std::string("ae"));
    CHECK(lib.key('A', true));
    lib.key(VK_DELETE);
    CHECK_EQ(lib.order(), std::string());
    CHECK_EQ(lib.library->dropIndex({500, 300}), size_t{0});
}

TEST(selection_stays_on_its_files) {
    Library lib;
    lib.click(lib.row(3));                               // d
    lib.app.moveItems({4}, 0);                       // e to the front, done elsewhere
    CHECK_EQ(lib.order(), std::string("eabcd"));
    lib.app.removeItems({1});
    lib.key(VK_DELETE);
    CHECK_EQ(lib.order(), std::string("ebc"));
}

TEST(rows_are_dragged_to_a_new_place) {
    Library lib;
    const auto drag = [&](int from, int to) {
        lib.mouse(WM_MOUSEMOVE, lib.row(from));
        lib.mouse(WM_LBUTTONDOWN, lib.row(from), MK_LBUTTON);
        lib.mouse(WM_MOUSEMOVE, {lib.row(from).x, lib.row(from).y + 10}, MK_LBUTTON);
        lib.mouse(WM_MOUSEMOVE, {lib.row(to).x, lib.row(to).y + 8}, MK_LBUTTON);
        lib.mouse(WM_LBUTTONUP, {lib.row(to).x, lib.row(to).y + 8});
    };
    drag(0, 2);
    CHECK_EQ(lib.order(), std::string("bcade"));
    lib.library->focusSearch();
    lib.type(L"mkv");                                // all of them, but filtered: no dragging
    lib.paintNow();
    drag(0, 2);
    CHECK_EQ(lib.order(), std::string("bcade"));
}

TEST(search_filters_and_escape_clears) {
    Library lib;
    CHECK(!lib.key(VK_ESCAPE));                      // left to the window
    lib.library->focusSearch();
    lib.type(L"o f");                                // "d four" only
    lib.settle();
    CHECK(lib.key(VK_RETURN));
    CHECK_EQ(lib.playing(), std::string("d four.mkv"));
    CHECK(!lib.key(VK_DELETE) || lib.order() == "abcde");
    CHECK(lib.key(VK_ESCAPE));
    lib.settle();
    lib.doubleClick(lib.row(0));
    CHECK_EQ(lib.playing(), std::string("a one.mkv"));
    lib.library->focusSearch();
    lib.type(L"nothing like it");
    CHECK(!lib.key(VK_RETURN));                      // no rows, nothing to play
    CHECK_EQ(lib.playing(), std::string("a one.mkv"));
    CHECK(lib.key(VK_ESCAPE));
    CHECK(lib.key(VK_ESCAPE));                       // leaves the field
    CHECK(!lib.key(VK_ESCAPE));
}

TEST(search_clears_when_the_section_changes) {
    Library lib;
    lib.library->focusSearch();
    lib.type(L"zzz");
    lib.go("nav1");
    lib.doubleClick(lib.row(3));
    CHECK_EQ(lib.playing(), std::string("Harbour at dawn.mkv"));
    CHECK_EQ(lib.app.playlist().size(), size_t{6});
}

TEST(folders_are_entered_and_left) {
    Library lib;
    lib.go("nav1");
    lib.doubleClick(lib.row(0));                         // Holidays
    lib.settle();
    lib.doubleClick(lib.row(0));                         // Norway
    lib.settle();
    lib.doubleClick(lib.row(0));
    CHECK_EQ(lib.playing(), std::string("Fjord.mp4"));
    CHECK(lib.key(VK_BACK));
    lib.settle();
    CHECK(lib.key(VK_DOWN));                         // Norway was selected again, next is the film
    CHECK(lib.key(VK_RETURN));
    CHECK_EQ(lib.playing(), std::string("Packing.mov"));
    lib.click(lib.middle("pathback"));
    lib.settle();
    CHECK(!lib.key(VK_BACK));                        // at the top
    lib.go("nav0");
    CHECK_EQ(lib.library->dropIndex(lib.row(1, 2)), size_t{1});
}

TEST(a_folder_opened_twice_while_it_is_read) {
    Library lib;
    lib.go("nav1");
    lib.doubleClick(lib.row(0));                         // Holidays; the answer waits in the queue
    lib.doubleClick(lib.row(0));                         // still the old rows
    lib.settle();
    CHECK(lib.key(VK_BACK));
    lib.settle();
    CHECK(!lib.key(VK_BACK));                        // one step was enough
}

TEST(a_folder_opened_again_is_read_again) {
    const std::wstring file = sampleRoot + L"\\Music\\New song.mp3";
    DeleteFileW(file.c_str());
    Library lib;
    lib.go("nav2");
    lib.doubleClick({500, 300});                     // nothing there
    CHECK_EQ(lib.playing(), std::string());
    makeFile(file, 1 << 20);
    lib.go("nav2");
    lib.doubleClick(lib.row(0));
    CHECK_EQ(lib.playing(), std::string("New song.mp3"));
    DeleteFileW(file.c_str());
}

TEST(context_menu) {
    Library lib;
    const auto choose = [&](int at, std::vector<WPARAM> keys) {
        for (const WPARAM vk : keys) PostMessageW(lib.hwnd(), WM_KEYDOWN, vk, 0);
        lib.rightClick(lib.row(at));
    };
    choose(1, {VK_DOWN, VK_RETURN});                 // Play
    CHECK_EQ(lib.playing(), std::string("b two.mkv"));
    choose(3, {VK_DOWN, VK_DOWN, VK_RETURN});        // Remove
    CHECK_EQ(lib.order(), std::string("abce"));
    choose(0, {VK_ESCAPE});
    CHECK_EQ(lib.order(), std::string("abce"));
    choose(0, {VK_END, VK_RETURN});                  // Remove all
    CHECK_EQ(lib.order(), std::string());
    lib.go("nav1");
    choose(3, {VK_END, VK_RETURN});                  // Add to playlist
    CHECK_EQ(lib.order(), std::string("H"));
    CHECK_EQ(lib.playing(), std::string());
}

TEST(dropped_files_find_their_place) {
    Library lib;
    CHECK_EQ(lib.library->dropIndex(lib.row(0, 2)), size_t{0});
    CHECK_EQ(lib.library->dropIndex(lib.row(2, 1)), size_t{2});
    CHECK_EQ(lib.library->dropIndex(lib.row(3, -4)), size_t{3});
    CHECK_EQ(lib.library->dropIndex(lib.row(7)), size_t{5});
    CHECK_EQ(lib.library->dropIndex(lib.middle("nav2")), size_t{5});      // over the sidebar: to the end
    lib.library->focusSearch();
    lib.type(L"one");
    CHECK_EQ(lib.library->dropIndex(lib.row(0, 2)), size_t{5});
}

TEST(left_and_right_are_never_taken) {
    Library lib;
    const auto free = [&] {
        for (const WPARAM vk : {VK_LEFT, VK_RIGHT})
            for (const int mods : {0, 1, 2, 3}) CHECK(!lib.key(vk, mods & 1, mods & 2));
    };
    free();
    lib.click(lib.row(2));
    free();
    lib.library->focusSearch();
    free();
    lib.type(L"two");
    free();
    lib.go("nav1");
    lib.click(lib.row(0));
    free();
}

TEST(preview_slot_only_with_a_video) {
    Library lib({L"C:\\film.mkv", L"C:\\song.mp3"});
    CHECK_EQ(lib.library->previewSlot().w, 0.0f);
    lib.app.playIndex(0);
    const ui::Rect slot = lib.library->previewSlot();
    CHECK_NEAR(slot.w / slot.h, 16.0 / 9, 0.02);
    const ui::Rect card = lib.place("card"), list = lib.place("list");
    CHECK(slot.x > card.x && slot.right() < card.right() && slot.y > card.y && slot.bottom() < card.bottom());
    CHECK(card.x > 0 && card.right() < list.x && card.y > lib.place("nav3").bottom() && card.bottom() < 620);
    int clicks = 0;
    lib.library->onPreviewClick = [&] { ++clicks; };
    lib.click({slot.x + slot.w / 2, slot.y + slot.h / 2});
    CHECK_EQ(clicks, 1);
    lib.app.playIndex(1);
    CHECK_EQ(lib.library->previewSlot().w, 0.0f);
    CHECK(lib.find("card") && !lib.find("picture"));           // sound has a card without a picture
    lib.click(lib.middle("card"));
    CHECK_EQ(clicks, 2);
    lib.app.playIndex(0);
    for (const auto& [w, h] : {std::pair{640, 320}, {639, 620}, {480, 320}}) {     // no room for it
        lib.size(w, h);
        CHECK_EQ(lib.library->previewSlot().w, 0.0f);
    }
    lib.app.stop();
    CHECK(!lib.find("card"));
}

TEST(nothing_repaints_without_a_change) {
    Library lib;
    lib.app.playIndex(0);
    lib.settle();
    const int before = lib.frames;
    test::pump(600);                                 // the pretend player reports its position ten times a second
    lib.paintNow();
    lib.app.setVolume(50);
    lib.paintNow();
    CHECK_EQ(lib.frames, before);
    CHECK(lib.app.displayPosition() > 0.2);
}

// ---- where things are -------------------------------------------------------------------------------------------

TEST(the_layout_is_that_of_the_design) {
    const LibraryLayout l = libraryLayout({960, 620}, false);
    const auto is = [](ui::Rect r, float x, float y, float w, float h) { return r.x == x && r.y == y && r.w == w && r.h == h; };
    CHECK(is(l.sidebar, 6, 6, 164, 608) && is(l.sheet, 176, 6, 778, 608));
    CHECK(is(l.toolbar, 176, 6, 778, 44) && is(l.titleBlock, 176, 50, 778, 53) && is(l.list, 176, 103, 778, 459) && is(l.footer, 176, 562, 778, 52));
    CHECK(!l.narrow && !libraryLayout({640, 480}, false).narrow && libraryLayout({639, 480}, false).narrow);
}

TEST(the_layout_fits_every_size) {
    for (float w = 480; w <= 3840; w += 40)
        for (float h = 320; h <= 2160; h += 40)
            for (const bool maximized : {false, true}) {
                const LibraryLayout l = libraryLayout({w, h}, maximized);
                CHECK(l.sidebar.x == 6 && l.sidebar.right() + 6 == l.sheet.x && l.sheet.right() == w - 6 && l.sheet.bottom() == h - 6);
                CHECK(l.toolbar.bottom() == l.titleBlock.y && l.titleBlock.bottom() == l.list.y && l.list.bottom() == l.footer.y && l.footer.bottom() == l.sheet.bottom());
                CHECK(l.list.h >= 3 * ui::theme::row);
                CHECK(maximized ? l.captions.right() == w && l.captions.y == 0 : l.captions.right() < l.sheet.right() && l.captions.y > l.sheet.y);
            }
}

// Nothing lies on something else or outside, in no size and with everything that may be there.
TEST(the_parts_of_the_view_never_touch) {
    Library lib;
    lib.app.playIndex(1);
    lib.go("nav1");
    lib.doubleClick(lib.row(0));                     // in a folder: with the way back
    lib.settle();
    for (const auto& [w, h] : {std::pair{480, 320}, {560, 400}, {639, 480}, {640, 320}, {680, 500}, {760, 420}, {960, 620}, {1920, 1080}})
        for (const bool update : {false, true}) {
            lib.size(w, h);
            lib.library->setUpdate(update ? L"Update available" : L"", L"");
            std::vector<std::pair<std::string, ui::Rect>> parts;
            lib.library->places([&](std::string_view name, ui::Rect r) { if (name != "picture" && name != "row0") parts.emplace_back(name, r); });
            const std::string at = " at " + std::to_string(w) + " x " + std::to_string(h);
            for (size_t i = 0; i < parts.size(); ++i) {
                const auto& [name, r] = parts[i];
                if (r.w <= 0 || r.h <= 0 || r.x < 0 || r.y < 0 || r.right() > w || r.bottom() > h) test::fail(__FILE__, __LINE__, name + " does not fit" + at);
                for (size_t j = 0; j < i; ++j) {
                    const auto& [other, o] = parts[j];
                    if (r.x < o.right() && o.x < r.right() && r.y < o.bottom() && o.y < r.bottom()) test::fail(__FILE__, __LINE__, name + " lies on " + other + at);
                }
            }
            if (!update || w == 480) CHECK(!lib.find("update"));                 // a point on the menu button instead
            else if (w >= 760) CHECK(lib.find("update"));
            const ui::Rect footer = lib.library->footerSlot(), list = lib.place("list");
            CHECK(footer.x >= list.x && footer.y == list.bottom() + 2 && footer.h == ui::theme::footer && footer.right() < w && footer.bottom() < h - 6);
        }
}

TEST(a_maximised_window_closes_from_the_corner_of_the_screen) {
    using Button = ui::CaptionButtons::Button;
    Library lib;
    std::vector<Button> pressed;
    lib.library->captions()->onButton = [&](Button b) { pressed.push_back(b); };
    const ui::Rect close = lib.place("close");
    lib.click({959, 0});
    CHECK(pressed.empty());                          // the edge of the window is there to size it
    lib.click(lib.middle("close"));
    lib.library->setMaximized(true);
    lib.click({959, 0});
    lib.click({lib.middle("minimize").x, 0});
    CHECK(pressed == std::vector<Button>({Button::Close, Button::Close, Button::Minimize}));
    CHECK(lib.place("close").x == close.x && lib.place("close").y == close.y);
}

TEST(the_window_is_moved_where_there_is_no_control) {
    Library lib;
    const LibraryView& view = *lib.library;
    for (const char* control : {"open", "folder", "subtitles", "menu", "search", "minimize", "maximize", "close", "nav0", "nav1", "title", "list", "repeat0"})
        if (view.isDragArea(lib.middle(control))) test::fail(__FILE__, __LINE__, std::string(control) + " would move the window");
    const ui::Rect menu = lib.place("menu"), search = lib.place("search"), first = lib.place("nav0");
    CHECK(view.isDragArea({(menu.right() + search.x) / 2, menu.y + 14}) && view.isDragArea({400, 2}) && view.isDragArea({menu.x, 47}));
    CHECK(view.isDragArea({first.x + 60, first.y - 20}) && view.isDragArea({2, 2}) && !view.isDragArea({first.x + 60, first.bottom() + 200}));
    lib.library->setUpdate(L"Update ready", L"");
    CHECK(!view.isDragArea(lib.middle("update")));
}

TEST(every_icon_tells_what_it_does) {
    struct Open : ui::Widget { static const auto& children(const ui::Widget& w) { return w.*&Open::children_; } };
    Library lib;
    lib.size(480, 320);                              // the sidebar has icons only
    int icons = 0;
    const auto look = [&](const auto& self, const ui::Widget& w) -> void {
        const ui::Rect r = w.bounds();
        if (dynamic_cast<const ui::IconButton*>(&w)) {
            ++icons;
            CHECK(w.tooltipAt({r.x + r.w / 2, r.y + r.h / 2}).find(L'(') != std::wstring::npos);      // with its key
        }
        if (const auto* bar = dynamic_cast<const LibrarySidebar*>(&w))
            for (const char* entry : {"nav0", "nav1", "nav2", "nav3"}) CHECK(!bar->tooltipAt(lib.middle(entry)).empty());
        for (const auto& child : Open::children(w)) self(self, *child);
    };
    look(look, lib.root());
    CHECK_EQ(icons, 3);
}

// ---- toolbar, title and card ------------------------------------------------------------------------------------

TEST(the_menu_button_opens_all_seven) {
    Library lib;
    std::vector<std::vector<ui::MenuItem>> menus;
    RECT beside{};
    int answer = 0;
    lib.onPopUp = [&](RECT avoid, const std::vector<ui::MenuItem>& items) { menus.push_back(items), beside = avoid; return answer; };
    lib.click(lib.middle("menu"));
    REQUIRE(menus.size() == 1);
    CHECK_EQ(menus[0].size(), size_t{7});
    CHECK(menus[0].front().text == L"File" && menus[0].back().text == L"Help" && !menus[0][1].children.empty());
    const RECT button = lib.toScreen(lib.place("menu"));
    CHECK(EqualRect(&beside, &button));
    answer = static_cast<int>(Cmd::PlayPause);
    lib.click(lib.middle("menu"));
    CHECK_EQ(lib.playing(), std::string("a one.mkv"));                          // the choice is carried out
    answer = 0;
    lib.rightClick(lib.middle("card"));                                          // the same menu as over the large picture
    REQUIRE(menus.size() == 3);
    CHECK_EQ(menus[2].size(), size_t{7});
}

TEST(the_subtitles_button_needs_a_video) {
    Library lib({L"C:\\film.mkv", L"C:\\song.mp3"});
    std::vector<ui::MenuItem> menu;
    lib.onPopUp = [&](RECT, const std::vector<ui::MenuItem>& items) { menu = items; return static_cast<int>(Cmd::SubtitleTrackFirst) + 2; };
    lib.click(lib.middle("subtitles"));
    lib.app.playIndex(1);
    lib.click(lib.middle("subtitles"));
    CHECK(menu.empty());
    lib.app.playIndex(0);
    lib.click(lib.middle("subtitles"));
    CHECK_EQ(menu.size(), subtitleMenu(lib.app).size());
    CHECK(std::ranges::any_of(lib.app.player().tracks, [](const Track& t) { return t.type == TrackType::Subtitle && t.id == 2 && t.selected; }));
}

TEST(the_wheel_over_the_card_changes_the_volume) {
    Library lib;
    lib.app.playIndex(0);
    lib.app.setVolume(50);
    const auto turn = [&](const char* where, int delta) {
        const LPARAM p = lib.px(lib.middle(where));
        POINT at{GET_X_LPARAM(p), GET_Y_LPARAM(p)};
        ClientToScreen(lib.hwnd(), &at);
        SendMessageW(lib.hwnd(), WM_MOUSEWHEEL, MAKEWPARAM(0, delta), MAKELPARAM(at.x, at.y));
    };
    turn("card", WHEEL_DELTA);
    CHECK_EQ(lib.app.audio().volume, 55);
    turn("card", -2 * WHEEL_DELTA);
    CHECK_EQ(lib.app.audio().volume, 45);
    for (int i = 0; i < 4; ++i) turn("card", WHEEL_DELTA / 4);                 // a fine wheel sends parts of a notch
    CHECK_EQ(lib.app.audio().volume, 50);
    turn("nav1", WHEEL_DELTA);
    CHECK_EQ(lib.app.audio().volume, 50);
}

uint32_t over(uint32_t ground, uint32_t color, float alpha) {
    uint32_t result = 0;
    for (const int shift : {0, 8, 16}) result |= static_cast<uint32_t>(std::lround(scene::part(ground, shift) * (1 - alpha) + scene::part(color, shift) * alpha)) << shift;
    return result;
}

struct Looks {                                       // the pixels of a window that is on the screen
    explicit Looks(const Preview& p) : shot(scene::capture(p.hwnd())), scale(p.scale()) {}
    uint32_t at(float x, float y) const { return shot.at(static_cast<int>(x * scale), static_cast<int>(y * scale)); }
    scene::Shot shot;
    float scale;
};

constexpr uint32_t kSheet = 0x1E1F21, kBlue = 0x1874F4, kBlueTile = 0x1570EE;

TEST(the_repeat_switch_and_r_agree) {
    Library lib;
    lib.appear();
    const char* places[] = {"repeat0", "repeat1", "repeat2"};
    const auto shown = [&] {
        lib.paintNow();
        const Looks looks(lib);
        int on = -1;
        for (int i = 0; i < 3; ++i) if (const ui::Rect r = lib.place(places[i]); difference(looks.at(r.x + 4, r.y + r.h / 2), 0x484949) < 6) on = on < 0 ? i : 9;
        return on;
    };
    CHECK_EQ(shown(), static_cast<int>(lib.app.playlist().repeat()));
    for (const int mode : {1, 2, 0, 2}) {
        lib.click(lib.middle(places[mode]));
        CHECK_EQ(static_cast<int>(lib.app.playlist().repeat()), mode);
        CHECK_EQ(shown(), mode);
    }
    for (int i = 0; i < 3; ++i) {
        SendMessageW(lib.hwnd(), WM_KEYDOWN, 'R', 0);
        CHECK_EQ(shown(), static_cast<int>(lib.app.playlist().repeat()));
    }
    CHECK_EQ(static_cast<int>(lib.app.playlist().repeat()), 2);                 // once around
}

TEST(the_total_is_told_only_when_known) {
    CHECK(roughLength(0) == L"0 s" && roughLength(40.2) == L"40 s" && roughLength(59.6) == L"1 min" && roughLength(1500) == L"25 min");
    CHECK(roughLength(3602) == L"1 hour" && roughLength(9000) == L"2.5 hours" && roughLength(36'000) == L"10 hours" && roughLength(3569) == L"59 min" && roughLength(3571) == L"1 hour");
    Playlist list;
    const PlaylistRows rows(list);
    CHECK(rows.summary() == L"No files");
    list.add({L"C:\\a.mkv", L"C:\\b.mkv"});
    CHECK(rows.summary() == L"2 files");
    list.setDuration(list.at(0).id, 1200);
    CHECK(rows.summary() == L"2 files");
    list.setDuration(list.at(1).id, 300);
    CHECK(rows.summary() == L"2 files, 25 min in total");
    list.setDuration(list.at(0).id, 1e12);           // a broken time stamp
    CHECK(rows.summary() == L"2 files");
    list.remove({0});
    CHECK(rows.summary() == L"1 file, 5 min in total");
    FolderRows folder;
    CHECK(folder.summary() == L"No files");
    folder.listing = readFolder({sampleRoot + L"\\Videos"});
    CHECK(folder.summary() == L"2 folders, 7 files");
}

TEST(the_way_to_a_folder_with_a_long_name) {
    Library lib({});
    auto* path = lib.root().emplace<PathBar>();
    const std::wstring name = L"Holiday films of the whole family from the first summer at the lake to the last one";
    path->setBounds({300, 50, 260, 52});
    path->setPath({L"Videos", name, L"Norway"});
    const ui::Rect title = path->titleBounds();
    const ui::Point step{title.x + 40, title.bottom() + 8};
    CHECK(path->tooltipAt(step) == name);
    CHECK(path->tooltipAt({title.x + 10, title.y + 10}).empty());               // Norway fits
    path->setPath({L"Videos", L"Holidays", name});
    CHECK(path->tooltipAt(step).empty());
    CHECK(path->tooltipAt({title.x + 10, title.y + 10}) == name);
}

// ---- rows --------------------------------------------------------------------------------------------------------

TEST(a_tooltip_belongs_to_the_row_under_the_pointer) {
    Playlist files;
    for (int i = 0; i < 30; ++i) files.add({L"C:\\file " + std::to_wstring(i) + L".mkv"});
    PlaylistRows rows(files);
    Library lib({});
    auto* list = lib.root().emplace<LibraryList>();
    list->model = &rows;
    list->describe = [](size_t row) { return std::to_wstring(row); };
    list->setBounds({200, 100, 400, 200});
    list->modelChanged();
    for (int row = 0; row < 5; ++row)
        for (const float down : {1.0f, 13.0f, 19.0f, 25.0f, 37.0f}) CHECK(list->tooltipAt({300, 100 + row * ui::theme::row + down}) == std::to_wstring(row));
    CHECK(list->tooltipAt({300, 301}).empty() && list->tooltipAt({300, 99}).empty());
    rows.filter(L"29");                              // one row; below it there is nothing
    list->modelChanged();
    CHECK(list->tooltipAt({300, 110}) == L"0" && list->tooltipAt({300, 145}).empty());
}

TEST(a_tooltip_tells_the_name_that_is_cut) {
    Playlist files;
    files.add({L"C:\\short.mkv", L"C:\\broken.mkv", L"C:\\a name that is far too long for the narrow column that it has to share with the time.mkv"});
    PlaylistRows rows(files);
    files.setFailed(files.at(1).id, true);
    const ui::Rect body{0, 0, 300, 38};
    CHECK(rows.tooltip(0, body).empty());
    CHECK(rows.tooltip(1, body).starts_with(L"This file could not be played."));
    CHECK(rows.tooltip(2, body) == files.at(2).title);
    CHECK(rows.tooltip(2, {0, 0, 900, 38}).empty());
}

TEST(times_and_sizes_have_room) {
    struct Open : LibraryRows { static ui::Rect name(const LibraryRows& rows, ui::Rect body) { return (rows.*&Open::nameBounds)(0, body); } };
    const ui::Rect body{0, 0, 400, 38};
    const auto room = [&](const LibraryRows& rows) { return body.right() - 13 - (Open::name(rows, body).right() + 10); };
    Playlist files;
    files.add({L"C:\\a.mkv"});
    const PlaylistRows rows(files);
    for (const double length : {-1.0, 0.0, 35'999.0, 36'000.0, 359'999.0, 360'000.0, 999'999'999.0, 1e9, 1e300, std::numeric_limits<double>::infinity()}) {
        files.setDuration(files.at(0).id, length);
        CHECK(room(rows) >= ui::measureText(formatTime(length), ui::TextStyle::TimeSmall) && room(rows) < 90);
    }
    FolderRows folder;
    for (const uint64_t size : {0ull, 1023ull, 1023ull << 10, 1023ull << 20, 1023ull << 30}) {
        folder.listing.entries = {{.name = L"a.mkv", .size = size}};
        wchar_t text[32];
        StrFormatByteSizeW(size, text, ARRAYSIZE(text));
        CHECK(room(folder) >= ui::measureText(text, ui::TextStyle::TimeSmall));
    }
}

TEST(a_length_of_years_does_not_lie_on_the_position) {
    Library lib;
    lib.app.playIndex(1);
    lib.app.togglePlay();
    auto& files = const_cast<Playlist&>(lib.app.playlist());
    const auto inked = [&](double length, double position) {                    // columns with something to read, right of the position
        files.setDuration(files.at(1).id, length);
        const_cast<PlayerState&>(lib.app.player()).position = position;
        lib.library->refresh(kPlaylist | kPosition);
        lib.appear();
        lib.paintNow();
        const Looks looks(lib);
        const ui::Rect first = lib.place("row0"), words = PlaylistRows::progressBounds({first.x, first.y + ui::theme::row, first.w, first.h});
        const uint32_t ground = looks.at(words.x - 3, words.y + 7);
        int columns = 0;
        for (float x = words.x + 78; x < words.right(); x += 1 / lib.scale())
            for (float y = words.y; y < words.y + 14; y += 1 / lib.scale()) if (difference(looks.at(x, y), ground) > 40) { ++columns; break; }
        return columns;
    };
    CHECK(inked(359'999, 300'000) > 10);             // "83:20:00 of 99:59:59"
    CHECK_EQ(inked(999'999'999, 400'000), 0);        // only the position
}

TEST(playing_and_selected_can_be_told_apart) {
    Library lib;
    lib.app.playIndex(1);
    lib.app.togglePlay();
    lib.click(lib.row(3));
    lib.mouse(WM_MOUSEMOVE, lib.middle("title"));
    lib.appear();
    const auto ground = [&](const Looks& l, int row) { const ui::Point p = lib.row(row); return l.at(p.x, p.y); };
    const auto tile = [&](const Looks& l, int row) { const ui::Rect r = lib.place("row0"); return l.at(r.x + 16, lib.row(row).y); };
    {
        const Looks l(lib);
        CHECK_COLOR(ground(l, 0), kSheet, 2);
        CHECK_COLOR(ground(l, 1), over(kSheet, kBlue, 0.30f), 3);
        CHECK_COLOR(ground(l, 3), over(kSheet, kBlue, 0.30f), 3);
        CHECK_COLOR(tile(l, 1), kBlueTile, 3);                                   // the blue tile is only the playing file's
        CHECK(difference(tile(l, 3), kBlueTile) > 60);
    }
    lib.click(lib.row(1));
    lib.mouse(WM_MOUSEMOVE, lib.middle("title"));
    lib.paintNow();
    CHECK_COLOR(ground(Looks(lib), 1), over(kSheet, kBlue, 0.42f), 3);
    lib.library->setWindowActive(false);
    lib.paintNow();
    const Looks quiet(lib);
    CHECK_COLOR(ground(quiet, 1), over(kSheet, 0xFFFFFF, 0.10f), 3);
    CHECK_COLOR(tile(quiet, 1), kBlueTile, 3);
}

// Counts the frames that touch its place, and takes no clicks.
struct Probe : ui::Widget {
    int paints = 0;
    void paint(ui::Painter&) override { ++paints; }
    bool hitTest(ui::Point) const override { return false; }
};

TEST(a_position_repaints_only_the_playing_row) {
    std::vector<std::wstring> files;
    for (int i = 0; i < 40; ++i) files.push_back(L"C:\\file " + std::to_wstring(i) + L".mkv");
    Library lib(files);
    lib.app.playIndex(1);
    lib.settle();
    const auto probe = [&](ui::Rect at) { auto* p = lib.root().emplace<Probe>(); p->setBounds(at); return p; };
    const ui::Rect first = lib.place("row0"), playing{first.x, first.y + ui::theme::row, first.w, first.h}, block = PlaylistRows::progressBounds(playing);
    CHECK_EQ(block.w, 120.0f);
    const Probe* told = probe(block);
    const Probe* others[] = {probe({playing.x, playing.y + 3, block.x - 3 - playing.x, 32}), probe(first.inset(0, 3)), probe({first.x, playing.bottom() + 3, first.w, 32}), probe(lib.place("nav0")),
                             probe(lib.place("card")), probe(lib.place("title")), probe(lib.library->footerSlot())};
    const auto run = [&](int ms) { for (const ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end;) test::pump(20), lib.paintNow(); };
    run(2200);                                       // each frame also repaints the place of the last one
    const int before = told->paints;
    int outside = 0;
    for (const Probe* p : others) outside -= p->paints;
    const double from = lib.app.displayPosition();
    run(2600);
    for (const Probe* p : others) outside += p->paints;
    const double passed = lib.app.displayPosition() - from, pixels = passed / lib.app.player().duration * 120 * lib.scale();
    CHECK_EQ(outside, 0);
    std::printf("  %d frames for %.1f s and %.1f px\n", told->paints - before, passed, pixels);
    CHECK(told->paints - before >= 2 && told->paints - before <= passed + pixels + 2);
    CHECK(passed > 1.5);

    lib.key(VK_END);                                 // the row leaves the screen
    run(1200);                                       // until its bar has gone as well
    int frames = lib.frames;
    run(1300);
    CHECK_EQ(lib.frames, frames);
    lib.library->focusSearch();
    lib.type(L"file 20");                            // the row is not there at all
    lib.library->stopTyping();                       // no blinking caret
    run(1200);
    frames = lib.frames;
    run(1300);
    CHECK_EQ(lib.frames, frames);
}

// Its name is no longer grey, its warning sign has gone, its length is another one: the same files in the same order.
TEST(a_row_is_painted_again_when_its_file_changes) {
    Library lib;
    lib.app.playIndex(1);
    lib.app.togglePlay();
    lib.settle();
    const ui::Rect first = lib.place("row0");
    auto* row = lib.root().emplace<Probe>();
    row->setBounds({first.x, first.y + ui::theme::row, 100, first.h});
    lib.settle();
    auto& files = const_cast<Playlist&>(lib.app.playlist());                     // as the real app does when a file opens or fails
    for (const bool failed : {true, false}) {
        const int before = row->paints;
        files.setFailed(files.at(1).id, failed);
        lib.library->refresh(kPlaylist);
        lib.paintNow();
        CHECK(row->paints > before);
    }
}

TEST(the_list_moves_to_a_file_only_when_it_starts) {
    std::vector<std::wstring> files;
    for (int i = 0; i < 60; ++i) files.push_back(L"C:\\file " + std::to_wstring(i) + L".mkv");
    Library lib(files);
    lib.app.playIndex(40);
    lib.settle();
    CHECK(!lib.find("row0"));                        // the list went to the running file
    lib.key(VK_HOME);
    lib.settle();
    REQUIRE(lib.find("row0"));
    lib.app.removeItems({3});                        // the running file is now the 39th
    CHECK(lib.find("row0"));
    lib.app.moveItems({0}, 59);
    CHECK(lib.find("row0"));
    lib.app.next();
    CHECK(!lib.find("row0"));
}

TEST(the_hole_is_where_the_picture_goes) {
    Library lib;
    lib.app.playIndex(1);
    lib.app.togglePlay();
    lib.appear();
    for (const auto& [w, h] : {std::pair{960, 620}, {700, 480}}) {
        lib.size(w, h);
        test::pump(150);
        const ui::Rect slot = lib.library->previewSlot();
        const Looks l(lib);
        const float across = slot.x + slot.w / 2, down = slot.y + slot.h * 0.8f;
        const auto film = [&](float x, float y) { return moonrise((x - slot.x) / slot.w, (y - slot.y) / slot.h); };
        CHECK_COLOR(l.at(across, slot.y + 10), film(across, slot.y + 10), 12);
        for (const float x : {slot.x + 2, across, slot.right() - 2}) CHECK_COLOR(l.at(x, down), film(x, down), 8);
        const uint32_t card = l.at(slot.x - 3, down);
        CHECK(difference(card, l.at(slot.x + 2, down)) > 8);
        for (const float x : {slot.x + 0.7f, slot.right() - 0.7f}) CHECK(difference(l.at(x, slot.y + 0.7f), film(x, slot.y + 0.7f)) > 20);      // round corners
    }
}

// What is painted bit by bit looks like what is painted at once: nothing reaches out of its place and stays there.
TEST(no_traces_are_left_behind) {
    Library lib;
    lib.app.playIndex(1);
    lib.app.togglePlay();
    lib.appear();
    const auto everywhere = [&](const char* when) {
        lib.mouse(WM_MOUSEMOVE, lib.middle("title"));
        lib.root().invalidate();
        lib.paintNow();
        lib.library->setWindowActive(false), lib.paintNow();
        lib.library->setWindowActive(true), lib.paintNow();
        std::vector<std::string> places;
        lib.library->places([&](std::string_view name, ui::Rect) { places.emplace_back(name); });
        for (const std::string& name : places) lib.mouse(WM_MOUSEMOVE, lib.middle(name)), lib.paintNow();
        for (const char* mode : {"repeat1", "repeat0"}) lib.click(lib.middle(mode)), lib.paintNow();
        lib.mouse(WM_MOUSEMOVE, lib.middle("title"));
        test::pump(100);
        lib.paintNow();
        const scene::Shot bits = scene::capture(lib.hwnd());
        lib.root().invalidate();
        lib.paintNow();
        const scene::Shot whole = scene::capture(lib.hwnd());
        int worst = 0, x = 0, y = 0;
        for (int i = 0; i < whole.w * whole.h; ++i)
            if (const int d = difference(bits.pixels[i], whole.pixels[i]); d > worst) worst = d, x = i % whole.w, y = i / whole.w;
        if (worst > 2) test::fail(__FILE__, __LINE__, std::string(when) + ": " + std::to_string(worst) + " off at " + std::to_string(x) + ", " + std::to_string(y));
    };
    everywhere("playlist");
    lib.go("nav1");
    lib.doubleClick(lib.row(0));
    lib.settle();
    everywhere("folder");
    lib.size(480, 320);
    lib.library->setUpdate(L"Update ready", L"");
    everywhere("small");
}

double ms(const std::function<void()>& work) {
    LARGE_INTEGER a, b, f;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    work();
    QueryPerformanceCounter(&b);
    return 1000.0 * (b.QuadPart - a.QuadPart) / f.QuadPart;
}

TEST(a_hundred_thousand_files) {
    std::vector<std::wstring> files;
    for (int i = 0; i < 100'000; ++i) files.push_back(L"C:\\Films\\Holiday film number " + std::to_wstring(i) + (i % 3 ? L" in summer.mkv" : L" in winter.mkv"));
    Library lib({});
    constexpr size_t kAtOnce = 10'000;                                          // no request takes more
    const double add = ms([&] {
        for (size_t i = 0; i < files.size(); i += kAtOnce) lib.app.openPaths({files.begin() + i, files.begin() + i + kAtOnce}, App::Open::Append);
    });
    REQUIRE(lib.app.playlist().size() == files.size());
    const double paint = ms([&] { lib.paintNow(); });
    lib.library->focusSearch();
    double slowest = 0;
    for (const wchar_t c : std::wstring(L"film 999 winter")) slowest = std::max(slowest, ms([&] { lib.library->onChar(c); lib.paintNow(); }));
    CHECK(lib.key(VK_ESCAPE));
    const double end = ms([&] { lib.key(VK_ESCAPE); lib.key(VK_END); lib.paintNow(); });
    const double all = ms([&] { lib.key('A', true); lib.paintNow(); });
    const double play = ms([&] { lib.app.playIndex(50'000); lib.paintNow(); });
    CHECK_EQ(lib.playing(), std::string("Holiday film number 50000 in summer.mkv"));
    const double removed = ms([&] { lib.key(VK_DELETE); lib.paintNow(); });
    CHECK_EQ(lib.app.playlist().size(), size_t{0});
    std::printf("  add %.0f ms, first frame %.1f, slowest search key %.1f, End %.1f, select all %.1f, play %.1f, remove all %.1f\n", add, paint, slowest, end, all, play, removed);
    CHECK(slowest < 50);
    CHECK(end < 33 && all < 33 && play < 33);
}
