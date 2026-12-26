// Behaviour of the toolkit, driven by real window messages on a window that is never shown.

struct Pad : Window {
    Pad() {
        create({.title = L"checks", .bounds = {0, 0, 400, 400}});
        const int px = static_cast<int>(400 * scale());                          // the same room on every monitor
        SetWindowPos(hwnd(), nullptr, 0, 0, px, px, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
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

Point middle(Rect r) { return {r.x + r.w / 2, r.y + r.h / 2}; }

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

TEST(a_button_forgets_a_press_while_disabled) {
    Pad pad;
    auto* button = pad.root().emplace<PushButton>(L"Stop");
    button->setBounds({10, 10, 80, 28});
    int clicks = 0;
    button->onClick = [&] { ++clicks; };
    const Point on = middle(button->bounds());
    pad.move(on);
    pad.down(on);
    button->setEnabled(false);                    // the file ends in this moment
    pad.up(on);
    button->setEnabled(true);
    pad.up(on);                                   // of a press that began elsewhere
    CHECK_EQ(clicks, 0);
    pad.click(on);
    CHECK_EQ(clicks, 1);
}

TEST(a_group_forgets_a_press_while_disabled) {
    Pad pad;
    auto* group = pad.root().emplace<ButtonGroup>();
    group->setItems({{.id = 7, .icon = Icon::Play}, {.id = 8, .icon = Icon::Stop}});
    group->setBounds({10, 10, 60, 22});
    auto* choice = pad.root().emplace<Segments>(std::vector<std::wstring>{L"Off", L"One", L"All"});
    choice->setBounds({10, 50, choice->preferredWidth(), Segments::kHeight});
    int clicks = 0;
    group->onClick = [&](int) { ++clicks; };
    choice->onSelect = [&](int) { ++clicks; };
    for (const auto& [widget, on] : {std::pair<Widget*, Point>{group, {20, 20}}, {choice, middle(choice->segmentBounds(1))}}) {
        pad.move(on);
        pad.down(on);
        widget->setEnabled(false);
        pad.up(on);
        widget->setEnabled(true);
        pad.up(on);
    }
    CHECK_EQ(clicks, 0);
    CHECK_EQ(choice->selected(), 0);
}

TEST(a_slider_forgets_a_drag_while_disabled) {
    Pad pad;
    auto* slider = pad.root().emplace<Slider>(0, 100, 50, 5);
    slider->setBounds({10, 10, 200, 22});
    pad.move(slider->pointAt(50));
    pad.down(slider->pointAt(50));
    pad.move(slider->pointAt(60));
    slider->setEnabled(false);                    // the next file has no picture to crop
    pad.up(slider->pointAt(60));
    slider->setEnabled(true);
    pad.move(slider->pointAt(90));                // no button is held
    CHECK_NEAR(slider->value(), 60, 1);
    slider->setValue(20);                         // and the owner has the say again
    CHECK_NEAR(slider->value(), 20, 0.01);
}

TEST(every_control_forgets_a_press_while_disabled) {
    Pad pad;
    auto* box = pad.root().emplace<Checkbox>(L"Enable");
    box->setBounds({10, 10, 80, 22});
    auto* timeline = pad.root().emplace<Timeline>();
    timeline->setBounds({10, 50, 200, 22});
    timeline->setSeekable(true);
    int changes = 0, ends = 0;
    box->onChange = [&](bool) { ++changes; };
    timeline->onSeek = [&](double, Timeline::Phase phase) { ends += phase == Timeline::Phase::End; };
    pad.move(middle(box->bounds()));
    pad.down(middle(box->bounds()));
    box->setEnabled(false);
    CHECK(GetCapture() != pad.hwnd());
    box->setEnabled(true);
    pad.up(middle(box->bounds()));                // of a press that began before
    CHECK_EQ(changes, 0);
    pad.move(timeline->pointAt(0.5));
    pad.down(timeline->pointAt(0.5));
    timeline->setEnabled(false);
    CHECK_EQ(ends, 1);                            // its owner hears that the drag is over
}

TEST(a_control_may_be_disabled_by_its_own_press) {
    Pad pad;
    auto* slider = pad.root().emplace<Slider>(0, 100, 50, 5);
    slider->setBounds({10, 10, 200, 22});
    slider->onChange = [&](double) { slider->setEnabled(false); };
    pad.move(slider->pointAt(80));
    pad.down(slider->pointAt(80));
    CHECK(GetCapture() != pad.hwnd());
    pad.up(slider->pointAt(80));
    slider->onChange = nullptr;
    slider->setEnabled(true);
    pad.move(slider->pointAt(20));                // no button is held
    CHECK_NEAR(slider->value(), 80, 1);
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
    line->setBounds({10, 10, 211, 22});
    const Point half = line->pointAt(0.5);
    std::vector<std::pair<double, Timeline::Phase>> seeks;
    line->onSeek = [&](double f, Timeline::Phase p) { seeks.push_back({f, p}); };
    line->timeText = [](double f) { return std::to_wstring(std::lround(f * 100)); };
    pad.click(half);
    CHECK(seeks.empty());                         // nothing loaded
    line->setSeekable(true);
    pad.move(half);
    CHECK(line->tooltipAt(half) == L"50");
    pad.down(half);
    line->setValue(0.1);                          // the engine reports an old position during the drag
    pad.move({line->pointAt(0.75).x, 200});
    pad.move({900, 20});
    pad.up({900, 20});
    REQUIRE(seeks.size() == 4);
    CHECK_NEAR(seeks[0].first, 0.5, 0.01);
    CHECK(seeks[0].second == Timeline::Phase::Begin);
    CHECK_NEAR(seeks[1].first, 0.75, 0.01);
    CHECK(seeks[2].second == Timeline::Phase::Drag);
    CHECK_NEAR(seeks[3].first, 1.0, 1e-9);
    CHECK(seeks[3].second == Timeline::Phase::End);
    pad.down(half);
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
    const Rect grip = line->gripBounds(true);
    const Point knob = line->pointAt(0.5), on{grip.right() - 1, knob.y};
    CHECK(std::abs(on.x - knob.x) < 6);           // over the knob too
    pad.down(on);
    pad.move(line->pointAt(0.2));
    pad.up(line->pointAt(0.2));
    CHECK_EQ(seeks, 0);
    REQUIRE(marks.size() == 3);
    CHECK(marks[1].first);
    CHECK_NEAR(marks[2].second, 0.2, 0.01);
    CHECK(line->gripBounds(false).x >= line->pointAt(0.8).x);     // outside the section
    pad.click(middle(line->gripBounds(false)));
    CHECK_EQ(marks.back().first, false);
}

TEST(slider_snaps_resets_and_wheels) {
    Pad pad;
    auto* slider = pad.root().emplace<Slider>(0, 200, 100, 5);
    slider->setBounds({10, 10, 210, 22});
    slider->notch = 100;
    double seen = -1;
    slider->onChange = [&](double v) { seen = v; };
    pad.down(slider->pointAt(150));
    CHECK_NEAR(seen, 150, 0.6);                   // one unit is about a pixel
    pad.move(slider->pointAt(102));
    CHECK_EQ(seen, 100.0);                        // within 1.5 % of the notch
    pad.move(slider->pointAt(105));
    CHECK_NEAR(seen, 105, 0.6);
    slider->setValue(10);
    CHECK_NEAR(slider->value(), 105, 0.6);        // ignored while dragging
    pad.up(slider->pointAt(105));
    slider->setValue(40);
    pad.wheel({100, 20}, 120);
    CHECK_EQ(seen, 45.0);
    for (int i = 0; i < 4; ++i) pad.wheel({100, 20}, -30);
    CHECK_EQ(seen, 40.0);                         // touchpads send parts of a notch
    pad.doubleClick(slider->pointAt(30));
    CHECK_EQ(seen, 100.0);
    auto* vertical = pad.root().emplace<Slider>(-20, 20, 0, 1, true);
    vertical->setBounds({300, 10, 26, 120});
    vertical->onChange = [&](double v) { seen = v; };
    pad.click({vertical->pointAt(20).x, 12});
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
    list->setBounds({0, 0, 300, 10 * theme::row});
    list->model = &tracks;
    list->modelChanged();
    const auto row = [&](size_t i) { return middle(list->rowBounds(i)); };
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
    CHECK(list->dropIndexAt({50, list->bounds().bottom() - 1}) == std::optional<size_t>(100000));         // scrolled to the end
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
    const Point second = row(1);
    CHECK(!list->dropIndexAt({350, 20}));
    tracks.rows = 0;
    list->modelChanged();
    CHECK_EQ(list->onKey(VK_DOWN, false, false), false);          // so that Down can change the volume
    pad.click(second);
    CHECK(list->selection().empty());
}

TEST(a_pressed_row_that_is_gone_is_forgotten) {
    Pad pad;
    Tracks tracks;
    tracks.rows = 10;
    auto* list = pad.root().emplace<ListView>();
    list->setBounds({0, 0, 300, 10 * theme::row});
    list->model = &tracks;
    list->modelChanged();
    list->setSelection({0, 1, 2, 3, 4, 5, 6, 7, 8, 9});
    std::optional<size_t> activated;
    list->onActivate = [&](size_t row) { activated = row; };
    const Point first = middle(list->rowBounds(0)), last = middle(list->rowBounds(9));
    pad.move(last);
    pad.down(last);                               // in a multi-selection the release decides
    tracks.rows = 3;
    list->modelChanged();
    pad.up(last);
    list->onKey(VK_RETURN, false, false);
    CHECK(!activated || *activated < 3);
    pad.down(first);
    list->setSelection({2});                      // chosen by the program in the meantime
    pad.up(first);
    CHECK(list->selection() == Rows({2}));
}

TEST(list_reorders_by_dragging) {
    Pad pad;
    Tracks tracks;
    tracks.rows = 20;
    auto* list = pad.root().emplace<ListView>();
    list->setBounds({0, 0, 300, 10 * theme::row});
    list->model = &tracks;
    list->reorderable = true;
    list->modelChanged();
    std::vector<std::pair<Rows, size_t>> moves;
    list->onReorder = [&](Rows rows, size_t before) { moves.push_back({std::move(rows), before}); };
    const auto drag = [&](Point from, Point to) { pad.move(from); pad.down(from); pad.move({from.x, from.y + 5}); pad.move(to); pad.up(to); };
    const auto row = [&](size_t i) { return middle(list->rowBounds(i)); };
    const auto above = [&](size_t i) { return Point{50, list->rowBounds(i).y + 3}; };
    drag(row(0), above(4));
    REQUIRE(moves.size() == 1);
    CHECK(moves[0].first == Rows({0}));
    CHECK_EQ(moves[0].second, size_t{4});
    drag(row(3), above(4));           // dropped where it was
    CHECK_EQ(moves.size(), size_t{1});
    list->setSelection({1, 5});
    drag(row(5), above(0));
    REQUIRE(moves.size() == 2);
    CHECK(moves[1].first == Rows({1, 5}));
    CHECK_EQ(moves[1].second, size_t{0});
    pad.down(row(0));
    pad.move(row(2));
    SendMessageW(pad.hwnd(), WM_CAPTURECHANGED, 0, 0);            // Alt+Tab in the middle of a drag
    pad.up(row(2));
    CHECK_EQ(moves.size(), size_t{2});
}

TEST(list_scrolls) {
    Pad pad;
    Tracks tracks;
    auto* list = pad.root().emplace<ListView>();
    list->setBounds({0, 0, 300, 10 * theme::row});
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
    const float bar = list->bounds().right() - 4;
    pad.move({bar, 100});
    pad.down({bar, 100});                         // into the scroll bar: jumps there
    pad.move({bar, 1000});
    pad.up({bar, 1000});
    CHECK_EQ(firstRow(), size_t{100000 - 10});
}

// A button below the list repaints while it glides: that frame is painted in two parts, and its shadow reaches into the list.
TEST(a_gliding_list_stands_still_within_a_frame) {
    struct Rows : ListView::Model {
        std::vector<float> scrolls;               // where the list was, by every row that was painted
        size_t count() const override { return 1000; }
        void paintRow(Painter&, size_t row, Rect r, bool, bool) override { scrolls.push_back(row * theme::row - r.y); }
    } rows;
    struct Counting : Window { int parts = 0; void onPaint(Painter&, Size) override { ++parts; } } window;
    REQUIRE(window.create({.exStyle = WS_EX_TOOLWINDOW, .bounds = {40, 40, 640, 640}, .activates = false}));
    auto* list = window.root().emplace<ListView>();
    list->setBounds({0, 0, 200, 150});
    list->model = &rows;
    list->modelChanged();
    auto* button = window.root().emplace<Widget>();
    button->setBounds({60, 143, 40, 60});
    ShowWindow(window.hwnd(), SW_SHOWNOACTIVATE);
    pump(80);
    const RECT middle = window.toScreen({100, 75, 0, 0});
    SendMessageW(window.hwnd(), WM_MOUSEWHEEL, MAKEWPARAM(0, -120), MAKELPARAM(middle.left, middle.top));
    int moves = 0, inTwoParts = 0, torn = 0;
    float at = 0;
    for (int still = 0; still < 5 && moves < 500;) {
        rows.scrolls.clear();
        window.parts = 0;
        button->invalidate();
        UpdateWindow(window.hwnd());
        REQUIRE(!rows.scrolls.empty());
        const auto [least, most] = std::ranges::minmax(rows.scrolls);
        torn += most - least > 0.01f;
        still = most == at ? still + 1 : 0;
        moves += most != at;
        inTwoParts += window.parts == 2 && most != at;
        at = most;
        Sleep(5);
    }
    std::printf("  %d steps to %.1f, %d of them painted in two parts, %d torn\n", moves, at, inTwoParts, torn);
    CHECK_EQ(torn, 0);
    CHECK(moves >= 5 && inTwoParts >= 5);         // it still glides
    CHECK_NEAR(list->rowBounds(0).y, -at, 0.5);
    CHECK(at >= theme::row);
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
    pad.click(middle(field->clearBounds()));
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

TEST(segments_share_spare_width) {
    Pad pad;
    auto* choice = pad.root().emplace<Segments>(std::vector<std::wstring>{L"One", L"Two", L"Three"});
    choice->setBounds({0, 0, 300, Segments::kHeight});
    CHECK_NEAR(choice->segmentBounds(0).x, 3, 0.01);
    CHECK_NEAR(choice->segmentBounds(2).right(), 297, 0.01);
    int seen = -1;
    choice->onSelect = [&](int i) { seen = i; };
    pad.click({290, 10});
    CHECK_EQ(seen, 2);
    pad.click({10, 10});
    CHECK_EQ(seen, 0);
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

TEST(a_button_repaints_only_when_it_changes) {
    struct Counter : Widget { int paints = 0; void paint(Painter&) override { ++paints; } };
    Pad pad;
    auto* button = pad.root().emplace<PushButton>(L"Open");
    button->setBounds({100, 200, 80, 28});
    auto* beside = pad.root().emplace<Counter>();
    beside->setBounds({184, 200, 20, 28});        // where the shadow of the button would be
    pad.paintNow();
    button->setText(L"Close");
    pad.paintNow();                               // two buffers: the second still needs everything
    const int once = beside->paints;
    button->setVisible(true);                     // it is all of this already
    button->setEnabled(true);
    button->setText(L"Close");
    button->setBounds(button->bounds());
    pad.paintNow();
    CHECK_EQ(beside->paints, once);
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

// ---- the controls of 2.0 -----------------------------------------------------------------------------------------

template <class T> concept TakesKeys = requires(T& t) { t.onKey(VK_LEFT, false); };

TEST(segments_change_on_release_and_leave_the_arrow_keys) {
    Pad pad;
    auto* choice = pad.root().emplace<Segments>(std::vector<std::wstring>{L"Off", L"One", L"All"});
    choice->setBounds({10, 10, choice->preferredWidth(), Segments::kHeight});
    std::vector<int> seen;
    choice->onSelect = [&](int i) { seen.push_back(i); };
    const auto cell = [&](int i) { return middle(choice->segmentBounds(i)); };
    pad.move(cell(2));
    pad.down(cell(2));
    CHECK_EQ(choice->selected(), 0);              // not yet
    pad.up(cell(2));
    CHECK_EQ(choice->selected(), 2);
    pad.click(cell(2));                           // chosen already
    pad.down(cell(0));
    pad.move(cell(1));
    pad.up(cell(1));                              // released on another one
    pad.down(cell(0));
    pad.move({300, 300});
    pad.up({300, 300});
    pad.down(cell(0));
    SendMessageW(pad.hwnd(), WM_CAPTURECHANGED, 0, 0);
    pad.up(cell(0));
    CHECK(seen == std::vector<int>({2}));
    choice->select(1);                            // by the program: silent
    choice->select(7);
    CHECK_EQ(choice->selected(), 1);
    static_assert(!TakesKeys<Segments> && TakesKeys<SearchField>);
    for (const WPARAM key : {VK_LEFT, VK_RIGHT}) SendMessageW(pad.hwnd(), WM_KEYDOWN, key, 0);
    CHECK_EQ(choice->selected(), 1);
    CHECK_EQ(seen.size(), size_t{1});
    CHECK_NEAR(choice->segmentBounds(2).right(), choice->bounds().right() - 3, 0.01);
}

TEST(icon_buttons_take_clicks_around_the_drawing) {
    Pad pad;
    auto* icon = pad.root().emplace<IconButton>(Icon::Folder, 16.0f);
    icon->setBounds(Rect{50, 50, 16, 16});
    int clicks = 0;
    icon->onClick = [&] { ++clicks; };
    pad.click({58, 58});
    pad.click({45, 70});                          // 6 around it
    CHECK_EQ(clicks, 2);
    pad.click({43, 58});
    CHECK_EQ(clicks, 2);
    icon->hitInset = 12;
    pad.click({43, 58});
    CHECK_EQ(clicks, 3);
    icon->setEnabled(false);
    pad.click({58, 58});
    CHECK_EQ(clicks, 3);
    auto* play = pad.root().emplace<PlayButton>();
    play->setBounds({100, 100, PlayButton::kSize, PlayButton::kSize});
    play->onClick = [&] { ++clicks; };
    pad.click({117, 117});
    CHECK_EQ(clicks, 4);
    pad.click({102, 102});                        // the corner outside the circle
    CHECK_EQ(clicks, 4);
}

TEST(caption_buttons_click_and_reach_their_corner) {
    using Button = CaptionButtons::Button;
    Pad pad;
    auto* captions = pad.root().emplace<CaptionButtons>();
    captions->setBounds({200, 20, captions->preferredWidth(), CaptionButtons::kHeight});
    std::vector<Button> clicks;
    captions->onButton = [&](Button b) { clicks.push_back(b); };
    for (const Button b : {Button::Minimize, Button::Maximize, Button::Close}) {
        CHECK_NEAR(captions->buttonBounds(b).w, 36, 0.01);
        CHECK(captions->buttonAt(middle(captions->buttonBounds(b))) == b);
        pad.click(middle(captions->buttonBounds(b)));
    }
    CHECK(clicks == std::vector({Button::Minimize, Button::Maximize, Button::Close}));
    pad.down(middle(captions->buttonBounds(Button::Close)));
    pad.move({100, 200});
    pad.up({100, 200});                           // thought better of it
    pad.down(middle(captions->buttonBounds(Button::Minimize)));
    pad.up(middle(captions->buttonBounds(Button::Close)));
    CHECK_EQ(clicks.size(), size_t{3});

    captions->maximizeHover(true);                // what Windows reports about a part of the frame
    captions->maximizePress(true);
    captions->maximizePress(false);
    CHECK(clicks.size() == 4 && clicks.back() == Button::Maximize);
    captions->maximizePress(true);
    captions->maximizeHover(false);
    captions->maximizePress(false);
    CHECK_EQ(clicks.size(), size_t{4});

    const Rect close = captions->buttonBounds(Button::Close);
    captions->setBounds({200, 0, 200, 48});       // into the corner of a maximised window
    CHECK(captions->buttonAt({399, 0}) == Button::Close);
    CHECK_NEAR(captions->buttonBounds(Button::Close).x, close.x, 0.01);
    CHECK_NEAR(captions->buttonBounds(Button::Close).y, close.y, 0.01);
    auto* two = pad.root().emplace<CaptionButtons>(false);
    two->setBounds({0, 200, two->preferredWidth(), CaptionButtons::kHeight});
    CHECK(two->buttonAt({40, 210}) == Button::Close);
    CHECK_EQ(two->buttonBounds(Button::Maximize).w, 0.0f);
}

// ---- the font ----------------------------------------------------------------------------------------------------

struct Run { std::wstring family; int weight = 0; UINT32 missing = 0; bool fromFile = false; };

// Writes down with which fonts a text would be drawn.
struct RunReader : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDWriteTextRenderer> {
    std::vector<Run> runs;
    int signs = 0;                                // how often "..." stands for the rest
    STDMETHOD(IsPixelSnappingDisabled)(void*, BOOL* off) override { *off = FALSE; return S_OK; }
    STDMETHOD(GetCurrentTransform)(void*, DWRITE_MATRIX* m) override { *m = {1, 0, 0, 1, 0, 0}; return S_OK; }
    STDMETHOD(GetPixelsPerDip)(void*, FLOAT* v) override { *v = 1; return S_OK; }
    STDMETHOD(DrawGlyphRun)(void*, FLOAT, FLOAT, DWRITE_MEASURING_MODE, const DWRITE_GLYPH_RUN* glyphs, const DWRITE_GLYPH_RUN_DESCRIPTION*, IUnknown*) override {
        Run run;
        ComPtr<IDWriteFontFace3> face;
        ComPtr<IDWriteLocalizedStrings> names;
        if (SUCCEEDED(glyphs->fontFace->QueryInterface(IID_PPV_ARGS(&face))) && SUCCEEDED(face->GetFamilyNames(&names))) {
            wchar_t name[100] = L"";
            names->GetString(0, name, ARRAYSIZE(name));
            run.family = name;
            run.weight = face->GetWeight();
        }
        UINT32 count = 1;
        ComPtr<IDWriteFontFile> file;
        ComPtr<IDWriteFontFileLoader> loader;
        ComPtr<IDWriteLocalFontFileLoader> local;
        if (SUCCEEDED(glyphs->fontFace->GetFiles(&count, &file)) && file && SUCCEEDED(file->GetLoader(&loader))) run.fromFile = SUCCEEDED(loader.As(&local));
        for (UINT32 i = 0; i < glyphs->glyphCount; ++i) run.missing += glyphs->glyphIndices[i] == 0;
        runs.push_back(std::move(run));
        return S_OK;
    }
    STDMETHOD(DrawUnderline)(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*, IUnknown*) override { return S_OK; }
    STDMETHOD(DrawStrikethrough)(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*, IUnknown*) override { return S_OK; }
    STDMETHOD(DrawInlineObject)(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL, IUnknown*) override { ++signs; return S_OK; }
};

std::vector<Run> runsOf(std::wstring_view text, TextStyle style) {
    const auto reader = Microsoft::WRL::Make<RunReader>();
    if (const auto layout = textLayout(text, style, false, {1000, 100}, Align::Left)) layout->Draw(nullptr, reader.Get(), 0, 0);
    return reader->runs;
}

TEST(inter_is_built_in) {
    initGraphics();
    const std::pair<TextStyle, int> styles[] = {{TextStyle::Body, 400}, {TextStyle::Medium, 500}, {TextStyle::BodyStrong, 600}, {TextStyle::Time, 500}};
    for (const auto& [style, weight] : styles) {
        const std::vector<Run> runs = runsOf(L"Evening at the lake", style);
        REQUIRE(runs.size() == 1);
        CHECK(runs[0].family == L"Inter");
        CHECK_EQ(runs[0].weight, weight);
        CHECK_EQ(runs[0].fromFile, false);
        CHECK_EQ(runs[0].missing, 0u);
    }
}

TEST(text_falls_back_without_inter) {
    initGraphics();
    useSystemFontOnly(true);
    const std::vector<Run> runs = runsOf(L"Evening at the lake", TextStyle::BodyStrong);
    const float width = measureText(L"Evening at the lake", TextStyle::Body);
    useSystemFontOnly(false);
    REQUIRE(runs.size() == 1);
    CHECK(runs[0].family.starts_with(L"Segoe UI"));
    CHECK(runs[0].fromFile);
    CHECK(width > 60 && width < 200);
    REQUIRE(!runsOf(L"Evening", TextStyle::Body).empty());
    CHECK(runsOf(L"Evening", TextStyle::Body)[0].family == L"Inter");             // and back
}

TEST(a_long_line_ends_in_dots) {
    initGraphics();
    constexpr wchar_t name[] = L"Evening at the lake, second part.mkv";
    for (const TextStyle style : {TextStyle::Medium, TextStyle::TimeSmall}) {
        const float whole = std::ceil(measureText(name, style));
        for (const float width : {whole, whole - 2, 60.0f, 300.0f}) {
            const auto reader = Microsoft::WRL::Make<RunReader>();
            const auto layout = textLayout(name, style, false, {width, 20}, Align::Left);
            REQUIRE(layout != nullptr);
            layout->Draw(nullptr, reader.Get(), 0, 0);
            DWRITE_TEXT_METRICS m{};
            layout->GetMetrics(&m);
            CHECK_EQ(reader->signs, width < whole ? 1 : 0);
            CHECK(m.width <= width);
        }
    }
}

TEST(wrapped_lines_keep_their_distance) {
    initGraphics();
    const auto layout = textLayout(L"One\nTwo\nThree", TextStyle::Body, true, {200, 200}, Align::Left);
    REQUIRE(layout != nullptr);
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    CHECK_EQ(m.lineCount, 3u);
    CHECK_NEAR(m.height, 3 * 12 * 1.35, 0.3);     // as in the design
}

TEST(digits_have_one_width) {
    initGraphics();
    for (const TextStyle style : {TextStyle::Time, TextStyle::TimeSmall}) {
        const float width = measureText(L"0000", style);
        for (wchar_t digit = L'1'; digit <= L'9'; ++digit) CHECK_NEAR(measureText(std::wstring(4, digit), style), width, 0.01);
    }
    CHECK(measureText(L"1111", TextStyle::Body) < measureText(L"0000", TextStyle::Body) - 1);         // the feature does it, not the font
}

TEST(other_scripts_are_drawn) {
    initGraphics();
    const std::pair<const char*, const wchar_t*> names[] = {
        {"Russian", L"\u0441\u0435\u0432\u0435\u0440"}, {"Arabic", L"\u0645\u0631\u062d\u0628\u0627"}, {"Hebrew", L"\u05e9\u05dc\u05d5\u05dd"},
        {"Japanese", L"\u6771\u4eac\u306e\u591c"}, {"Korean", L"\uc11c\uc6b8"}, {"Thai", L"\u0e01\u0e23\u0e38\u0e07"}, {"Hindi", L"\u0928\u092e\u0938"},
        {"signs", L"\u2212 \u2026 \u2013"}};
    for (const auto& [name, text] : names) {
        const std::vector<Run> runs = runsOf(text, TextStyle::Medium);
        UINT32 missing = 0;
        for (const Run& run : runs) missing += run.missing;
        if (runs.empty() || missing) atom::test::fail(__FILE__, __LINE__, std::string("cannot write ") + name);
    }
}

// ---- drawing -----------------------------------------------------------------------------------------------------

// Draws into memory, without a window. Transparent at first.
Picture drawn(Size size, float scale, const std::function<void(Painter&)>& paint) {
    Picture picture{static_cast<int>(std::lround(size.w * scale)), static_cast<int>(std::lround(size.h * scale)), {}};
    ID2D1DeviceContext* context = devices()->context.Get();
    const D2D1_SIZE_U px{static_cast<UINT32>(picture.w), static_cast<UINT32>(picture.h)};
    const D2D1_PIXEL_FORMAT format{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};
    ComPtr<ID2D1Bitmap1> target, copy;
    context->CreateBitmap(px, nullptr, 0, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, format), &target);
    context->CreateBitmap(px, nullptr, 0, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, format), &copy);
    if (!target || !copy) return picture;
    context->SetTarget(target.Get());
    context->SetDpi(96 * scale, 96 * scale);
    context->BeginDraw();
    context->Clear();
    Canvas canvas(*devices(), scale, {0, 0, size.w, size.h});
    paint(canvas);
    context->EndDraw();
    context->SetTarget(nullptr);
    copy->CopyFromBitmap(nullptr, target.Get(), nullptr);
    D2D1_MAPPED_RECT rows{};
    if (FAILED(copy->Map(D2D1_MAP_OPTIONS_READ, &rows))) return picture;
    for (int y = 0; y < picture.h; ++y) {
        const auto* row = reinterpret_cast<const uint32_t*>(rows.bits + static_cast<size_t>(y) * rows.pitch);
        picture.pixels.insert(picture.pixels.end(), row, row + picture.w);
    }
    copy->Unmap();
    return picture;
}

unsigned alphaAt(const Picture& p, int x, int y) { return p.pixels[static_cast<size_t>(y) * p.w + x] >> 24; }

TEST(every_icon_draws_at_every_size) {
    initGraphics();
    constexpr int kAcross = 8;
    for (const float scale : {1.0f, 1.5f, 2.0f, 3.0f}) {
        for (int size = 8; size <= 40; ++size) {
            const float cell = size + 8.0f;
            const Picture sheet = drawn({kAcross * cell, std::ceil(static_cast<float>(kIconCount) / kAcross) * cell}, scale, [&](Painter& p) {
                for (int i = 0; i < kIconCount; ++i)
                    p.icon(static_cast<Icon>(i), {i % kAcross * cell + 4, i / kAcross * cell + 4, static_cast<float>(size), static_cast<float>(size)}, rgb(0xFFFFFF));
            });
            REQUIRE(!sheet.pixels.empty());
            for (int i = 0; i < kIconCount; ++i) {
                // Its ink in whole pixels, its brightest pixel, and where it ends.
                int left = 1 << 20, top = left, right = -1, bottom = -1;
                double ink = 0;
                unsigned brightest = 0;
                const int x0 = static_cast<int>(i % kAcross * cell * scale), y0 = static_cast<int>(i / kAcross * cell * scale), n = static_cast<int>(cell * scale);
                for (int y = y0; y < y0 + n; ++y) {
                    for (int x = x0; x < x0 + n; ++x) {
                        const unsigned a = alphaAt(sheet, x, y);
                        ink += a / 255.0;
                        brightest = std::max(brightest, a);
                        if (a < 40) continue;
                        left = std::min(left, x - x0), right = std::max(right, x - x0), top = std::min(top, y - y0), bottom = std::max(bottom, y - y0);
                    }
                }
                const float from = 4 * scale - 1.5f, to = (4 + size) * scale + 0.5f;
                if (ink < 0.4 * size * scale || brightest < 150 || left < from || top < from || right > to || bottom > to)
                    atom::test::fail(__FILE__, __LINE__, "icon " + std::to_string(i) + " at " + std::to_string(size) + " x " + std::to_string(scale) + ": " + std::to_string(ink) +
                                     " px, brightest " + std::to_string(brightest) + ", from " + std::to_string(left) + "," + std::to_string(top) + " to " + std::to_string(right) + "," + std::to_string(bottom));
            }
        }
    }
}

// How light a colour is, and the contrast of two, as the rules for accessible web pages define them.
double lightness(Color c) {
    const auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * linear(c.r) + 0.7152 * linear(c.g) + 0.0722 * linear(c.b);
}
double contrast(Color a, Color b) {
    const double x = lightness(a), y = lightness(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}
Color over(Color top, Color ground) {
    const auto mix = [&](float t, float g) { return t * top.a + g * (1 - top.a); };
    return {mix(top.r, ground.r), mix(top.g, ground.g), mix(top.b, ground.b), 1};
}

TEST(words_have_contrast) {
    initGraphics();
    using namespace theme;
    constexpr double kWords = 4.5, kIcons = 3;
    constexpr Color solidGlass = rgb(0x26272B);                                   // glass::solid
    struct Pair { const char* name; Color ink, ground; double least; };
    std::vector<Pair> pairs = {
        {"text on accent", onAccent, accent, kWords}, {"text on accent, hovered", onAccent, accentHover, kWords}, {"text on accent, pressed", onAccent, accentDown, kWords},
        {"count", countPillText, countPill, kWords}, {"letter of a grip", onLoop, loop, kWords}, {"tooltip", theme::text, solidGlass, kWords},
        {"close, hovered", onAccent, over(closeHover, sheetTop), kIcons}, {"error in a row", danger, over(tileDanger, sheet), kIcons},
        {"picture tile", accentText, over(tileVideo, sheet), kIcons}, {"sound tile", music, over(tileMusic, sheet), kIcons}, {"folder tile", glyph, over(tileFolder, sheet), kIcons},
    };
    const std::pair<const char*, Color> grounds[] = {{"sheet", sheet}, {"toolbar", sheetTop}, {"footer", sheetBottom}, {"solid glass", solidGlass}};
    for (const auto& [name, ground] : grounds) {
        for (const Color ink : {theme::text, textSecondary, textQuiet, accentText, loop, danger}) pairs.push_back({name, ink, ground, kWords});
        pairs.push_back({"hint in a field", fieldHint, over(field, ground), kWords});
        pairs.push_back({"button", theme::text, over(button, ground), kWords});
        pairs.push_back({"button, hovered", theme::text, over(controlHover, ground), kWords});
        pairs.push_back({"blue pill", accentPillText, over(accentPill, ground), kWords});
        pairs.push_back({"yellow pill", loop, over(loopPill, ground), kWords});
        pairs.push_back({"chosen segment", theme::text, segmentOn, kWords});
        pairs.push_back({"other segments", theme::text, over(segments, ground), kWords});
        for (const Color body : {rowOn, rowBoth, rowHover, rowOnInactive})
            for (const Color ink : {theme::text, textSecondary}) pairs.push_back({"row", ink, over(body, ground), kWords});
        for (const Color ink : {accentBar, knob, volumeFill}) pairs.push_back({"bar", ink, over(track, ground), kIcons});
    }
    for (const Pair& pair : pairs)
        if (contrast(pair.ink, pair.ground) < pair.least)
            atom::test::fail(__FILE__, __LINE__, std::string(pair.name) + ": " + std::to_string(contrast(pair.ink, pair.ground)));

    // In the sidebar every word stands on its own piece of the glow, in every height of the window.
    for (const float height : {320.0f, 498.0f, 760.0f, 1400.0f}) {
        const Rect pane{margin, margin, sidebarWide, height - 2 * margin};
        const Picture ground = drawn({200, height}, 1, [&](Painter& p) {
            p.fill({0, 0, 200, height}, window);
            drawGlows(p, {1000, height});
            p.gradient(pane, sheetRadius, sidebarTop, sidebarBottom);
        });
        REQUIRE(!ground.pixels.empty());
        struct Word { const char* name; Rect at; Color ink; double least; bool onCard = false; };
        const float lower = height - 128;
        const Word words[] = {{"Atom Player", {51, 15, 90, 26}, theme::text, kWords}, {"caption", {21, 91, 80, 15}, sidebarCaption, kWords},
                              {"Videos", {45, 110, 70, 28}, sidebarText, kWords}, {"its icon", {21, 116, 16, 16}, sidebarIcon, kIcons},
                              {"Downloads", {45, 166, 80, 28}, sidebarText, kWords}, {"its icon", {21, 172, 16, 16}, sidebarIcon, kIcons},
                              {"name on the card", {23, lower + 90, 110, 16}, theme::text, kWords, true}, {"enlarge", {139, lower + 90, 14, 14}, textQuiet, kIcons, true}};
        for (const Word& word : words) {
            double worst = 99;
            for (int y = static_cast<int>(word.at.y); y < static_cast<int>(word.at.bottom()); ++y) {
                for (int x = static_cast<int>(word.at.x); x < static_cast<int>(word.at.right()); ++x) {
                    const Color behind = rgb(ground.at(x, y));
                    worst = std::min(worst, contrast(word.ink, word.onCard ? over(theme::card, behind) : behind));
                }
            }
            if (worst < word.least) atom::test::fail(__FILE__, __LINE__, std::string(word.name) + " in the sidebar at height " + std::to_string(height) + ": " + std::to_string(worst));
        }
    }
}

TEST(a_hole_is_transparent) {
    initGraphics();
    for (const float scale : {1.0f, 1.5f, 2.0f}) {
        const Picture p = drawn({80, 60}, scale, [](Painter& painter) {
            painter.fill({0, 0, 80, 60}, rgb(0x305070));
            punchHole(painter, {10, 10, 40, 30}, 8);
            painter.fill({60, 0, 20, 60}, rgb(0xFFFFFF, 0.5f));                   // drawing goes on as before
        });
        REQUIRE(!p.pixels.empty());
        const auto alpha = [&](float x, float y) { return alphaAt(p, static_cast<int>(x * scale), static_cast<int>(y * scale)); };
        CHECK_EQ(alpha(30, 25), 0u);
        CHECK_EQ(alpha(10.5f, 25), 0u);           // up to the edge
        CHECK_EQ(alpha(9, 25), 255u);
        CHECK_EQ(alpha(50.7f, 25), 255u);
        CHECK_EQ(alpha(10.2f, 10.2f), 255u);      // the corner is round
        CHECK_EQ(alpha(70, 25), 255u);
        bool smooth = false;
        for (float x = 10; x < 18; x += 1 / scale) smooth |= alpha(x, 10.2f) > 0 && alpha(x, 10.2f) < 255;
        CHECK(smooth);
    }
}

TEST(the_row_that_plays_is_lit_like_a_selected_one) {
    initGraphics();
    struct Films : ListView::Model {
        size_t count() const override { return 5; }
        bool current(size_t row) const override { return row == 1 || row == 2; }
        void paintRow(Painter&, size_t, Rect, bool, bool) override {}
    } films;
    ListView list;
    list.model = &films;
    list.setBounds({0, 0, 200, 5 * theme::row});
    list.modelChanged();
    list.setSelection({2, 3});
    const auto over = [](Color c, Color ground) {
        const auto mix = [&](float a, float b) { return static_cast<int>(std::lround((a * c.a + b * (1 - c.a)) * 255)); };
        return std::array{mix(c.b, ground.b), mix(c.g, ground.g), mix(c.r, ground.r)};
    };
    for (const bool active : {true, false}) {
        list.windowActive = active;
        const Picture p = drawn({200, 5 * theme::row}, 1, [&](Painter& painter) { list.paint(painter); });
        REQUIRE(!p.pixels.empty());
        const auto shows = [&](float x, float y, Color c) {
            const uint32_t px = p.pixels[static_cast<size_t>(y) * p.w + static_cast<size_t>(x)];
            const auto wanted = over(c, theme::sheet);
            for (int i = 0; i < 3; ++i) if (std::abs(static_cast<int>(px >> 8 * i & 255) - wanted[i]) > 1) return false;
            return true;
        };
        const auto body = [&](size_t row) { return middle(list.rowBounds(row)); };
        const Color one = active ? theme::rowOn : theme::rowOnInactive, both = active ? theme::rowBoth : theme::rowOnInactive;
        CHECK(shows(body(0).x, body(0).y, {0, 0, 0, 0}));
        CHECK(shows(body(1).x, body(1).y, one));              // plays
        CHECK(shows(body(2).x, body(2).y, both));             // plays and is selected
        CHECK(shows(body(3).x, body(3).y, one));              // is selected
        if (active) CHECK(shows(body(2).x, list.rowBounds(2).y, theme::rowBothEdge));
    }
}

TEST(a_progress_bar_is_six_high) {
    initGraphics();
    for (const float scale : {1.0f, 1.5f, 2.0f}) {
        ProgressBar bar;
        bar.setBounds({0, 0, 60, 8});             // the installer leaves it a little more room
        bar.setValue(0.5);
        const Picture p = drawn({60, 8}, scale, [&](Painter& painter) { bar.paint(painter); });
        REQUIRE(!p.pixels.empty());
        for (const float at : {15.0f, 45.0f}) {   // blue, then empty
            double high = 0;
            const int x = static_cast<int>(at * scale);
            for (int y = 0; y < p.h; ++y) high += static_cast<double>(alphaAt(p, x, y)) / alphaAt(p, x, p.h / 2);
            CHECK_NEAR(high, 6 * scale, 0.1);
        }
    }
}

TEST(a_shadow_leaves_nothing_behind) {
    struct Bare : Window { void onPaint(Painter& p, Size s) override { p.fill({0, 0, s.w, s.h}, theme::sheet); } };
    struct Beside : Widget { void paint(Painter& p) override { p.fill(bounds_.inset(4, 4), theme::text); } };
    const auto make = [](Bare& window) {
        window.create({.exStyle = WS_EX_TOOLWINDOW, .bounds = {40, 40, 240, 180}, .activates = false});
        auto* button = window.root().emplace<PushButton>(L"Open");
        button->isDefault = true;
        button->setBounds({40, 30, 80, 28});
        window.root().emplace<Beside>()->setBounds({124, 34, 40, 20});            // stands in the shadow
        ShowWindow(window.hwnd(), SW_SHOWNOACTIVATE);
        pump(60);
        return button;
    };
    const auto look = [](Bare& window) { pump(60); return capture(window.hwnd()).pixels; };
    Bare window, fresh;
    PushButton* button = make(window);
    const auto whole = look(window);
    CHECK(whole != std::vector<uint32_t>(whole.size(), whole[0]));
    struct Clock : Widget {} *clock = window.root().emplace<Clock>();
    clock->setBounds({122, 40, 10, 10});
    window.invalidate();
    pump(60);
    for (int i = 0; i < 4; ++i) {                 // only something beside the button changes: the shadow there stays whole
        clock->invalidate();
        pump(30);
    }
    CHECK(look(window) == whole);

    make(fresh)->setVisible(false);
    const auto without = look(fresh);
    CHECK(without != whole);
    button->setVisible(false);
    CHECK(look(window) == without);
    fresh.invalidate();                           // painted anew from nothing
    CHECK(look(fresh) == without);
    button->setVisible(true);
    CHECK(look(window) == whole);
    button->setBounds({60, 110, 80, 28});         // away and back
    pump(60);
    button->setBounds({40, 30, 80, 28});
    CHECK(look(window) == whole);
    button->setEnabled(false);                    // grey, without a shadow
    pump(60);
    button->setEnabled(true);
    CHECK(look(window) == whole);
}

TEST(what_hides_a_button_hides_its_shadow) {
    struct Bare : Window { void onPaint(Painter& p, Size s) override { p.fill({0, 0, s.w, s.h}, theme::sheet); } };
    const auto look = [](Bare& window) { pump(60); return capture(window.hwnd()).pixels; };
    Bare window;
    window.create({.exStyle = WS_EX_TOOLWINDOW, .bounds = {40, 40, 240, 180}, .activates = false});
    Widget* group = window.root().emplace<Widget>();
    group->setBounds({40, 30, 80, 28});           // no larger than the button in it
    ShowWindow(window.hwnd(), SW_SHOWNOACTIVATE);
    const auto empty = look(window);
    const auto add = [&] {
        auto* button = group->emplace<PushButton>(L"Open");
        button->isDefault = true;
        button->setBounds(group->bounds());
        return button;
    };
    Widget* button = add();
    const auto whole = look(window);
    REQUIRE(whole != empty);
    for (Widget* hidden : {button, group}) {
        hidden->setVisible(false);
        CHECK(look(window) == empty);
        hidden->setVisible(true);
        CHECK(look(window) == whole);
    }
    group->removeAllChildren();
    CHECK(look(window) == empty);
}

int runChecks(const std::string& filter) {
    char program[] = "ui_gallery";
    std::string name = filter;
    char* args[] = {program, name.data()};
    return atom::test::run(filter.empty() ? 1 : 2, args);
}
