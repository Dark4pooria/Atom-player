// Tests of the two ways of drawing and of the way from one to the other, part of player_tests.cpp.
#include <d3d11.h>
#include <powerbase.h>

#include "engine/screen.h"

#pragma comment(lib, "powrprof.lib")

namespace {

using Microsoft::WRL::ComPtr;

// Every picture shows its number: ten stripes, black for 0 and white for 1, the lowest digit on the left.
std::wstring numbered() {
    return clip(L"numbered.mp4", std::wstring(L"-f lavfi -i \"color=black:s=640x360:r=25:d=30,format=gray,geq=lum='255*mod(floor(N/pow(2,floor(X/64))),2)'\"") + kH264 + L"-g 250");
}
int numberIn(const Picture& picture) {
    int number = 0;
    for (int digit = 0; digit < 10; ++digit) {
        const char seen = picture.at((digit + .5) / 10, .5);
        if (seen != 'W' && seen != '.') return -1;
        number |= (seen == 'W') << digit;
    }
    return number;
}

// While somebody holds one of its buffers a swap chain cannot change its size. The engine sees the same as after a lost graphics device.
ComPtr<IDXGISurface> holdBuffer(Stage& s) {
    ComPtr<IDXGISurface> buffer;
    if (s.player().picture()) s.player().picture()->GetBuffer(0, IID_PPV_ARGS(&buffer));
    return buffer;
}

bool same(SIZE a, SIZE b) { return a.cx == b.cx && a.cy == b.cy; }

SIZE buffersOf(IDXGISwapChain* chain) {
    DXGI_SWAP_CHAIN_DESC about{};
    if (chain) chain->GetDesc(&about);
    return {static_cast<LONG>(about.BufferDesc.Width), static_cast<LONG>(about.BufferDesc.Height)};
}

ULONG references(IDXGISwapChain* chain) {
    chain->AddRef();
    return chain->Release();
}

// What Windows was asked for: ES_SYSTEM_REQUIRED, ES_DISPLAY_REQUIRED.
ULONG wishesOfAll() {
    ULONG state = 0;
    CallNtPowerInformation(SystemExecutionState, nullptr, 0, &state, sizeof state);
    return state;
}
ULONG wishesOfThisThread() {
    const EXECUTION_STATE state = SetThreadExecutionState(ES_CONTINUOUS);
    SetThreadExecutionState(state | ES_CONTINUOUS);
    return state;
}

struct Pretend {            // that the monitor runs in HDR, or that it does not
    explicit Pretend(bool hdr, HMONITOR only = nullptr) { pretendHdr(hdr, only); }
    ~Pretend() { pretendHdr({}); }
};

}  // namespace

TEST(composition_shows_the_exact_frame) {       // as the engine's own window does
    const std::wstring path = numbered();
    Stage s;
    REQUIRE(s.open(path));
    CHECK_EQ(s.player().drawing(), way);
    CHECK_EQ(s.player().picture() != nullptr, way == Drawing::Composition);
    s.player().setPaused(true);
    REQUIRE(s.wait([&] { return s.state().paused; }));
    double slowest = 0;
    for (int i = 0; i < 20; ++i) {
        const int wanted = (i * 293 + 7) % 750;
        const auto start = Clock::now();
        REQUIRE(s.seek(wanted * kFrame));
        int seen = -1;
        s.wait([&] { return (seen = numberIn(s.capture())) == wanted; }, 1000);
        slowest = std::max(slowest, msSince(start));
        CHECK_EQ(seen, wanted);
    }
    std::printf("  slowest jump with its picture %.0f ms\n", slowest);
}

TEST(a_new_size_reaches_the_engine) {
    if (way == Drawing::Window) return;             // there it follows the host by itself, see mouse_and_keyboard_stay_with_the_host
    const std::wstring path = corners();
    Stage s(480, 270, {}, [](Player& p) { p.setPictureSize({400, 224}); });     // known before the engine starts
    REQUIRE(s.open(path));
    CHECK(same(s.player().pictureSize(), {400, 224}));
    CHECK(same(buffersOf(s.player().picture()), {400, 224}));
    IDXGISwapChain* const chain = s.player().picture();
    s.clear();
    for (int width = 200; width <= 480; ++width) s.player().setPictureSize({width, 270});       // as while a window is resized
    s.player().setPictureSize({0, 0});                                                          // as when it is minimised
    CHECK(s.wait([&] { return same(s.player().pictureSize(), {480, 270}); }, 2000));
    CHECK(s.count(PlayerEvent::PictureChanged) >= 1);
    std::printf("  281 sizes at once: told of %d\n", s.count(PlayerEvent::PictureChanged));
    CHECK(s.wait([&] { return same(buffersOf(s.player().picture()), {480, 270}); }, 1000));
    CHECK(s.player().picture() == chain);           // it only grew
    CHECK_EQ(s.corners("RGBW"), "RGBW");
    CHECK(s.wait([&] { return s.capture().at(.98, .95) == 'W'; }, 1000));       // up to its edges
    CHECK_EQ(s.player().drawing(), Drawing::Composition);
}

// Two quick changes of view: the second size comes while the engine deals with the first. Afterwards it has to draw in the last one.
TEST(the_last_of_two_quick_sizes_counts) {
    if (way == Drawing::Window) return;
    constexpr SIZE kLarge{480, 270}, kSmall{96, 54};
    Stage s(kLarge.cx, kLarge.cy);
    REQUIRE(s.open(corners()));
    const auto settled = [&] {
        return same(s.player().pictureSize(), kLarge) && same(buffersOf(s.player().picture()), kLarge) && s.capture().at(.98, .95) == 'W';         // up to its edges
    };
    REQUIRE(s.wait(settled, 2000));
    int stuck = 0;
    for (int i = 0; i < 90; ++i) {
        s.player().setPictureSize(kSmall);
        s.wait([] { return false; }, i % 45);
        s.player().setPictureSize(kLarge);
        s.wait([] { return false; }, 60);
        if (s.wait(settled, 600)) continue;
        if (++stuck < 9) std::printf("  second size after %d ms: buffers %ld, drawn %ld, corner %c\n", i % 45, buffersOf(s.player().picture()).cx, s.player().pictureSize().cx, s.capture().at(.98, .95));
        s.player().setPictureSize({kLarge.cx, kLarge.cy - 2});
        s.wait([] { return false; }, 100);
        s.player().setPictureSize(kLarge);
        REQUIRE(s.wait(settled, 2000));
    }
    CHECK_EQ(stuck, 0);
    CHECK_EQ(s.corners("RGBW"), "RGBW");
}

TEST(an_opened_file_does_not_lose_the_chain) {
    const std::wstring path = film(), other = corners();
    Stage s;
    s.player().load(path);
    s.player().stop();
    s.player().load(other);
    REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
    CHECK_EQ(s.count(PlayerEvent::PictureChanged), way == Drawing::Composition ? 1 : 0);
    CHECK_EQ(s.corners("RGBW"), "RGBW");
    s.player().stop();                              // also from the handler's queue
    s.clear();
    s.player().load(path);
    s.player().stop();
    s.player().load(other);
    CHECK(s.waitFor(PlayerEvent::PlaybackRestart));
    CHECK_EQ(s.corners("RGBW"), "RGBW");
    CHECK_EQ(s.player().drawing(), way);
}

TEST(the_chain_is_gone_before_the_engine) {
    if (way == Drawing::Window) return;
    const std::wstring path = film();
    for (const bool playing : {false, true}) {
        Stage s;
        REQUIRE(s.waitFor(PlayerEvent::PictureChanged));
        if (playing) REQUIRE(s.open(path));
        const ComPtr<IDXGISwapChain> mine = s.player().picture();
        REQUIRE(mine);
        const double ms = s.shutDown();
        CHECK(ms < 1000);
        CHECK_EQ(references(mine.Get()), 1UL);      // the engine's threads and the player have let go of it
        CHECK(same(buffersOf(mine.Get()), {kWidth, kHeight}));
    }
}

TEST(no_direct3d_falls_back_to_a_window) {
    if (way == Drawing::Window) return;
    const std::wstring path = corners();
    Stage s(kWidth, kHeight, {}, [](Player& p) { p.setPictureSize({20'000, 20'000}); });        // no graphics card makes such a chain
    CHECK_EQ(s.player().drawing(), Drawing::Composition);       // what was asked for
    s.player().load(path);
    s.player().setRotation(90);
    s.player().seek(12, true);
    REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
    CHECK_EQ(s.player().drawing(), Drawing::Window);
    CHECK(!s.player().picture());
    CHECK_EQ(s.count(PlayerEvent::PictureChanged), 1);
    CHECK_EQ(s.count(PlayerEvent::Ready), 1);
    CHECK_EQ(s.count(PlayerEvent::StartFailed), 0);
    CHECK_EQ(s.count(PlayerEvent::FileLoaded), 1);
    CHECK_NEAR(s.state().position, 12, 2 * kFrame);
    CHECK_EQ(s.corners("BRWG"), "BRWG");
    std::printf("  ready after %.0f ms\n", s.last(PlayerEvent::Ready)->ms);
}

TEST(the_test_switch_takes_the_way_out) {
    SetEnvironmentVariableA("ATOM_TEST", "engine-window");
    {
        Stage s;
        CHECK(s.open(corners()));
        CHECK_EQ(s.player().drawing(), Drawing::Window);
        CHECK_EQ(s.corners("RGBW"), "RGBW");
    }
    SetEnvironmentVariableA("ATOM_TEST", nullptr);
}

// 24 times the output breaks away under a film. The engine frees it on a thread of its own; what we hold stays good.
TEST(a_lost_output_is_noticed) {
    if (way == Drawing::Window) return;
    const std::wstring path = shortFilm(), other = corners();       // pictures of two sizes: the engine sets up its output again
    double longest = 0;
    for (int i = 0; i < 24; ++i) {
        Stage s;
        REQUIRE(s.open(i % 2 ? path : other));
        s.run(i * 7);
        const ComPtr<IDXGISwapChain> mine = s.player().picture();
        ComPtr<IDXGISurface> buffer = holdBuffer(s);
        REQUIRE(mine && buffer);
        bool toldFirst = false;
        s.onEvent = [&](PlayerEvent type) {
            if (type != PlayerEvent::PictureChanged || toldFirst) return;
            toldFirst = true;
            CHECK(!s.player().picture());
            CHECK_EQ(s.player().drawing(), Drawing::Window);
            CHECK(same(buffersOf(mine.Get()), {kWidth, kHeight}));
            buffer.Reset();
        };
        s.clear();
        const auto start = Clock::now();
        s.player().load(i % 2 ? other : path);
        REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
        longest = std::max(longest, msSince(start));
        CHECK(toldFirst);
        CHECK_EQ(s.count(PlayerEvent::FileFailed), 0);
        CHECK_EQ(s.count(PlayerEvent::FileLoaded), 1);
        if (i % 2) CHECK_EQ(s.corners("RGBW"), "RGBW");
        s.shutDown();
        CHECK_EQ(references(mine.Get()), 1UL);
    }
    std::printf("  longest from the loss to the picture in the other window: %.0f ms\n", longest);
}

// The user sees the same film go on, turned and at its place, and is told of nothing.
TEST(a_lost_output_goes_on_in_a_window) {
    if (way == Drawing::Window) return;
    const fs::path in = emptyFolder(L"going on"), elsewhere = emptyFolder(L"chosen");
    const std::wstring path = (in / "film.mkv").wstring();
    fs::copy_file(clip(L"two sounds.mkv", L"-i \"" + corners() + L"\" -f lavfi -i sine=440:d=60 -f lavfi -i sine=880:d=60 -map 0:v -map 1:a -map 2:a -c:v copy -c:a aac"), path);
    for (const fs::path& name : {in / "film.a.srt", in / "film.b.srt", elsewhere / "mine.srt"}) write(name);
    for (const bool paused : {false, true}) {
        Stage s;
        REQUIRE(s.open(path));
        s.player().addSubtitle(elsewhere / "mine.srt");
        REQUIRE(s.wait([&] { return externalSubtitles(s.state(), true) == std::vector<std::wstring>{L"mine.srt"}; }, 3000));
        const auto selected = [&](TrackType type) {
            const auto track = std::ranges::find_if(s.state().tracks, [&](const Track& t) { return t.type == type && t.selected; });
            return track == s.state().tracks.end() ? 0 : track->id;
        };
        s.player().selectTrack(TrackType::Audio, 2);
        s.player().selectTrack(TrackType::Subtitle, 2);     // the second one beside the film
        REQUIRE(s.wait([&] { return selected(TrackType::Audio) == 2 && selected(TrackType::Subtitle) == 2; }, 3000));
        s.run(200);                                         // the engine jumps too far in the moment after such a choice, in 1.0.0 too
        s.player().setAudio(volume(150));
        s.player().setMuted(true);
        s.player().setSpeed(1.5);
        s.player().setPicture({.saturation = 20});
        s.player().setMirror(true, false);
        REQUIRE(s.seek(21));
        s.player().setPaused(paused);
        REQUIRE(s.wait([&] { return s.state().paused == paused && s.state().speed == 1.5; }, 3000));
        CHECK_EQ(s.corners("GRWB"), "GRWB");
        const std::vector<Track> tracks = s.state().tracks;

        const ComPtr<IDXGISurface> buffer = holdBuffer(s);
        s.clear();
        const double before = s.state().position;
        double lowest = 1e9;
        int wrong = 0;
        s.onEvent = [&](PlayerEvent) {
            lowest = std::min(lowest, s.state().position);
            wrong += s.state().paused != paused || s.state().speed != 1.5;
        };
        const auto start = Clock::now();
        s.player().setRotation(90);                         // the picture changes its size, and with it the output breaks away
        REQUIRE(s.waitFor(PlayerEvent::PictureChanged, 3000));
        CHECK(s.state().loaded);
        REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
        std::printf("  %s: %.0f ms, from %.2f to %.2f s\n", paused ? "paused" : "playing", msSince(start), before, s.state().position);
        CHECK_EQ(s.player().drawing(), Drawing::Window);
        CHECK(s.wait([&] { return s.state().tracks == tracks; }, 3000));
        CHECK_NEAR(s.state().position, before, paused ? kFrame : 3);
        CHECK(lowest >= before - kFrame);                   // it was never said to be at its start
        CHECK_EQ(wrong, 0);                                 // or to do what a new engine does by itself: the play button would flash
        CHECK_EQ(s.corners("RBGW"), "RBGW");                // turned, and still mirrored as seen
        CHECK_EQ(s.state().paused, paused);
        CHECK_EQ(s.state().speed, 1.5);
        for (const PlayerEvent never : {PlayerEvent::FileLoaded, PlayerEvent::FileFailed, PlayerEvent::EndReached, PlayerEvent::Ready, PlayerEvent::StartFailed, PlayerEvent::Message}) CHECK_EQ(s.count(never), 0);
        REQUIRE(s.seek(5));
        CHECK_NEAR(s.state().position, 5, paused ? kFrame : 1);
        REQUIRE(s.open(corners()));                         // the next film knows nothing of all this
        CHECK_EQ(s.corners("RGBW"), "RGBW");
        CHECK_EQ(s.count(PlayerEvent::FileLoaded), 1);
    }
    for (const fs::path& folder : {in, elsewhere}) fs::remove_all(folder);
}

TEST(a_lost_output_at_the_end_or_while_opening) {
    if (way == Drawing::Window) return;
    {
        Stage s;
        REQUIRE(s.open(corners()));
        REQUIRE(s.seek(60));
        REQUIRE(s.waitFor(PlayerEvent::EndReached));
        const ComPtr<IDXGISurface> buffer = holdBuffer(s);
        s.clear();
        s.player().setRotation(180);
        REQUIRE(s.waitFor(PlayerEvent::PictureChanged, 3000));
        REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
        CHECK_EQ(s.corners("WBGR"), "WBGR");
        CHECK(s.state().position > 59);
        s.clear();                                          // it can go back and come to its end again
        REQUIRE(s.seek(59.5));
        CHECK(!s.state().atEnd);
        CHECK(s.waitFor(PlayerEvent::EndReached, 3000));
    }
    {
        Stage s;
        REQUIRE(s.open(shortFilm()));
        const ComPtr<IDXGISurface> buffer = holdBuffer(s);
        s.clear();
        s.player().load(corners());
        s.player().seek(30, true);                          // both belong to the new file, which the old engine never shows
        s.player().setRotation(90);
        REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
        CHECK_EQ(s.player().drawing(), Drawing::Window);
        CHECK_EQ(s.count(PlayerEvent::FileLoaded), 1);
        CHECK_NEAR(s.state().position, 30, 2 * kFrame);
        CHECK_EQ(s.corners("BRWG"), "BRWG");
        s.player().stop();
        s.run(300);
        CHECK(!s.state().loaded);
    }
}

// As after a new graphics driver: the engine says nothing, its picture stands still.
TEST(a_lost_device_is_noticed) {
    if (way == Drawing::Window) return;
    struct Loss {
        Loss() { pretendDeviceLost(true); }
        ~Loss() { pretendDeviceLost(false); }
    };
    {
        Stage s;
        REQUIRE(s.open(corners()));
        REQUIRE(s.seek(12));
        s.clear();
        const Loss loss;
        REQUIRE(s.waitFor(PlayerEvent::PictureChanged, 1000));
        CHECK_EQ(s.player().drawing(), Drawing::Window);
        REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
        CHECK_NEAR(s.state().position, 12.5, 1);
        CHECK_EQ(s.count(PlayerEvent::FileLoaded), 0);
        CHECK_EQ(s.corners("RGBW"), "RGBW");
    }
    for (const bool atEnd : {false, true}) {                // while the picture stands anyway nobody notices, until the next jump
        Stage s;
        REQUIRE(s.open(film()));
        s.player().setPaused(!atEnd);
        s.player().seek(atEnd ? 30 : 10, true);
        REQUIRE(atEnd ? s.waitFor(PlayerEvent::EndReached) : s.wait([&] { return s.state().paused && std::abs(s.state().position - 10) < kFrame; }));
        s.run(200);
        const Loss loss;
        s.clear();
        s.run(300);
        CHECK_EQ(s.count(PlayerEvent::PictureChanged), 0);
        s.player().seek(19.5, true);
        REQUIRE(s.waitFor(PlayerEvent::PictureChanged, 3000));
        s.clear();
        REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
        if (atEnd) CHECK(s.wait([&] { return s.state().position > 20 && s.state().position < 28; }, 3000));
        else CHECK(s.wait([&] { return std::abs(s.state().position - 19.5) < kFrame; }, 1000));
        CHECK(!s.state().atEnd);                            // else a tap on the space bar would start the film again
        CHECK_EQ((wishesOfThisThread() & ES_DISPLAY_REQUIRED) != 0, atEnd);
    }
}

// What the user does while the other engine starts, or did just before, counts.
TEST(a_lost_output_keeps_the_last_wishes) {
    if (way == Drawing::Window) return;
    const auto lose = [](Stage& s, const std::function<void()>& meanwhile = {}) {       // returns when the other engine has been asked to start
        const ComPtr<IDXGISurface> buffer = holdBuffer(s);
        s.clear();
        s.player().setRotation(90);
        if (meanwhile) meanwhile();
        return s.waitFor(PlayerEvent::PictureChanged, 3000) && s.player().drawing() == Drawing::Window;
    };
    for (const bool before : {false, true}) {               // from the end back into the film, far behind a key frame: that takes a while
        Stage s;
        REQUIRE(s.open(film()));
        s.player().seek(30, true);
        REQUIRE(s.waitFor(PlayerEvent::EndReached));
        s.run(200);
        const auto back = [&s] { s.player().seek(19.5, true); };
        REQUIRE(lose(s, before ? back : std::function<void()>()));
        if (!before) back();
        REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
        CHECK(s.wait([&] { return s.state().position > 20 && s.state().position < 28; }, 3000));
        CHECK(!s.state().atEnd);
        CHECK(wishesOfThisThread() & ES_DISPLAY_REQUIRED);
        CHECK_EQ(s.count(PlayerEvent::EndReached), 0);
    }

    {                                                       // a film that repeats does so from its start, not from the place of the loss
        Stage s;
        REQUIRE(s.open(shortFilm()));
        s.player().setLoopFile(true);
        REQUIRE(s.wait([&] { return s.state().position > 1; }, 3000));
        REQUIRE(lose(s));
        REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
        const double from = s.state().position;
        double lowest = from;
        s.wait([&] { return (lowest = std::min(lowest, s.state().position)) < .5; }, 5000);
        std::printf("  repeats: went on at %.2f s, then from %.2f s\n", from, lowest);
        CHECK(from > .9);
        CHECK(lowest < .5);
        CHECK(!s.state().atEnd);
    }

    const fs::path in = emptyFolder(L"wishes");
    const std::wstring path = (in / "film.mkv").wstring();
    fs::copy_file(clip(L"two sounds.mkv", L"-i \"" + corners() + L"\" -f lavfi -i sine=440:d=60 -f lavfi -i sine=880:d=60 -map 0:v -map 1:a -map 2:a -c:v copy -c:a aac"), path);
    for (const fs::path& name : {in / "film.a.srt", in / "film.b.srt", in / "mine.srt"}) write(name);
    using Names = std::vector<std::wstring>;
    {                                                       // the user's own subtitle file, and then none
        Stage s;
        REQUIRE(s.open(path));
        s.player().addSubtitle(in / "mine.srt");
        REQUIRE(s.wait([&] { return externalSubtitles(s.state(), true) == Names{L"mine.srt"}; }, 3000));
        s.player().selectTrack(TrackType::Subtitle, 0);
        REQUIRE(s.wait([&] { return externalSubtitles(s.state(), true).empty(); }, 3000));
        const size_t all = externalSubtitles(s.state()).size();
        REQUIRE(lose(s));
        REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
        CHECK(s.wait([&] { return externalSubtitles(s.state()).size() == all; }, 3000));
        s.run(300);
        CHECK(externalSubtitles(s.state(), true).empty());
    }
    {                                                       // a file that was found anyway, chosen by hand, and then another track
        Stage s;
        REQUIRE(s.open(path));
        REQUIRE(s.wait([&] { return externalSubtitles(s.state()).size() == 2; }, 3000));
        s.player().addSubtitle(in / "film.b.srt");
        REQUIRE(s.wait([&] { return externalSubtitles(s.state(), true) == Names{L"film.b.srt"}; }, 3000));
        s.player().selectTrack(TrackType::Subtitle, 1);
        REQUIRE(s.wait([&] { return externalSubtitles(s.state(), true) == Names{L"film.a.srt"}; }, 3000));
        REQUIRE(lose(s));
        s.onEvent = [](PlayerEvent) { Sleep(40); };         // a busy window gets several answers at once
        REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
        CHECK(s.wait([&] { return externalSubtitles(s.state(), true) == Names{L"film.a.srt"}; }, 3000));
        s.run(500);
        CHECK(externalSubtitles(s.state(), true) == Names{L"film.a.srt"});
        CHECK_EQ(externalSubtitles(s.state()).size(), size_t{2});
    }
    for (const bool before : {false, true}) {               // a file of the user's own, chosen in the last moment
        Stage s;
        REQUIRE(s.open(path));
        REQUIRE(s.wait([&] { return externalSubtitles(s.state()).size() == 2; }, 3000));
        s.player().selectTrack(TrackType::Subtitle, 1);
        REQUIRE(s.wait([&] { return externalSubtitles(s.state(), true) == Names{L"film.a.srt"}; }, 3000));
        const auto mine = [&] { s.player().addSubtitle(in / "mine.srt"); };
        REQUIRE(lose(s, before ? mine : std::function<void()>()));
        if (!before) mine();
        REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
        CHECK(s.wait([&] { return externalSubtitles(s.state(), true) == Names{L"mine.srt"}; }, 3000));
        s.run(300);
        CHECK(externalSubtitles(s.state(), true) == Names{L"mine.srt"});
        CHECK_EQ(externalSubtitles(s.state()).size(), size_t{3});
        CHECK_EQ(s.count(PlayerEvent::Message), 0);
    }
    {                                                       // other tracks, chosen while there is no engine to tell
        Stage s;
        REQUIRE(s.open(path));
        REQUIRE(s.wait([&] { return externalSubtitles(s.state()).size() == 2; }, 3000));
        s.player().selectTrack(TrackType::Subtitle, 1);
        REQUIRE(s.wait([&] { return externalSubtitles(s.state(), true) == Names{L"film.a.srt"}; }, 3000));
        REQUIRE(lose(s));
        s.player().selectTrack(TrackType::Subtitle, 2);
        s.player().selectTrack(TrackType::Audio, 2);
        s.player().setPaused(true);
        REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
        CHECK(s.wait([&] { return externalSubtitles(s.state(), true) == Names{L"film.b.srt"}; }, 3000));
        s.run(300);
        CHECK(externalSubtitles(s.state(), true) == Names{L"film.b.srt"});
        CHECK(std::ranges::any_of(s.state().tracks, [](const Track& t) { return t.type == TrackType::Audio && t.id == 2 && t.selected; }));
        CHECK(s.state().paused);
    }
    fs::remove_all(in);
}

TEST(an_hdr_monitor_gets_the_engines_window) {
    if (way == Drawing::Window) return;
    {
        const Pretend hdr(true);
        Stage s;
        REQUIRE(s.open(corners()));
        CHECK_EQ(s.player().drawing(), Drawing::Window);
        CHECK_EQ(s.corners("RGBW"), "RGBW");
    }
    Stage s;
    REQUIRE(s.open(corners()));
    const Pretend hdr(true);
    s.clear();
    s.player().screenChanged();
    s.run(300);
    CHECK_EQ(s.player().drawing(), Drawing::Composition);   // not in the middle of a film
    CHECK_EQ(s.count(PlayerEvent::PictureChanged), 0);
    s.player().setAudio(volume(60));
    REQUIRE(s.open(film()));
    CHECK_EQ(s.player().drawing(), Drawing::Window);
    CHECK_EQ(s.count(PlayerEvent::PictureChanged), 1);
    CHECK_EQ(s.count(PlayerEvent::FileLoaded), 1);
    const Pretend sdr(false);                               // and never back
    s.player().screenChanged();
    s.run(100);
    REQUIRE(s.open(corners()));
    CHECK_EQ(s.player().drawing(), Drawing::Window);
    CHECK_EQ(s.corners("RGBW"), "RGBW");
}

// The player asks for the engine's place. In Composition that is one point in the upper left corner of the window, which may lie on another monitor.
TEST(hdr_is_asked_for_the_monitor_of_the_whole_window) {
    if (way == Drawing::Window) return;
    std::vector<std::pair<HMONITOR, RECT>> monitors;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, RECT* place, LPARAM list) {
        reinterpret_cast<decltype(monitors)*>(list)->push_back({monitor, *place});
        return TRUE;
    }, reinterpret_cast<LPARAM>(&monitors));
    for (const auto& [most, place] : monitors) {
        for (const POINT corner : {POINT{place.left - 100, place.top + 100}, POINT{place.left + 100, place.top - 100}}) {     // coming from the left, from above
            const HMONITOR other = MonitorFromPoint(corner, MONITOR_DEFAULTTONULL);
            if (!other || other == most) continue;
            const HWND window = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, corner.x, corner.y, 400, 400, nullptr, nullptr, nullptr, nullptr);     // never shown
            const HWND host = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 0, 0, 1, 1, window, nullptr, nullptr, nullptr);
            CHECK(MonitorFromWindow(window, MONITOR_DEFAULTTONULL) == most);
            CHECK(MonitorFromWindow(host, MONITOR_DEFAULTTONULL) == other);
            {
                const Pretend hdr(true, most);
                CHECK(shownInHdr(host));
            }
            {
                const Pretend hdr(true, other);
                CHECK(!shownInHdr(host));
            }
            DestroyWindow(window);
            return;
        }
    }
    std::printf("  needs two monitors side by side\n");
    throw atom::test::Skip{};
}

// Measured with 1.0.0: display and PC stay on while a film or a sound file plays, and may sleep when it is paused, at its end and closed.
TEST(the_display_stays_on_only_while_a_file_plays) {
    const bool others = (wishesOfAll() & ES_DISPLAY_REQUIRED) != 0;
    if (others) std::printf("  another program keeps the display on: only our own wish is looked at\n");
    const auto is = [others](bool wanted) {
        const auto asks = [](ULONG state) { return (state & ES_DISPLAY_REQUIRED) != 0; };
        return asks(wishesOfThisThread()) == wanted && (others || asks(wishesOfAll()) == wanted);
    };
    const auto on = [&is](Stage& s, bool wanted) { return s.wait([&] { return is(wanted); }, 2000); };
    for (const std::wstring& path : {film(), tone(L"quiet.flac", L"0.4")}) {
        Stage s;
        REQUIRE(s.waitFor(PlayerEvent::Ready));
        s.run(100);
        CHECK(on(s, false));
        REQUIRE(s.open(path));
        CHECK(on(s, true));
        CHECK(wishesOfThisThread() & ES_SYSTEM_REQUIRED);
        s.player().setPaused(true);
        CHECK(on(s, false));
        s.player().setPaused(false);
        CHECK(on(s, true));
        s.player().stop();
        CHECK(on(s, false));
        REQUIRE(s.open(path));
        CHECK(on(s, true));
        s.seek(s.state().duration);
        CHECK(on(s, false));
        REQUIRE(s.open(path));
        CHECK(on(s, true));
        s.shutDown();
        CHECK(is(false));
    }
}

// In Composition the engine does not know the screen and is told what an SDR one shows. The pictures must come out as in its own window.
TEST(colours_are_the_same_in_both_ways) {
    if (way == Drawing::Window) return;
    const auto coloured = [](const wchar_t* name, const wchar_t* primaries, const wchar_t* curve, const wchar_t* matrix) {
        const std::wstring tags = std::wstring(L"-color_primaries ") + primaries + L" -color_trc " + curve + L" -colorspace " + matrix;
        return clip(name, L"-f lavfi -i \"testsrc2=s=640x360:r=25:d=4,format=yuv420p10le,setparams=color_primaries=" + std::wstring(primaries) + L":color_trc=" + curve + L":colorspace=" + matrix +
                              L"\" -c:v libx264 -preset veryfast -crf 12 -pix_fmt yuv420p10le " + tags);
    };
    const std::pair<const char*, std::wstring> clips[] = {{"HDR10", coloured(L"hdr10.mkv", L"bt2020", L"smpte2084", L"bt2020nc")}, {"HLG", coloured(L"hlg.mkv", L"bt2020", L"arib-std-b67", L"bt2020nc")},
                                                          {"SDR", coloured(L"sdr.mkv", L"bt709", L"bt709", L"bt709")}};
    for (const auto& [name, path] : clips) {
        REQUIRE(!path.empty());
        Picture seen[2];
        for (const Drawing each : {Drawing::Window, Drawing::Composition}) {
            way = each;
            Stage s;
            REQUIRE(s.open(path));
            s.player().setPaused(true);
            REQUIRE(s.seek(2));
            s.run(500);
            CHECK_EQ(s.player().drawing(), each);
            seen[each == Drawing::Composition] = s.capture();
        }
        int largest = 0, different = 0;
        long long bright = 0;
        for (size_t i = 0; i < seen[0].pixels.size(); ++i) {
            int difference = 0;
            for (const int shift : {0, 8, 16}) {
                const int a = seen[0].pixels[i] >> shift & 255, b = seen[1].pixels[i] >> shift & 255;
                difference = std::max(difference, std::abs(a - b));
                bright += a;
            }
            largest = std::max(largest, difference);
            different += difference > 0;
        }
        std::printf("  %s: at most %d/255 apart, %d of %zu pixels differ, average %.0f\n", name, largest, different, seen[0].pixels.size(), static_cast<double>(bright) / 3 / static_cast<double>(seen[0].pixels.size()));
        CHECK(largest <= 2);
        CHECK(bright > 0);
    }
}
