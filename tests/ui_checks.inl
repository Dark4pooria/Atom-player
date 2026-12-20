// Behaviour of the toolkit, driven by real window messages on a window that is never shown.

struct Pad : Window {
    Pad() {
        create({.title = L"checks", .bounds = {0, 0, 400, 300}});
        paintNow();
    }
    LPARAM px(Point p) const { return MAKELPARAM(std::lround(p.x * scale()), std::lround(p.y * scale())); }
    void move(Point p) { SendMessageW(hwnd(), WM_MOUSEMOVE, 0, px(p)); }
    void rest(Point p) {                          // the real pointer is elsewhere, so Windows reports at once that it left
        move(p);
        Sleep(20);
        MSG msg;
        PeekMessageW(&msg, hwnd(), WM_MOUSELEAVE, WM_MOUSELEAVE, PM_REMOVE);
    }
    void down(Point p, WPARAM keys = 0) { SendMessageW(hwnd(), WM_LBUTTONDOWN, MK_LBUTTON | keys, px(p)); }
    void up(Point p) { SendMessageW(hwnd(), WM_LBUTTONUP, 0, px(p)); }
    void click(Point p) { move(p); down(p); up(p); }
    void doubleClick(Point p) { click(p); SendMessageW(hwnd(), WM_LBUTTONDBLCLK, MK_LBUTTON, px(p)); up(p); }
    void rightClick(Point p) { SendMessageW(hwnd(), WM_RBUTTONDOWN, MK_RBUTTON, px(p)); SendMessageW(hwnd(), WM_RBUTTONUP, 0, px(p)); }
    void wheel(Point p, int delta) {
        const RECT r = toScreen({p.x, p.y, 0, 0});
        SendMessageW(hwnd(), WM_MOUSEWHEEL, MAKEWPARAM(0, delta), MAKELPARAM(r.left, r.top));
    }
};

struct HeldKey {                                  // Shift or Ctrl as GetKeyState sees it
    explicit HeldKey(int vk) { GetKeyboardState(before_.data()); auto now = before_; now[vk] = 0x80; SetKeyboardState(now.data()); }
    ~HeldKey() { SetKeyboardState(before_.data()); }
private:
    std::array<BYTE, 256> before_{};
};

using Rows = std::vector<size_t>;

TEST(button_group_clicks) {
    Pad pad;
    auto* group = pad.root().emplace<ButtonGroup>();
    group->setItems({{.id = 7, .icon = Icon::Play, .tooltip = L"Play"}, {.id = 8, .icon = Icon::Stop, .enabled = false}, {.id = 9, .icon = Icon::Next}});
    group->setBounds({10, 10, 90, 22});
    std::vector<int> clicks;
    group->onClick = [&](int id) { clicks.push_back(id); };
    pad.click({20, 20});
    pad.click({55, 20});                          // disabled
    pad.click({85, 20});
    CHECK(clicks == std::vector<int>({7, 9}));
    pad.down({20, 20});
    pad.move({85, 20});
    pad.up({85, 20});                             // released on another button
    pad.down({20, 20});
    pad.move({200, 200});
    pad.up({200, 200});                           // released outside
    CHECK_EQ(clicks.size(), size_t{2});
    CHECK(group->tooltipAt({20, 20}) == L"Play");
    CHECK_EQ(GetCapture() == pad.hwnd(), false);
}

TEST(push_button_and_checkbox) {
    Pad pad;
    auto* button = pad.root().emplace<PushButton>(L"OK");
    auto* box = pad.root().emplace<Checkbox>(L"Enable");
    button->setBounds({10, 10, 80, 22});
    box->setBounds({10, 40, 80, 22});
    int clicks = 0;
    std::vector<bool> changes;
    button->onClick = [&] { ++clicks; };
    box->onChange = [&](bool on) { changes.push_back(on); };
    pad.click({20, 20});
    pad.doubleClick({20, 20});                    // quick clicks all count
    CHECK_EQ(clicks, 3);
    button->setEnabled(false);
    pad.click({20, 20});
    CHECK_EQ(clicks, 3);
    pad.click({20, 50});
    pad.click({20, 50});
    CHECK(changes == std::vector<bool>({true, false}));
    box->setChecked(true);
    CHECK_EQ(changes.size(), size_t{2});          // only the user's clicks report
}

TEST(a_widget_may_remove_itself) {
    Pad pad;
    Widget& root = pad.root();
    int clicks = 0;
    auto* button = root.emplace<PushButton>(L"Remove");
    button->setBounds({10, 10, 80, 22});
    button->onClick = [&] {
        root.removeAllChildren();
        root.emplace<PushButton>(L"New")->setBounds({10, 10, 80, 22});
        ++clicks;
    };
    pad.click({20, 20});
    pad.click({20, 20});                          // the new one
    CHECK_EQ(clicks, 1);
}

TEST(timeline_seeks_and_drags) {
    Pad pad;
    auto* line = pad.root().emplace<Timeline>();
    line->setBounds({10, 10, 211, 22});           // knob travel: 200, from x = 15.5
    std::vector<std::pair<double, Timeline::Phase>> seeks;
    line->onSeek = [&](double f, Timeline::Phase p) { seeks.push_back({f, p}); };
    line->timeText = [](double f) { return std::to_wstring(std::lround(f * 100)); };
    pad.click({115.5f, 20});
    CHECK(seeks.empty());                         // nothing loaded
    line->setSeekable(true);
    pad.move({115.5f, 20});
    CHECK(line->tooltipAt({115.5f, 20}) == L"50");
    pad.down({115.5f, 20});
    line->setValue(0.1);                          // the engine reports an old position during the drag
    pad.move({165.5f, 200});
    pad.move({900, 20});
    pad.up({900, 20});
    REQUIRE(seeks.size() == 4);
    CHECK_NEAR(seeks[0].first, 0.5, 0.01);
    CHECK(seeks[0].second == Timeline::Phase::Begin);
    CHECK_NEAR(seeks[1].first, 0.75, 0.01);
    CHECK(seeks[2].second == Timeline::Phase::Drag);
    CHECK_NEAR(seeks[3].first, 1.0, 1e-9);
    CHECK(seeks[3].second == Timeline::Phase::End);
    pad.down({115.5f, 20});
    SendMessageW(pad.hwnd(), WM_CAPTURECHANGED, 0, 0);
    CHECK(seeks.back().second == Timeline::Phase::End);           // never left hanging
    CHECK_EQ(seeks.size(), size_t{6});
}

TEST(timeline_markers_win_over_the_knob) {
    Pad pad;
    auto* line = pad.root().emplace<Timeline>();
    line->setBounds({10, 10, 211, 22});
    line->setSeekable(true);
    line->setValue(0.5);
    line->setMarkers(0.5, 0.8);
    int seeks = 0;
    std::vector<std::pair<bool, double>> marks;
    line->onSeek = [&](double, Timeline::Phase) { ++seeks; };
    line->onMarker = [&](bool isA, double f, Timeline::Phase) { marks.push_back({isA, f}); };
    pad.down({112, 20});                          // on the flag of A, also over the knob
    pad.move({55.5f, 20});
    pad.up({55.5f, 20});
    CHECK_EQ(seeks, 0);
    REQUIRE(marks.size() == 3);
    CHECK(marks[1].first);
    CHECK_NEAR(marks[2].second, 0.2, 0.01);
    pad.click({178, 20});                         // flag of B flies to the right
    CHECK_EQ(marks.back().first, false);
}

TEST(slider_snaps_resets_and_wheels) {
    Pad pad;
    auto* slider = pad.root().emplace<Slider>(0, 200, 100, 5);
    slider->setBounds({10, 10, 210, 22});         // one unit per DIP, from x = 15
    slider->notch = 100;
    double seen = -1;
    slider->onChange = [&](double v) { seen = v; };
    pad.down({15 + 150, 20});
    CHECK_NEAR(seen, 150, 0.6);
    pad.move({15 + 102, 20});
    CHECK_EQ(seen, 100.0);                        // within 1.5 % of the notch
    pad.move({15 + 105, 20});
    CHECK_NEAR(seen, 105, 0.6);
    slider->setValue(10);
    CHECK_NEAR(slider->value(), 105, 0.6);        // ignored while dragging
    pad.up({15 + 105, 20});
    slider->setValue(40);
    pad.wheel({100, 20}, 120);
    CHECK_EQ(seen, 45.0);
    for (int i = 0; i < 4; ++i) pad.wheel({100, 20}, -30);
    CHECK_EQ(seen, 40.0);                         // touchpads send parts of a notch
    pad.doubleClick({15 + 30, 20});
    CHECK_EQ(seen, 100.0);
    auto* vertical = pad.root().emplace<Slider>(-20, 20, 0, 1, true);
    vertical->setBounds({300, 10, 26, 120});
    vertical->onChange = [&](double v) { seen = v; };
    pad.click({313, 12});
    CHECK_EQ(seen, 20.0);
}

TEST(slow_scrolling_adds_up_for_whole_numbers) {
    Pad pad;
    auto* slider = pad.root().emplace<Slider>(-100, 100, 0, 1);
    slider->setBounds({10, 10, 210, 22});
    int changes = 0, value = 0;
    slider->onChange = [&](double v) {            // as in the effects panel: the program knows whole numbers and answers at once
        ++changes;
        value = std::lround(v);
        slider->setValue(value);
    };
    for (int i = 0; i < 10; ++i) pad.wheel({100, 20}, 12);
    CHECK_EQ(value, 1);
    CHECK_EQ(changes, 1);
    for (int i = 0; i < 20; ++i) pad.wheel({100, 20}, -12);
    CHECK_EQ(value, -1);
    pad.move({100, 20});
    for (int i = 0; i < 9; ++i) pad.wheel({100, 20}, 12);
    pad.move({300, 200});                         // the rest does not wait for the next visit
    pad.wheel({100, 20}, 12);
    CHECK_EQ(value, -1);
    pad.wheel({100, 20}, 120);
    CHECK_EQ(value, 0);
}

TEST(list_selects_like_windows) {
    Pad pad;
    Tracks tracks;
    auto* list = pad.root().emplace<ListView>();
    list->setBounds({0, 0, 300, 240});
    list->model = &tracks;
    list->modelChanged();
    const auto row = [](int i) { return Point{50, 24.0f * i + 12}; };
    pad.click(row(2));
    CHECK(list->selection() == Rows({2}));
    { HeldKey shift(VK_SHIFT); pad.click(row(5)); }
    CHECK(list->selection() == Rows({2, 3, 4, 5}));
    { HeldKey ctrl(VK_CONTROL); pad.click(row(3)); pad.click(row(8)); }
    CHECK(list->selection() == Rows({2, 4, 5, 8}));
    pad.click(row(4));                            // a plain click inside the selection leaves only that row
    CHECK(list->selection() == Rows({4}));
    size_t activated = 0;
    list->onActivate = [&](size_t i) { activated = i; };
    pad.doubleClick(row(6));
    CHECK_EQ(activated, size_t{6});
    Rows menu;
    list->onContextMenu = [&](Rows rows, POINT) { menu = std::move(rows); };
    pad.rightClick(row(1));
    CHECK(menu == Rows({1}));

    CHECK(list->onKey(VK_DOWN, false, false));
    CHECK(list->onKey(VK_DOWN, false, true));
    CHECK(list->selection() == Rows({2, 3}));
    CHECK(list->onKey(VK_END, false, false));
    CHECK(list->selection() == Rows({99999}));
    CHECK(list->dropIndexAt({50, 239}) == std::optional<size_t>(100000));         // scrolled to the end
    Rows deleted;
    list->onDelete = [&](Rows rows) { deleted = std::move(rows); };
    CHECK(list->onKey(VK_DELETE, false, false));
    CHECK(deleted == Rows({99999}));
    CHECK(list->onKey('A', true, false));
    CHECK_EQ(list->selection().size(), size_t{100000});
    CHECK_EQ(list->onKey(VK_LEFT, false, false), false);
    CHECK_EQ(list->onKey(VK_RIGHT, false, false), false);

    int changes = 0;
    list->onSelectionChanged = [&] { ++changes; };
    tracks.rows = 3;
    list->modelChanged();
    CHECK_EQ(changes, 1);
    CHECK(list->selection() == Rows({0, 1, 2}));
    CHECK(list->dropIndexAt({50, 200}) == std::optional<size_t>(3));
    CHECK(!list->dropIndexAt({350, 20}));
    tracks.rows = 0;
    list->modelChanged();
    CHECK_EQ(list->onKey(VK_DOWN, false, false), false);          // so that Down can change the volume
    pad.click(row(1));
    CHECK(list->selection().empty());
}

TEST(a_pressed_row_that_is_gone_is_forgotten) {
    Pad pad;
    Tracks tracks;
    tracks.rows = 10;
    auto* list = pad.root().emplace<ListView>();
    list->setBounds({0, 0, 300, 240});
    list->model = &tracks;
    list->modelChanged();
    list->setSelection({0, 1, 2, 3, 4, 5, 6, 7, 8, 9});
    std::optional<size_t> activated;
    list->onActivate = [&](size_t row) { activated = row; };
    const Point last{50, 24 * 9 + 12};
    pad.move(last);
    pad.down(last);                               // in a multi-selection the release decides
    tracks.rows = 3;
    list->modelChanged();
    pad.up(last);
    list->onKey(VK_RETURN, false, false);
    CHECK(!activated || *activated < 3);
    pad.down({50, 12});
    list->setSelection({2});                      // chosen by the program in the meantime
    pad.up({50, 12});
    CHECK(list->selection() == Rows({2}));
}

TEST(list_reorders_by_dragging) {
    Pad pad;
    Tracks tracks;
    tracks.rows = 20;
    auto* list = pad.root().emplace<ListView>();
    list->setBounds({0, 0, 300, 240});
    list->model = &tracks;
    list->reorderable = true;
    list->modelChanged();
    std::vector<std::pair<Rows, size_t>> moves;
    list->onReorder = [&](Rows rows, size_t before) { moves.push_back({std::move(rows), before}); };
    const auto drag = [&](Point from, Point to) { pad.move(from); pad.down(from); pad.move({from.x, from.y + 5}); pad.move(to); pad.up(to); };
    drag({50, 12}, {50, 24 * 4 + 2});
    REQUIRE(moves.size() == 1);
    CHECK(moves[0].first == Rows({0}));
    CHECK_EQ(moves[0].second, size_t{4});
    drag({50, 24 * 3 + 12}, {50, 24 * 4 + 4});    // dropped where it was
    CHECK_EQ(moves.size(), size_t{1});
    list->setSelection({1, 5});
    drag({50, 24 * 5 + 12}, {50, 3});
    REQUIRE(moves.size() == 2);
    CHECK(moves[1].first == Rows({1, 5}));
    CHECK_EQ(moves[1].second, size_t{0});
    pad.down({50, 12});
    pad.move({50, 60});
    SendMessageW(pad.hwnd(), WM_CAPTURECHANGED, 0, 0);            // Alt+Tab in the middle of a drag
    pad.up({50, 60});
    CHECK_EQ(moves.size(), size_t{2});
}

TEST(list_scrolls) {
    Pad pad;
    Tracks tracks;
    auto* list = pad.root().emplace<ListView>();
    list->setBounds({0, 0, 300, 240});
    list->model = &tracks;
    list->modelChanged();
    const auto firstRow = [&] { return *list->dropIndexAt({50, 0.5f}); };
    pad.wheel({50, 50}, -60);                     // half a notch moves at once
    CHECK(firstRow() > 0);
    list->scrollTo(50000);
    CHECK_EQ(firstRow(), size_t{50000 - 9});
    list->scrollTo(50000 - 3);                    // already in view
    CHECK_EQ(firstRow(), size_t{50000 - 9});
    pad.wheel({50, 50}, -120);                    // a whole notch glides
    for (int i = 0; i < 60; ++i) { pump(5); pad.paintNow(); }
    CHECK(firstRow() > 50000 - 9);
    pad.move({296, 100});
    pad.down({296, 100});                         // into the scroll bar: jumps there
    pad.move({296, 1000});
    pad.up({296, 1000});
    CHECK_EQ(firstRow(), size_t{100000 - 10});
}

TEST(wheel_bubbles_to_parents) {
    struct Outer : Widget { int seen = 0; bool onWheel(const MouseEvent&) override { ++seen; return true; } };
    Pad pad;
    auto* outer = pad.root().emplace<Outer>();
    outer->setBounds({0, 0, 300, 200});
    outer->emplace<PushButton>(L"x")->setBounds({10, 10, 80, 22});
    pad.wheel({20, 20}, 120);
    CHECK_EQ(outer->seen, 1);
    pad.wheel({350, 250}, 120);
    CHECK_EQ(outer->seen, 1);
}

TEST(search_field_edits) {
    Pad pad;
    auto* field = pad.root().emplace<SearchField>();
    field->setBounds({10, 10, 160, 20});
    std::wstring seen = L"-";
    field->onChange = [&](const std::wstring& t) { seen = t; };
    CHECK_EQ(field->onChar(L'a'), false);         // not focused
    pad.click({50, 20});
    CHECK(field->focused());
    for (const wchar_t c : std::wstring(L"caf\u00e9 \xD83C\xDFAC")) CHECK(field->onChar(c));
    CHECK(seen == L"caf\u00e9 \xD83C\xDFAC");
    CHECK(field->onKey(VK_BACK, false));          // an emoji is one character
    CHECK(seen == L"caf\u00e9 ");
    CHECK_EQ(field->onKey(VK_LEFT, false), false);
    CHECK_EQ(field->onKey(VK_RIGHT, false), false);
    CHECK(field->onKey(VK_BACK, true));
    CHECK(seen.empty());
    CHECK_EQ(field->onKey(VK_ESCAPE, false), false);              // empty: the owner may leave the field
    field->setText(L"x");
    pad.click({160, 20});                         // the round x
    CHECK(field->text().empty());
}

TEST(search_field_has_a_limit) {
    Pad pad;
    auto* field = pad.root().emplace<SearchField>();
    field->setBounds({10, 10, 160, 20});
    field->setFocused(true);
    for (int i = 0; i < 2000; ++i) field->onChar(L'x');
    CHECK(field->text().size() <= 256);           // every repaint measures all of it
    CHECK(field->text().size() > 100);
}

TEST(tabs_select) {
    Pad pad;
    auto* tabs = pad.root().emplace<Tabs>(std::vector<std::wstring>{L"One", L"Two", L"Three"});
    tabs->setBounds({0, 0, 300, 22});
    int seen = -1;
    tabs->onSelect = [&](int i) { seen = i; };
    pad.click({290, 10});
    CHECK_EQ(seen, 2);
    tabs->select(0);
    CHECK_EQ(seen, 2);
    CHECK_EQ(tabs->selected(), 0);
}

TEST(only_the_changed_part_repaints) {
    struct Counter : Widget { int paints = 0; void paint(Painter&) override { ++paints; } };
    Pad pad;
    auto* a = pad.root().emplace<Counter>();
    auto* b = pad.root().emplace<Counter>();
    a->setBounds({0, 0, 50, 50});
    b->setBounds({200, 100, 50, 50});
    pad.paintNow();
    a->invalidate();
    pad.paintNow();                               // two buffers: the second still needs everything
    const int before = b->paints;
    for (int i = 0; i < 4; ++i) {
        a->invalidate();
        pad.paintNow();
    }
    CHECK_EQ(b->paints, before);
    const int painted = a->paints;
    pad.paintNow();                               // nothing changed
    CHECK_EQ(a->paints, painted);
    b->setVisible(false);
    b->invalidate();
    pad.paintNow();
    CHECK_EQ(b->paints, before);
}

TEST(hover_follows_the_pointer) {
    struct Probe : Widget { std::string log; void onMouseEnter() override { log += 'e'; } void onMouseLeave() override { log += 'l'; } };
    Pad pad;
    auto* a = pad.root().emplace<Probe>();
    auto* b = pad.root().emplace<Probe>();
    a->setBounds({0, 0, 50, 50});
    b->setBounds({50, 0, 50, 50});
    pad.move({10, 10});
    pad.move({20, 10});
    pad.move({60, 10});
    SendMessageW(pad.hwnd(), WM_MOUSELEAVE, 0, 0);
    CHECK(a->log == "el");
    CHECK(b->log == "el");
}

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

// The engine draws the video into a child window with its own swap chain. It has to cover our pixels.
TEST(child_window_is_above_our_pixels) {
    struct Red : Window { void onPaint(Painter& p, Size s) override { p.fill({0, 0, s.w, s.h}, rgb(0xC00000)); } } parent;
    REQUIRE(parent.create({.exStyle = WS_EX_TOOLWINDOW, .bounds = {40, 40, 240, 200}, .activates = false}));
    const HWND child = CreateWindowExW(0, L"Static", L"", WS_CHILD | WS_VISIBLE, 50, 40, 100, 80, parent.hwnd(), nullptr, nullptr, nullptr);
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    REQUIRE(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    REQUIRE(SUCCEEDED(device.As(&dxgi)) && SUCCEEDED(dxgi->GetAdapter(&adapter)) && SUCCEEDED(adapter->GetParent(IID_PPV_ARGS(&factory))));
    DXGI_SWAP_CHAIN_DESC1 desc{100, 80, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, {1, 0}, DXGI_USAGE_RENDER_TARGET_OUTPUT, 2, DXGI_SCALING_STRETCH, DXGI_SWAP_EFFECT_FLIP_DISCARD};
    ComPtr<IDXGISwapChain1> chain;
    REQUIRE(SUCCEEDED(factory->CreateSwapChainForHwnd(device.Get(), child, &desc, nullptr, nullptr, &chain)));
    ComPtr<ID3D11Texture2D> buffer;
    ComPtr<ID3D11RenderTargetView> view;
    chain->GetBuffer(0, IID_PPV_ARGS(&buffer));
    device->CreateRenderTargetView(buffer.Get(), nullptr, &view);
    const float blue[] = {0, 0, 1, 1};
    parent.paintNow();
    ShowWindow(parent.hwnd(), SW_SHOWNOACTIVATE);
    context->ClearRenderTargetView(view.Get(), blue);
    chain->Present(0, 0);
    pump(150);
    const Picture shot = capture(parent.hwnd());
    CHECK_EQ(shot.at(100, 80), 0x0000FFu);        // the child
    CHECK_EQ(shot.at(10, 10), 0xC00000u);         // around it
    parent.invalidate();
    pump(100);
    CHECK_EQ(capture(parent.hwnd()).at(100, 80), 0x0000FFu);
}

TEST(windows_survive_device_loss_resizing_and_hiding) {
    struct Green : Window { void onPaint(Painter& p, Size s) override { p.fill({0, 0, s.w, s.h}, rgb(0x00A000)); } } window;
    REQUIRE(window.create({.exStyle = WS_EX_TOOLWINDOW, .bounds = {40, 40, 200, 160}, .activates = false}));
    ShowWindow(window.hwnd(), SW_SHOWNOACTIVATE);
    pump(80);
    const auto green = [&](int x, int y) { return capture(window.hwnd()).at(x, y) == 0x00A000u; };
    CHECK(green(5, 5));
    const unsigned generation = devices()->generation;
    rebuildDevices();
    pump(80);
    CHECK(devices()->generation != generation);
    CHECK(green(5, 5));
    SendMessageW(window.hwnd(), WM_ENTERSIZEMOVE, 0, 0);
    for (int i = 0; i < 40; ++i) SetWindowPos(window.hwnd(), nullptr, 0, 0, 160 + 5 * i, 120 + 3 * i, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(window.hwnd(), WM_EXITSIZEMOVE, 0, 0);
    pump(50);
    CHECK(green(350, 230));
    ShowWindow(window.hwnd(), SW_HIDE);
    ShowWindow(window.hwnd(), SW_SHOWNOACTIVATE);
    pump(50);
    CHECK(green(350, 230));
}

// Only the one function that a window needs when it has no buffers. The device has been removed, but nothing has said so yet.
struct LostFactory : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDXGIFactory2> {
    STDMETHOD(CreateSwapChainForComposition)(IUnknown*, const DXGI_SWAP_CHAIN_DESC1*, IDXGIOutput*, IDXGISwapChain1**) override { return DXGI_ERROR_DEVICE_REMOVED; }
    STDMETHOD(SetPrivateData)(REFGUID, UINT, const void*) override { return E_NOTIMPL; }
    STDMETHOD(SetPrivateDataInterface)(REFGUID, const IUnknown*) override { return E_NOTIMPL; }
    STDMETHOD(GetPrivateData)(REFGUID, UINT*, void*) override { return E_NOTIMPL; }
    STDMETHOD(GetParent)(REFIID, void**) override { return E_NOTIMPL; }
    STDMETHOD(EnumAdapters)(UINT, IDXGIAdapter**) override { return E_NOTIMPL; }
    STDMETHOD(MakeWindowAssociation)(HWND, UINT) override { return E_NOTIMPL; }
    STDMETHOD(GetWindowAssociation)(HWND*) override { return E_NOTIMPL; }
    STDMETHOD(CreateSwapChain)(IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**) override { return E_NOTIMPL; }
    STDMETHOD(CreateSoftwareAdapter)(HMODULE, IDXGIAdapter**) override { return E_NOTIMPL; }
    STDMETHOD(EnumAdapters1)(UINT, IDXGIAdapter1**) override { return E_NOTIMPL; }
    STDMETHOD_(BOOL, IsCurrent)() override { return FALSE; }
    STDMETHOD_(BOOL, IsWindowedStereoEnabled)() override { return FALSE; }
    STDMETHOD(CreateSwapChainForHwnd)(IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**) override { return E_NOTIMPL; }
    STDMETHOD(CreateSwapChainForCoreWindow)(IUnknown*, IUnknown*, const DXGI_SWAP_CHAIN_DESC1*, IDXGIOutput*, IDXGISwapChain1**) override { return E_NOTIMPL; }
    STDMETHOD(GetSharedResourceAdapterLuid)(HANDLE, LUID*) override { return E_NOTIMPL; }
    STDMETHOD(RegisterStereoStatusWindow)(HWND, UINT, DWORD*) override { return E_NOTIMPL; }
    STDMETHOD(RegisterStereoStatusEvent)(HANDLE, DWORD*) override { return E_NOTIMPL; }
    STDMETHOD_(void, UnregisterStereoStatus)(DWORD) override {}
    STDMETHOD(RegisterOcclusionStatusWindow)(HWND, UINT, DWORD*) override { return E_NOTIMPL; }
    STDMETHOD(RegisterOcclusionStatusEvent)(HANDLE, DWORD*) override { return E_NOTIMPL; }
    STDMETHOD_(void, UnregisterOcclusionStatus)(DWORD) override {}
};

TEST(a_device_lost_between_paints_is_replaced) {
    struct Green : Window { void onPaint(Painter& p, Size s) override { p.fill({0, 0, s.w, s.h}, rgb(0x00A000)); } } window;
    REQUIRE(window.create({.exStyle = WS_EX_TOOLWINDOW, .bounds = {40, 40, 200, 160}, .activates = false}));
    const unsigned generation = devices()->generation;
    devices()->factory = Microsoft::WRL::Make<LostFactory>();     // the first paint needs buffers, as after minimising or for a new menu
    ShowWindow(window.hwnd(), SW_SHOWNOACTIVATE);
    pump(80);
    CHECK_EQ(devices()->generation, generation + 1);
    CHECK_EQ(capture(window.hwnd()).at(5, 5), 0x00A000u);
}

TEST(a_fade_neither_repaints_nor_jumps) {
    struct Counter : Window { int paints = 0; void onPaint(Painter& p, Size s) override { ++paints; p.fill({0, 0, s.w, s.h}, rgb(0xFFFFFF)); } } window;
    REQUIRE(window.create({.exStyle = WS_EX_TOOLWINDOW, .bounds = {40, 40, 160, 120}, .activates = false}));
    ShowWindow(window.hwnd(), SW_SHOWNOACTIVATE);
    pump(80);
    const int paints = window.paints;
    const auto level = [&] { return capture(window.hwnd()).at(80, 60) & 0xFF; };
    CHECK_EQ(level(), 0xFFu);
    window.fadeTo(0, 400);
    pump(150);
    const auto half = level();
    CHECK(half > 0x10 && half < 0xE0);
    pump(400);
    CHECK_EQ(level(), 0u);
    window.fadeTo(1, 0);
    pump(50);
    CHECK_EQ(level(), 0xFFu);
    CHECK_EQ(window.paints, paints);
}

TEST(moving_to_another_monitor_changes_the_scale) {
    struct Sized : Window { Size size; void onLayout(Size s) override { size = s; } } window;
    REQUIRE(window.create({.bounds = {0, 0, 400, 300}}));
    for (const int dpi : {144, 192, 120, 96}) {
        RECT r{0, 0, MulDiv(400, dpi, 96), MulDiv(300, dpi, 96)};
        SendMessageW(window.hwnd(), WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&r));
        CHECK_NEAR(window.scale(), dpi / 96.0, 1e-6);
        CHECK_NEAR(window.size.w, 400, 1);
        CHECK_NEAR(window.size.h, 300, 1);
    }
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

int runChecks(const std::string& filter) {
    char program[] = "ui_gallery";
    std::string name = filter;
    char* args[] = {program, name.data()};
    return atom::test::run(filter.empty() ? 1 : 2, args);
}
