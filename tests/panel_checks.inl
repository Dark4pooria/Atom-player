// Behaviour of the effects panels, part of app_preview.cpp: real window messages on panels that are never shown.

namespace {

// A pretend App of their own and nothing of the playlist view, so that either can change without the other.
struct Panels : ui::Window, CommandHost {
    App app;
    VideoEffectsPanel video{app, *this};
    AudioEffectsPanel audio{app, *this};
    int changes = 0;

    Panels() {
        create({.title = L"panel checks", .bounds = {80, 80, 80 + 960, 80 + 532}});
        video.createFor(hwnd());
        audio.createFor(hwnd());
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

    void send(ui::Panel& panel, UINT msg, ui::Point content, WPARAM keys = 0) {     // relative to the content area
        const float s = panel.scale();
        SendMessageW(panel.hwnd(), msg, keys, MAKELPARAM(std::lround((content.x + 20) * s), std::lround((content.y + 42) * s)));
    }
    void clickIn(ui::Panel& panel, ui::Point at) {
        send(panel, WM_MOUSEMOVE, at);
        send(panel, WM_LBUTTONDOWN, at, MK_LBUTTON);
        send(panel, WM_LBUTTONUP, at);
    }
    void tab(ui::Panel& panel, float x) { clickIn(panel, {x, 23}); }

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
constexpr float kSliderMiddle = 220;

TEST(picture_sliders_apply_while_dragging) {
    Panels p;
    p.send(p.video, WM_MOUSEMOVE, {kSliderMiddle, 69});
    p.send(p.video, WM_LBUTTONDOWN, {kSliderMiddle, 69}, MK_LBUTTON);
    const int before = p.changes;
    p.send(p.video, WM_MOUSEMOVE, {kSliderMiddle + 40, 69}, MK_LBUTTON);
    const int first = p.app.effects().picture.brightness;
    p.send(p.video, WM_MOUSEMOVE, {kSliderMiddle + 80, 69}, MK_LBUTTON);
    const int second = p.app.effects().picture.brightness;
    CHECK(first > 20 && second > first);
    CHECK_EQ(p.changes - before, 2);                                                // one change each, no echo
    p.app.resetPicture();                                                           // done elsewhere during the drag
    p.send(p.video, WM_LBUTTONUP, {kSliderMiddle + 80, 69});
    CHECK_EQ(p.app.effects().picture.contrast, 0);
    p.send(p.video, WM_LBUTTONDOWN, {kSliderMiddle + 20, 101}, MK_LBUTTON);
    p.send(p.video, WM_LBUTTONUP, {kSliderMiddle + 20, 101});
    CHECK(p.app.effects().picture.contrast > 5);
    p.clickIn(p.video, {345, 245});                                                 // Reset
    CHECK(p.app.effects().picture == PictureSettings{});
}

TEST(slow_scrolling_moves_a_picture_slider) {
    Panels p;
    const auto scroll = [&](int delta) {
        const float s = p.video.scale();
        POINT at{std::lround((kSliderMiddle + 20) * s), std::lround((69 + 42) * s)};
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
    const ui::Point hue{150, 58 + 4 * 32 + 11};
    p.clickIn(p.video, hue);
    p.send(p.video, WM_LBUTTONDBLCLK, hue, MK_LBUTTON);
    p.send(p.video, WM_LBUTTONUP, hue);
    CHECK_EQ(p.app.effects().picture.hue, 0);
}

TEST(rotate_mirror_crop_and_reset) {
    Panels p;
    p.tab(p.video, 202);
    p.clickIn(p.video, {119, 65});
    CHECK_EQ(p.app.effects().rotation, 270);
    p.clickIn(p.video, {150, 65});
    p.clickIn(p.video, {150, 65});
    CHECK_EQ(p.app.effects().rotation, 90);
    p.clickIn(p.video, {182, 65});
    CHECK_EQ(p.app.effects().rotation, 270);
    p.clickIn(p.video, {338, 65});
    p.clickIn(p.video, {370, 65});
    CHECK(p.app.effects().mirrorH && p.app.effects().mirrorV);
    p.clickIn(p.video, {338, 65});
    CHECK(!p.app.effects().mirrorH);
    p.clickIn(p.video, {kSliderMiddle, 97});
    CHECK_NEAR(p.app.effects().crop.left, 0.225, 0.02);
    p.clickIn(p.video, {335, 97 + 75});
    CHECK_NEAR(p.app.effects().crop.bottom, 0.45, 0.001);
    p.clickIn(p.video, {345, 245});
    CHECK_EQ(p.app.effects().rotation, 0);
    CHECK(!p.app.effects().mirrorV);
    CHECK(p.app.effects().crop == CropSettings{});
    p.app.stop();
    p.clickIn(p.video, {119, 65});                                                  // disabled without a video
    CHECK_EQ(p.app.effects().rotation, 0);
}

TEST(subtitle_timing_and_size) {
    Panels p;
    p.tab(p.video, 290);
    for (int i = 0; i < 3; ++i) p.clickIn(p.video, {218, 141});
    p.clickIn(p.video, {118, 141});
    CHECK_NEAR(p.app.effects().subtitleDelay, 0.1, 1e-9);
    p.clickIn(p.video, {kSliderMiddle, 175});
    CHECK_NEAR(p.app.effects().subtitleScale, 1.5, 0.05);
    p.clickIn(p.video, {345, 245});
    CHECK_EQ(p.app.effects().subtitleDelay, 0.0);
    CHECK_EQ(p.app.effects().subtitleScale, 1.0);
}

TEST(dropdowns_choose_and_follow) {
    Panels p;
    const auto choose = [&](ui::Panel& panel, ui::Point at, std::vector<WPARAM> keys) {
        for (const WPARAM vk : keys) PostMessageW(panel.hwnd(), WM_KEYDOWN, vk, 0);
        p.clickIn(panel, at);
    };
    p.tab(p.video, 202);
    choose(p.video, {180, 207}, {VK_END, VK_RETURN});
    CHECK_EQ(p.app.effects().aspect, std::string("1:1"));
    p.tab(p.video, 290);
    choose(p.video, {240, 69}, {VK_HOME, VK_RETURN});                               // Off
    const auto shown = [&] { for (const Track& t : p.app.player().tracks) if (t.type == TrackType::Subtitle && t.selected) return t.id; return 0; };
    CHECK_EQ(shown(), 0);
    choose(p.video, {240, 69}, {VK_END, VK_RETURN});
    CHECK_EQ(shown(), 2);
}

TEST(boost_and_equalizer) {
    Panels p;
    p.clickIn(p.audio, {202, 115});
    CHECK_EQ(p.app.audio().volume, 100);
    p.clickIn(p.audio, {340, 115});
    CHECK_EQ(p.app.audio().volume, 200);
    p.clickIn(p.audio, {345, 245});
    CHECK_EQ(p.app.audio().volume, 100);
    p.tab(p.audio, 240);
    const ui::Point band{101, 100};
    p.clickIn(p.audio, band);
    CHECK_EQ(p.app.audio().bandsDb[0], 0.0);                                        // off until enabled
    p.clickIn(p.audio, {27, 56});
    CHECK(p.app.audio().eqEnabled);
    const int before = p.changes;
    p.send(p.audio, WM_LBUTTONDOWN, band, MK_LBUTTON);
    p.send(p.audio, WM_LBUTTONUP, band);
    CHECK(p.app.audio().bandsDb[0] > 10);
    CHECK_EQ(p.changes - before, 1);
    p.clickIn(p.audio, {345, 245});
    CHECK_EQ(p.app.audio().bandsDb[0], 0.0);
    CHECK(p.app.audio().eqEnabled);                                                 // Reset flattens, it does not switch off
}

}  // namespace
