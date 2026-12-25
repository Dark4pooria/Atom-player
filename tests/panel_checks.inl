// Behaviour of the effects panels, part of app_preview.cpp: real window messages on panels that are never shown.
// The panels are asked where their parts are; no place is written down here.
#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>
#include "app/about_panel.h"
#include "app/effects_pages.h"
#include "app/notice_panel.h"

namespace {

struct Children : ui::Widget {                    // the widget tree as it is
    static const auto& of(const ui::Widget& w) { return w.*&Children::children_; }
};

// Every visible widget of this kind below `w`, in the order in which the page made them.
template <class T> void collect(const ui::Widget& w, std::vector<T*>& found) {
    for (const auto& child : Children::of(w)) {
        if (!child->visible()) continue;
        if (auto* wanted = dynamic_cast<T*>(child.get())) found.push_back(wanted);
        collect(*child, found);
    }
}
template <class T> std::vector<T*> all(const ui::Widget& w) {
    std::vector<T*> found;
    collect(w, found);
    return found;
}
template <class T> T* named(const ui::Widget& w, const std::wstring& text, size_t skip = 0) {     // null: not on show
    for (T* each : all<T>(w)) if (each->text == text && !skip--) return each;
    return nullptr;
}
ui::Point middle(ui::Rect r) { return {r.x + r.w / 2, r.y + r.h / 2}; }

// A pretend App of their own and nothing of the playlist view, so that either can change without the other.
struct Panels : ui::Window, CommandHost {
    App app;
    VideoEffectsPanel video{app, *this};
    AudioEffectsPanel audio{app, *this};
    AboutPanel about;
    NoticePanel notice;
    int changes = 0;

    Panels() {
        create({.title = L"panel checks", .bounds = {80, 80, 80 + 960, 80 + 532}});
        video.createFor(hwnd());
        audio.createFor(hwnd());
        about.createFor(hwnd(), [](Cmd) {});
        notice.createFor(hwnd());
        listener_ = app.subscribe([this](uint32_t news) {
            video.refresh(news);
            audio.refresh(news);
            ++changes;
        });
        app.start(nullptr, hwnd(), WM_APP, WM_APP + 1, L"");
        app.openPaths({L"C:\\a one.mkv"}, App::Open::Append);
        app.playIndex(0);
    }
    ~Panels() override { app.unsubscribe(listener_); }

    void send(ui::Panel& panel, UINT msg, ui::Point at, WPARAM keys = 0) {
        const float s = panel.scale();
        SendMessageW(panel.hwnd(), msg, keys, MAKELPARAM(std::lround(at.x * s), std::lround(at.y * s)));
    }
    void clickIn(ui::Panel& panel, ui::Point at) {
        send(panel, WM_MOUSEMOVE, at);
        send(panel, WM_LBUTTONDOWN, at, MK_LBUTTON);
        send(panel, WM_LBUTTONUP, at);
    }
    void page(int i) { clickIn(video, middle(all<ui::Segments>(video.root()).at(0)->segmentBounds(i))); }
    ui::Slider& slider(const std::wstring& name) {                                      // of a line of the video panel
        for (ValueSlider* line : all<ValueSlider>(video.root()))
            if (named<ui::Label>(*line, name)) return *all<ui::Slider>(*line).at(0);
        throw std::runtime_error("no such slider");
    }
    // The buttons of a group have no widget of their own, but a tooltip each.
    void press(ui::Panel& panel, const std::wstring& tooltip) {
        for (const ui::ButtonGroup* group : all<ui::ButtonGroup>(panel.root())) {
            const ui::Rect b = group->bounds();
            for (float x = b.x + 8; x < b.right(); x += 8)
                if (group->tooltipAt({x, b.y + b.h / 2}) == tooltip) return clickIn(panel, {x, b.y + b.h / 2});
        }
        throw std::runtime_error("no such button");
    }
    void reset(ui::Panel& panel, size_t which = 0) { clickIn(panel, middle(named<ui::PushButton>(panel.root(), L"Reset", which)->bounds())); }

    HWND dialogOwner() override { return hwnd(); }
    void toggleFullscreen() override {}
    void toggleLibrary() override {}
    void focusSearch() override {}
    void escape() override {}
    void toggleVideoEffects() override { video.toggle(); }
    void toggleAudioEffects() override { audio.toggle(); }
    void showAbout() override {}
    void quit() override {}

private:
    int listener_ = 0;
};

TEST(picture_sliders_apply_while_dragging) {
    Panels p;
    const ui::Slider &brightness = p.slider(L"Brightness"), &contrast = p.slider(L"Contrast");
    p.send(p.video, WM_MOUSEMOVE, brightness.pointAt(0));
    p.send(p.video, WM_LBUTTONDOWN, brightness.pointAt(0), MK_LBUTTON);
    const int before = p.changes;
    p.send(p.video, WM_MOUSEMOVE, brightness.pointAt(30), MK_LBUTTON);
    CHECK_NEAR(p.app.effects().picture.brightness, 30, 1);
    p.send(p.video, WM_MOUSEMOVE, brightness.pointAt(60), MK_LBUTTON);
    CHECK_NEAR(p.app.effects().picture.brightness, 60, 1);
    CHECK_EQ(p.changes - before, 2);                                                // one change each, no echo
    p.app.resetPicture();                                                           // done elsewhere during the drag
    p.send(p.video, WM_LBUTTONUP, brightness.pointAt(60));
    CHECK_EQ(p.app.effects().picture.contrast, 0);
    p.clickIn(p.video, contrast.pointAt(15));
    CHECK_NEAR(p.app.effects().picture.contrast, 15, 1);
    p.reset(p.video);
    CHECK(p.app.effects().picture == PictureSettings{});
}

TEST(slow_scrolling_moves_a_picture_slider) {
    Panels p;
    const auto scroll = [&](int delta) {
        const ui::Point on = p.slider(L"Brightness").pointAt(20);
        POINT at{std::lround(on.x * p.video.scale()), std::lround(on.y * p.video.scale())};
        ClientToScreen(p.video.hwnd(), &at);
        SendMessageW(p.video.hwnd(), WM_MOUSEWHEEL, MAKEWPARAM(0, delta), MAKELPARAM(at.x, at.y));
    };
    for (int i = 0; i < 10; ++i) scroll(12);
    CHECK_EQ(p.app.effects().picture.brightness, 1);
    for (int i = 0; i < 20; ++i) scroll(-12);
    CHECK_EQ(p.app.effects().picture.brightness, -1);
}

TEST(double_click_returns_to_normal) {
    Panels p;
    VideoEffects fx;
    fx.picture.hue = 60;
    p.app.setEffects(fx);
    const ui::Point hue = p.slider(L"Hue").pointAt(-60);
    p.clickIn(p.video, hue);
    CHECK_NEAR(p.app.effects().picture.hue, -60, 1);
    p.send(p.video, WM_LBUTTONDBLCLK, hue, MK_LBUTTON);
    p.send(p.video, WM_LBUTTONUP, hue);
    CHECK_EQ(p.app.effects().picture.hue, 0);
}

TEST(rotate_mirror_crop_and_reset) {
    Panels p;
    p.page(1);
    p.press(p.video, L"Rotate left");
    CHECK_EQ(p.app.effects().rotation, 270);
    p.press(p.video, L"Rotate right");
    p.press(p.video, L"Rotate right");
    CHECK_EQ(p.app.effects().rotation, 90);
    p.press(p.video, L"Turn upside down");
    CHECK_EQ(p.app.effects().rotation, 270);
    p.press(p.video, L"Mirror horizontally");
    p.press(p.video, L"Mirror vertically");
    CHECK(p.app.effects().mirrorH && p.app.effects().mirrorV);
    p.press(p.video, L"Mirror horizontally");
    CHECK(!p.app.effects().mirrorH);
    p.clickIn(p.video, p.slider(L"Crop left").pointAt(20));
    CHECK_NEAR(p.app.effects().crop.left, 0.20, 0.011);
    p.clickIn(p.video, p.slider(L"Crop bottom").pointAt(45));
    CHECK_NEAR(p.app.effects().crop.bottom, 0.45, 0.001);
    p.reset(p.video);
    CHECK_EQ(p.app.effects().rotation, 0);
    CHECK(!p.app.effects().mirrorV);
    CHECK(p.app.effects().crop == CropSettings{});
    p.app.stop();
    p.press(p.video, L"Rotate left");                                               // disabled without a video
    CHECK_EQ(p.app.effects().rotation, 0);
}

TEST(subtitle_timing_and_size) {
    Panels p;
    p.page(2);
    for (int i = 0; i < 3; ++i) p.press(p.video, L"50 ms later");
    p.press(p.video, L"50 ms earlier");
    CHECK_NEAR(p.app.effects().subtitleDelay, 0.1, 1e-9);
    p.clickIn(p.video, p.slider(L"Size").pointAt(150));
    CHECK_NEAR(p.app.effects().subtitleScale, 1.5, 0.011);
    p.reset(p.video);
    CHECK_EQ(p.app.effects().subtitleDelay, 0.0);
    CHECK_EQ(p.app.effects().subtitleScale, 1.0);
}

TEST(dropdowns_choose_and_follow) {
    Panels p;
    const auto choose = [&](ui::Panel& panel, std::vector<WPARAM> keys) {
        for (const WPARAM vk : keys) PostMessageW(panel.hwnd(), WM_KEYDOWN, vk, 0);
        p.clickIn(panel, middle(all<ui::Dropdown>(panel.root()).at(0)->bounds()));
    };
    p.page(1);
    choose(p.video, {VK_END, VK_RETURN});
    CHECK_EQ(p.app.effects().aspect, std::string("1:1"));
    p.page(2);
    choose(p.video, {VK_HOME, VK_RETURN});                                          // Off
    const auto shown = [&] { for (const Track& t : p.app.player().tracks) if (t.type == TrackType::Subtitle && t.selected) return t.id; return 0; };
    CHECK_EQ(shown(), 0);
    choose(p.video, {VK_END, VK_RETURN});
    CHECK_EQ(shown(), 2);
    p.clickIn(p.audio, middle(named<ui::Checkbox>(p.audio.root(), L"Enable")->bounds()));
    choose(p.audio, {VK_END, VK_RETURN});
    CHECK(p.app.audio().bandsDb == eqPresets().back().bandsDb);
}

// The parts of the audio page by their order: volume, preamp, bands.
struct AudioParts {
    std::vector<ui::Slider*> sliders;
    template <class P> explicit AudioParts(P& p) : sliders(all<ui::Slider>(p.audio.root())) {}
    ui::Slider& volume() { return *sliders.at(0); }
    ui::Slider& preamp() { return *sliders.at(1); }
    ui::Slider& band(int i) { return *sliders.at(2 + i); }
};

TEST(boost_and_equalizer) {
    Panels p;
    AudioParts parts(p);
    p.clickIn(p.audio, parts.volume().pointAt(200));
    CHECK_EQ(p.app.audio().volume, 200);
    p.clickIn(p.audio, parts.volume().pointAt(101));
    CHECK_EQ(p.app.audio().volume, 100);                                            // the mark holds the knob
    p.clickIn(p.audio, parts.volume().pointAt(180));
    p.reset(p.audio);
    CHECK_EQ(p.app.audio().volume, 100);
    const ui::Point band = parts.band(0).pointAt(12);
    p.clickIn(p.audio, band);
    CHECK_EQ(p.app.audio().bandsDb[0], 0.0);                                        // off until enabled
    p.clickIn(p.audio, middle(named<ui::Checkbox>(p.audio.root(), L"Enable")->bounds()));
    CHECK(p.app.audio().eqEnabled);
    const int before = p.changes;
    p.send(p.audio, WM_LBUTTONDOWN, band, MK_LBUTTON);
    CHECK_EQ(parts.band(0).tooltipAt(band), std::wstring(L"+12 dB"));               // the bubble while dragging
    p.send(p.audio, WM_LBUTTONUP, band);
    CHECK_NEAR(p.app.audio().bandsDb[0], 12, 0.2);
    CHECK_EQ(p.changes - before, 1);
    p.app.setVolume(150);
    p.reset(p.audio, 1);
    CHECK_EQ(p.app.audio().bandsDb[0], 0.0);
    CHECK(p.app.audio().eqEnabled);                                                 // Reset flattens, it does not switch off
    CHECK_EQ(p.app.audio().volume, 150);                                            // and leaves the other half alone
}

TEST(the_audio_page_has_everything) {
    Panels p;
    AudioParts parts(p);
    const ui::Widget& page = p.audio.root();
    const auto shows = [&](const std::wstring& text) { return named<ui::Label>(page, text) != nullptr; };
    const auto explains = [&] { for (const ui::Label* l : all<ui::Label>(page)) if (l->text.find(L"limiter") != std::wstring::npos) return true; return false; };
    for (const wchar_t* text : {L"Boost", L"100 %", L"Equalizer", L"Preamp", L"+20 dB", L"0 dB", L"\u221220 dB"}) CHECK(shows(text));
    CHECK(!explains());
    p.app.setVolume(105);
    CHECK(shows(L"105 %") && explains());
    p.app.toggleMute();
    CHECK(shows(L"Muted") && !shows(L"105 %"));
    p.app.toggleMute();
    p.app.setVolume(100);
    CHECK(!explains());
    CHECK(named<ui::Checkbox>(page, L"Enable") != nullptr);
    CHECK_EQ(all<ui::PushButton>(page).size(), size_t{2});
    CHECK(named<ui::PushButton>(page, L"Reset", 1) != nullptr);

    const std::vector<ui::Dropdown*> lists = all<ui::Dropdown>(page);
    REQUIRE(lists.size() == 1);
    CHECK_EQ(lists[0]->selected(), 0);                                              // Flat
    AudioSettings own{.eqEnabled = true, .preampDb = -3};
    p.app.setAudio(own);
    CHECK_EQ(lists[0]->selected(), -1);
    CHECK_EQ(lists[0]->placeholder, std::wstring(L"Custom"));

    REQUIRE(parts.sliders.size() == 2 + kEqBands);
    CHECK_EQ(parts.preamp().value(), -3.0);
    const wchar_t* names[] = {L"60", L"170", L"310", L"600", L"1K", L"3K", L"6K", L"12K", L"14K", L"16K"};
    for (int i = 0; i < kEqBands; ++i) {
        const ui::Label* name = named<ui::Label>(page, names[i]);
        REQUIRE(name != nullptr);
        CHECK_NEAR(middle(name->bounds()).x, parts.band(i).pointAt(0).x, 0.1);
        CHECK(name->bounds().y >= parts.band(i).bounds().bottom());
    }
    CHECK_NEAR(middle(named<ui::Label>(page, L"Preamp")->bounds()).x, parts.preamp().pointAt(0).x, 0.1);
    CHECK(parts.band(0).pointAt(0).x - parts.preamp().pointAt(0).x > 1.2 * (parts.band(1).pointAt(0).x - parts.band(0).pointAt(0).x));   // set apart
    for (const auto& [text, db] : {std::pair{L"+20 dB", 20}, std::pair{L"0 dB", 0}, std::pair{L"\u221220 dB", -20}})
        CHECK_NEAR(middle(named<ui::Label>(page, text)->bounds()).y, parts.preamp().pointAt(db).y, 0.5);
    float left = 1000;
    for (const wchar_t* text : {L"+20 dB", L"\u221220 dB"}) {
        const ui::Label* scale = named<ui::Label>(page, text);
        left = std::min(left, scale->bounds().right() - std::ceil(ui::measureText(text, scale->style)));
    }
    CHECK_NEAR(left, named<ui::Label>(page, L"Equalizer")->bounds().x, 0.1);         // below the other words
}

// What the widgets of a panel really cover: words, not the room that a label has for them. Says also what is cut.
struct Covered { std::wstring name; ui::Rect box; bool cut = false; };

int linesOf(const std::wstring& text, ui::TextStyle style, float width) {
    int lines = 1;
    std::wstring line, word;
    for (const wchar_t c : text + L' ') {
        if (c != L' ') { word += c; continue; }
        const std::wstring longer = line.empty() ? word : line + L' ' + word;
        if (line.empty() || ui::measureText(longer, style) <= width) line = longer;
        else ++lines, line = word;
        word.clear();
    }
    return lines;
}

std::vector<Covered> covered(const ui::Widget& root) {
    std::vector<Covered> found;
    const auto width = [](const std::wstring& text, ui::TextStyle style) { return std::ceil(ui::measureText(text, style)); };
    for (const ui::Label* l : all<ui::Label>(root)) {
        const ui::Rect b = l->bounds();
        if (l->text.empty()) continue;
        if (l->wrap) {
            const float height = linesOf(l->text, l->style, b.w) * (l->style == ui::TextStyle::Small ? 11 : 12) * 1.35f;
            found.push_back({l->text, b, height > b.h + 0.5f});
            continue;
        }
        const float w = width(l->text, l->style), left = l->align == ui::Align::Left ? b.x : l->align == ui::Align::Right ? b.right() - w : b.x + (b.w - w) / 2;
        found.push_back({l->text, {left, b.y + b.h / 2 - 7, w, 14}, w > b.w});
    }
    for (const ui::PushButton* b : all<ui::PushButton>(root)) found.push_back({b->text, b->bounds(), width(b->text, ui::TextStyle::BodyStrong) + 2 * 8 > b->bounds().w});
    for (const ui::IconButton* b : all<ui::IconButton>(root)) found.push_back({L"an icon", b->bounds()});
    for (const ui::Checkbox* c : all<ui::Checkbox>(root)) found.push_back({c->text, c->bounds(), 1 + 14 + 7 + width(c->text, ui::TextStyle::Body) > c->bounds().w});
    for (const ui::Segments* s : all<ui::Segments>(root)) found.push_back({L"the switch", s->bounds(), s->preferredWidth() > s->bounds().w});
    for (const ui::ButtonGroup* g : all<ui::ButtonGroup>(root)) found.push_back({L"a group", g->bounds(), std::abs(g->preferredWidth() - g->bounds().w) > 0.1f});
    for (const ui::Dropdown* d : all<ui::Dropdown>(root)) found.push_back({L"a list", d->bounds(), width(d->placeholder, ui::TextStyle::Body) > d->bounds().w - 32});
    for (const ui::Slider* s : all<ui::Slider>(root)) found.push_back({L"a slider", s->bounds()});
    return found;
}

TEST(a_notice_stands_in_the_middle_of_its_space) {
    Panels p;
    EnableWindow(p.notice.hwnd(), FALSE);                                           // shows without taking the focus
    const auto middleOf = [&](const wchar_t* text, int lines) {
        p.notice.say(text);
        const ui::Label* label = named<ui::Label>(p.notice.root(), text);
        const float height = lines * 12 * 1.35f, y = label->bounds().y;
        CHECK_EQ(label->wrap, lines > 1);
        if (lines > 1) CHECK_EQ(linesOf(text, label->style, label->bounds().w), lines);
        CHECK(label->bounds().h >= height);
        p.notice.hide();
        return lines > 1 ? y + height / 2 : middle(label->bounds()).y;
    };
    const float one = middleOf(L"Atom Player 2.0.0 is up to date.", 1);
    CHECK_NEAR(middleOf(L"The video engine file was changed or is damaged. Please reinstall Atom Player.", 2), one, 1);
    CHECK_NEAR(middleOf(L"The video engine file cannot be read. Another program may be using it. Please start Atom Player again.", 2), one, 1);
    CHECK_NEAR(middleOf(L"This copy of Atom Player is not installed, so it cannot update itself. New versions are at github.com/example-name/Atom-player/releases.", 3), one, 1);
    CHECK_NEAR(middleOf(L"Atom Player 2.0.0 is up to date.", 1), one, 0);
}

TEST(no_label_is_cut) {
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f, 3.0f}) {
        ui::forceScale(scale);
        Panels p;
        CHECK_NEAR(p.video.scale(), scale, 0.001);
        const auto look = [&](const char* what, const ui::Window& panel, ui::Widget& root) {
            RECT client;
            GetClientRect(panel.hwnd(), &client);
            const ui::Rect box = ui::Rect{0, 0, client.right / panel.scale(), client.bottom / panel.scale()}.inset(ui::glass::panelShadow, ui::glass::panelShadow);
            const std::vector<Covered> parts = covered(root);
            for (size_t i = 0; i < parts.size(); ++i) {
                const ui::Rect& a = parts[i].box;
                const auto fault = [&](const std::string& text) { test::fail(__FILE__, __LINE__, std::format("{} at {:g}: '{}' {}", what, scale, toUtf8(parts[i].name), text)); };
                if (parts[i].cut) fault("is cut");
                if (a.x < box.x + 6 || a.right() > box.right() - 6 || a.y < box.y + 4 || a.bottom() > box.bottom() - 9) fault("comes too near to the edge");
                for (size_t k = 0; k < i; ++k) {
                    const ui::Rect& b = parts[k].box;
                    if (a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom()) fault("lies on '" + toUtf8(parts[k].name) + "'");
                }
            }
        };
        VideoEffects fx;                                                            // the longest values there are
        fx.picture = {-100, -100, -100, -100, -100};
        fx.rotation = 270;
        fx.crop = {.45, .45, .45, .45};
        fx.subtitleDelay = -99.95;
        fx.subtitleScale = 2.5;
        p.app.setEffects(fx);
        p.app.setVolume(200);
        for (int i = 0; i < 3; ++i) {
            p.page(i);
            look("Video Effects", p.video, p.video.root());
        }
        look("Audio Effects", p.audio, p.audio.root());
        p.app.toggleMute();
        look("Audio Effects, muted", p.audio, p.audio.root());
        look("About", p.about, p.about.root());
        EnableWindow(p.notice.hwnd(), FALSE);                                       // shows without taking the focus
        for (const wchar_t* text : {L"Atom Player 1.0.0 is up to date.",
                                    L"This copy of Atom Player is not installed, so it cannot update itself. New versions are at github.com/example-name/Atom-player/releases."}) {
            p.notice.say(text);
            look("Notice", p.notice, p.notice.root());
            p.notice.hide();
        }
    }
    ui::forceScale(0);
    float widest = 0;
    for (const EqPreset& preset : eqPresets()) widest = std::max(widest, ui::measureText(preset.name, ui::TextStyle::Body));
    Panels p;
    CHECK(widest <= all<ui::Dropdown>(p.audio.root()).at(0)->bounds().w - 32);
}

}  // namespace
