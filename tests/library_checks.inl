// Behaviour of the library view, driven by real window messages on a window that is never shown.

constexpr float kFirstRow = 24 + 20;                 // header and column headings
ui::Point row(int i, float x = 400) { return {x, kFirstRow + 24 * i + 12}; }
constexpr ui::Point kPlaylistEntry{60, 40}, kVideosEntry{60, 92}, kMusicEntry{60, 116};

struct Library : Preview {
    explicit Library(std::vector<std::wstring> files = {L"C:\\a one.mkv", L"C:\\b two.mkv", L"C:\\c three.mkv", L"C:\\d four.mkv", L"C:\\e five.mkv"}) {
        open({960, 532}, false);
        app.openPaths(files, App::Open::Append);
        library->setWindowActive(true);
        settle();
    }
    void settle() { test::pump(120); paintNow(); }   // folders arrive from their thread
    void type(const std::wstring& text) { for (const wchar_t c : text) library->onChar(c); }
    bool key(WPARAM vk, bool ctrl = false, bool shift = false) { return library->onKey(vk, ctrl, shift); }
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
    lib.doubleClick(row(2));
    CHECK_EQ(lib.playing(), std::string("c three.mkv"));
    CHECK(lib.key(VK_DOWN));
    CHECK(lib.key(VK_RETURN));
    CHECK_EQ(lib.playing(), std::string("d four.mkv"));
}

TEST(delete_removes_the_selection) {
    Library lib;
    lib.click(row(1));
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
    lib.click(row(3));                               // d
    lib.app.moveItems({4}, 0);                       // e to the front, done elsewhere
    CHECK_EQ(lib.order(), std::string("eabcd"));
    lib.app.removeItems({1});
    lib.key(VK_DELETE);
    CHECK_EQ(lib.order(), std::string("ebc"));
}

TEST(rows_are_dragged_to_a_new_place) {
    Library lib;
    const auto drag = [&](int from, int to) {
        lib.mouse(WM_MOUSEMOVE, row(from));
        lib.mouse(WM_LBUTTONDOWN, row(from), MK_LBUTTON);
        lib.mouse(WM_MOUSEMOVE, {400, row(from).y + 10}, MK_LBUTTON);
        lib.mouse(WM_MOUSEMOVE, {400, row(to).y + 8}, MK_LBUTTON);
        lib.mouse(WM_LBUTTONUP, {400, row(to).y + 8});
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
    lib.doubleClick(row(0));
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
    lib.click(kVideosEntry);
    lib.settle();
    lib.doubleClick(row(3));
    CHECK_EQ(lib.playing(), std::string("Harbour at dawn.mkv"));
    CHECK_EQ(lib.app.playlist().size(), size_t{6});
}

TEST(folders_are_entered_and_left) {
    Library lib;
    lib.click(kVideosEntry);
    lib.settle();
    lib.doubleClick(row(0));                         // Holidays
    lib.settle();
    lib.doubleClick(row(0));                         // Norway
    lib.settle();
    lib.doubleClick(row(0));
    CHECK_EQ(lib.playing(), std::string("Fjord.mp4"));
    CHECK(lib.key(VK_BACK));
    lib.settle();
    CHECK(lib.key(VK_DOWN));                         // Norway was selected again, next is the film
    CHECK(lib.key(VK_RETURN));
    CHECK_EQ(lib.playing(), std::string("Packing.mov"));
    lib.click({236, 12});                            // the arrow in the header
    lib.settle();
    CHECK(!lib.key(VK_BACK));                        // at the top
    lib.click(kPlaylistEntry);
    lib.settle();
    CHECK_EQ(lib.library->dropIndex({400, kFirstRow + 24 + 2}), size_t{1});
}

TEST(a_folder_opened_twice_while_it_is_read) {
    Library lib;
    lib.click(kVideosEntry);
    lib.settle();
    lib.doubleClick(row(0));                         // Holidays; the answer waits in the queue
    lib.doubleClick(row(0));                         // still the old rows
    lib.settle();
    CHECK(lib.key(VK_BACK));
    lib.settle();
    CHECK(!lib.key(VK_BACK));                        // one step was enough
}

TEST(a_folder_opened_again_is_read_again) {
    const std::wstring file = sampleRoot + L"\\Music\\New song.mp3";
    DeleteFileW(file.c_str());
    Library lib;
    lib.click(kMusicEntry);
    lib.settle();
    lib.doubleClick(row(0));
    CHECK_EQ(lib.playing(), std::string());
    makeFile(file, 1 << 20);
    lib.click(kMusicEntry);
    lib.settle();
    lib.doubleClick(row(0));
    CHECK_EQ(lib.playing(), std::string("New song.mp3"));
    DeleteFileW(file.c_str());
}

TEST(context_menu) {
    Library lib;
    const auto choose = [&](int at, std::vector<WPARAM> keys) {
        for (const WPARAM vk : keys) PostMessageW(lib.hwnd(), WM_KEYDOWN, vk, 0);
        lib.rightClick(row(at));
    };
    choose(1, {VK_DOWN, VK_RETURN});                 // Play
    CHECK_EQ(lib.playing(), std::string("b two.mkv"));
    choose(3, {VK_DOWN, VK_DOWN, VK_RETURN});        // Remove
    CHECK_EQ(lib.order(), std::string("abce"));
    choose(0, {VK_ESCAPE});
    CHECK_EQ(lib.order(), std::string("abce"));
    choose(0, {VK_END, VK_RETURN});                  // Remove all
    CHECK_EQ(lib.order(), std::string());
    lib.click(kVideosEntry);
    lib.settle();
    choose(3, {VK_END, VK_RETURN});                  // Add to playlist
    CHECK_EQ(lib.order(), std::string("H"));
    CHECK_EQ(lib.playing(), std::string());
}

TEST(dropped_files_find_their_place) {
    Library lib;
    CHECK_EQ(lib.library->dropIndex({400, kFirstRow + 2}), size_t{0});
    CHECK_EQ(lib.library->dropIndex({400, kFirstRow + 24 * 2 + 1}), size_t{2});
    CHECK_EQ(lib.library->dropIndex({400, kFirstRow + 24 * 2 + 20}), size_t{3});
    CHECK_EQ(lib.library->dropIndex({400, 500}), size_t{5});
    CHECK_EQ(lib.library->dropIndex({100, 300}), size_t{5});      // over the sidebar: to the end
    lib.library->focusSearch();
    lib.type(L"one");
    CHECK_EQ(lib.library->dropIndex({400, kFirstRow + 2}), size_t{5});
}

TEST(left_and_right_are_never_taken) {
    Library lib;
    const auto free = [&] {
        for (const WPARAM vk : {VK_LEFT, VK_RIGHT})
            for (const int mods : {0, 1, 2, 3}) CHECK(!lib.key(vk, mods & 1, mods & 2));
    };
    free();
    lib.click(row(2));
    free();
    lib.library->focusSearch();
    free();
    lib.type(L"two");
    free();
    lib.click(kVideosEntry);
    lib.settle();
    lib.click(row(0));
    free();
}

TEST(preview_slot_only_with_a_video) {
    Library lib({L"C:\\film.mkv", L"C:\\song.mp3"});
    CHECK_EQ(lib.library->previewSlot().w, 0.0f);
    lib.app.playIndex(0);
    const ui::Rect slot = lib.library->previewSlot();
    CHECK_NEAR(slot.w / slot.h, 16.0 / 9, 0.02);
    CHECK(slot.x >= 0 && slot.right() <= 220 && slot.bottom() <= 532);
    int clicks = 0;
    lib.library->onPreviewClick = [&] { ++clicks; };
    lib.click({slot.x + slot.w / 2, slot.y + slot.h / 2});
    CHECK_EQ(clicks, 1);
    lib.app.playIndex(1);
    CHECK_EQ(lib.library->previewSlot().w, 0.0f);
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
    const double add = ms([&] { lib.app.openPaths(files, App::Open::Append); });
    const double paint = ms([&] { lib.paintNow(); });
    lib.library->focusSearch();
    double slowest = 0;
    for (const wchar_t c : std::wstring(L"film 999 winter")) slowest = std::max(slowest, ms([&] { lib.library->onChar(c); lib.paintNow(); }));
    CHECK(lib.key(VK_ESCAPE));
    const double end = ms([&] { lib.key(VK_ESCAPE); lib.key(VK_END); lib.paintNow(); });
    const double all = ms([&] { lib.key('A', true); lib.paintNow(); });
    const double play = ms([&] { lib.app.playIndex(50'000); lib.paintNow(); });
    const double removed = ms([&] { lib.key(VK_DELETE); lib.paintNow(); });
    CHECK_EQ(lib.app.playlist().size(), size_t{0});
    std::printf("  add %.0f ms, first frame %.1f, slowest search key %.1f, End %.1f, select all %.1f, play %.1f, remove all %.1f\n", add, paint, slowest, end, all, play, removed);
    CHECK(slowest < 50);
    CHECK(end < 33 && all < 33 && play < 33);
}
