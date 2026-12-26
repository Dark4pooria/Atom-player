// The real App with the real engine and real clips, without a sound. The clips come from tests/make_media.py:
//   set ATOM_MEDIA=<that folder>, then app_tests [--drawing window|composition] [part of a name]
// Without them only the tests that need none run, and the exit code is 77 if those pass.
// The menus and keys are in app_command_tests.cpp.
#include <random>
#include <set>

#include "app/incoming_files.h"
#include "app_stage.h"
#include "check.h"
#include "core/settings.h"

using namespace atom;
using stage::Line;
using stage::Stage;
using Open = App::Open;

namespace {

constexpr const char *kClip = "oracle/h264 1080p 2min.mp4", *kShort = "oracle/360p 60s.mp4", *kLong = "oracle/1080p 30min.mkv", *kHeavy = "oracle/hevc10 4k60 2min.mkv";
constexpr const char *kOne = "playlist/clip 1.mp4", *kTwo = "playlist/clip 2.mp4", *kTen = "playlist/clip 10.mp4";      // 3 s each
constexpr const char *kZero = "broken/zero bytes.mp4", *kText = "broken/text.avi", *kNoise = "broken/noise.mkv";
constexpr double kFrame = stage::kFrame;

int timesItWentBack(const std::vector<double>& positions, double by) {
    int count = 0;
    for (size_t i = 1; i < positions.size(); ++i) count += positions[i] < positions[i - 1] - by;
    return count;
}

double processSeconds() {
    FILETIME created, ended, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user);
    const auto value = [](const FILETIME& t) { return static_cast<double>(static_cast<uint64_t>(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 1e7; };
    return value(kernel) + value(user);
}

// With a film in it, chosen several times over: looking it up takes longer than the App waits.
struct SlowFolder {
    stage::fs::path path = stage::scratch() / "slow film";
    SlowFolder() {
        const std::wstring film = Stage::clip(kShort);
        for (int i = 0; i < 2500; ++i) stage::fs::create_directories(path / std::to_wstring(i));
        stage::fs::copy_file(film, path / "late.mp4", stage::fs::copy_options::overwrite_existing);
    }
    std::vector<std::wstring> choice() const { return std::vector(8, path.wstring()); }
    ~SlowFolder() {
        std::error_code ignored;                                // the lookup may still hold a folder
        stage::fs::remove_all(path, ignored);
    }
};
[[noreturn]] void tooFast() {
    std::printf("  the folder was too fast to test anything\n");
    throw atom::test::Skip{};
}

}  // namespace

// ---- the arrow keys ----------------------------------------------------------------------------------------------

TEST(one_tap_moves_exactly_10_seconds) {
    Stage s;
    REQUIRE(s.playPausedAt({kClip}, 42.5));
    s.mark();
    s.app.skip(10);
    CHECK_NEAR(s.app.displayPosition(), 52.5, 1e-9);            // at once
    CHECK(s.all & kPosition);
    CHECK_NEAR(s.last("skip").number("target"), 52.5, 0.001);
    CHECK(s.settle());
    CHECK_NEAR(s.app.player().position, 52.5, kFrame);
    CHECK_EQ(s.last("seek").field("exact"), std::string("1"));
    CHECK(s.app.player().paused);
    s.app.skip(-10);
    CHECK_NEAR(s.app.displayPosition(), 42.5, 1e-6);
    CHECK(s.settle());
    CHECK_NEAR(s.app.player().position, 42.5, kFrame);
}

TEST(three_quick_taps_make_30_seconds) {
    Stage s;
    REQUIRE(s.playPausedAt({kClip}, 42.5));
    s.mark();
    for (int i = 0; i < 3; ++i) {
        if (i) s.run(100);
        s.app.skip(10);
    }
    CHECK_NEAR(s.app.displayPosition(), 72.5, 1e-6);
    CHECK(s.settle());
    CHECK_NEAR(s.app.player().position, 72.5, kFrame);
    CHECK_NEAR(s.last("seek").number("target"), 72.5, 0.001);
    CHECK_EQ(s.last("seek").field("exact"), std::string("1"));
}

TEST(a_tap_while_playing_keeps_it_playing) {
    Stage s;
    REQUIRE(s.play({kClip}));
    s.run(300);
    const double before = s.app.displayPosition();
    s.app.skip(10);
    CHECK_NEAR(s.app.displayPosition(), before + 10, 1e-6);
    s.run(1000);
    CHECK(!s.app.player().paused);
    CHECK(s.app.displayPosition() > before + 10.3 && s.app.displayPosition() < before + 11.2);
}

TEST(a_tap_at_the_start_stops_at_0) {
    Stage s;
    REQUIRE(s.playPausedAt({kClip}, 4));
    s.mark();
    s.app.skip(-10);
    CHECK_NEAR(s.app.displayPosition(), 0, 1e-9);
    CHECK_EQ(s.last("skip").field("hit"), std::string("start"));
    CHECK(s.settle());
    CHECK_NEAR(s.app.player().position, 0, 0.001);
    s.mark();
    s.app.skip(-10);
    s.run(100);
    CHECK_EQ(s.count("seek"), size_t{0});                       // it is there already
    s.app.frameStep(true);
    CHECK(s.wait([&] { return s.app.player().position > 0.03; }));
    s.run(300);                                                 // else it would count as a held key
    s.app.skip(-10);                                            // one frame is not nothing
    CHECK(s.settle());
    CHECK_NEAR(s.app.player().position, 0, 0.001);
}

TEST(a_tap_at_the_end_holds_the_last_frame) {
    Stage s;
    REQUIRE(s.play({kShort, kOne}));
    s.mark();
    for (int i = 0; i < 8; ++i) {
        s.app.skip(10);
        s.run(100);
    }
    CHECK_EQ(s.last("skip").field("hit"), std::string("end"));
    s.run(1500);
    CHECK_EQ(s.count("play-index"), size_t{0});
    CHECK(s.app.player().atEnd);
    CHECK_NEAR(s.app.displayPosition(), 60, 0.1);
    s.app.skip(10);
    s.run(300);
    CHECK_EQ(s.count("play-index"), size_t{0});

    s.app.skip(-10);                                            // and it goes on from there
    CHECK_NEAR(s.app.displayPosition(), 50, 0.1);
    s.run(1200);
    CHECK(!s.app.player().atEnd);
    CHECK(s.app.displayPosition() > 50.4 && s.app.displayPosition() < 52);

    for (int i = 0; i < 3; ++i) s.app.skip(10);                 // Space at the end plays the next file
    CHECK(s.wait([&] { return s.app.player().atEnd; }));
    CHECK_EQ(s.count("play-index"), size_t{0});
    s.app.togglePlay();
    CHECK_EQ(s.playing(), size_t{1});
}

TEST(space_right_after_a_jump_to_the_end_plays_the_next_file) {
    Stage s;
    REQUIRE(s.playPausedAt({kShort, kClip}, 55));
    s.app.skip(10);
    s.app.togglePlay();                                         // the jump is still on its way
    CHECK_EQ(s.app.title(), std::wstring(L"h264 1080p 2min.mp4"));

    REQUIRE(s.playPausedAt({kShort, kClip}, 55));
    s.app.skip(10);
    CHECK(s.settle());
    s.app.skip(-10);
    s.app.togglePlay();                                         // on the way back it is an ordinary Space
    CHECK_EQ(s.app.title(), std::wstring(L"360p 60s.mp4"));
    s.run(700);
    CHECK(s.app.displayPosition() > 49.95 && s.app.displayPosition() < 52);
}

TEST(a_tap_stays_inside_the_ab_section) {
    Stage s;
    REQUIRE(s.playPausedAt({kClip}, 20));
    s.app.pressAb();
    CHECK(s.app.loop().stage() == AbLoop::Stage::ASet);
    CHECK(s.goTo(30));
    s.app.pressAb();
    CHECK(s.app.loop().active());
    CHECK_NEAR(s.app.displayPosition(), 20, 0.001);             // the section starts over at once
    CHECK(s.goTo(25));
    s.app.skip(10);
    CHECK_NEAR(s.app.displayPosition(), 29.96, 0.001);
    CHECK(s.settle());
    s.app.skip(-60);
    CHECK_NEAR(s.app.displayPosition(), 20, 0.001);
    CHECK(s.settle());
    CHECK_NEAR(s.app.player().position, 20, kFrame);
    s.app.pressAb();
    CHECK(s.app.loop().stage() == AbLoop::Stage::Off);
    s.app.skip(60);
    CHECK_NEAR(s.app.displayPosition(), 80, 0.001);
}

TEST(fifty_taps_in_both_directions_add_up) {
    Stage s;
    REQUIRE(s.playPausedAt({kLong}, 600));
    s.mark();
    std::mt19937 random(11);
    double wanted = 600;
    for (int i = 0; i < 50; ++i) {
        const double step = random() % 5 < 3 ? 10 : -10;
        s.app.skip(step);
        wanted += step;
        CHECK_NEAR(s.app.displayPosition(), wanted, 1e-6);
        s.run(15);
    }
    CHECK(s.settle());
    CHECK_NEAR(s.app.player().position, wanted, kFrame);
    CHECK_EQ(s.count("skip"), size_t{50});
    CHECK_EQ(s.last("seek").field("exact"), std::string("1"));
}

TEST(a_held_key_runs_and_stops_exactly) {
    Stage s;
    REQUIRE(s.playPausedAt({kLong}, 100));
    s.mark();
    constexpr int kTaps = 60;                                   // 2 s at 33 ms
    for (int i = 0; i < kTaps; ++i) {
        s.app.skip(10);
        s.run(33);
    }
    const std::vector<Line> held = s.lines("seek");
    CHECK(held.size() > 8);                                     // pictures on the way
    CHECK_EQ(std::count_if(held.begin() + 1, held.end(), [](const Line& l) { return l.field("exact") == "1"; }), std::ptrdiff_t{0});
    CHECK(s.settle());
    CHECK_NEAR(s.app.player().position, 100 + 10 * kTaps, kFrame);
    CHECK_EQ(s.last("seek").field("exact"), std::string("1"));
}

TEST(the_shown_position_never_goes_back_after_a_tap) {
    for (const char* clip : {kClip, kShort, kHeavy}) {
        Stage s;
        REQUIRE(s.play({clip}));
        for (int i = 0; i < 4; ++i) {
            s.run(400);
            s.mark();
            s.app.skip(10);
            const double target = s.app.displayPosition();
            s.run(700);
            CHECK_NEAR(*std::ranges::min_element(s.shown), target, 1e-6);
        }
    }
}

TEST(taps_while_a_file_opens_count_for_that_file_only) {
    Stage s;
    s.open({kHeavy, kClip});
    s.app.skip(10);
    s.app.skip(10);
    CHECK_NEAR(s.app.displayPosition(), 20, 1e-9);
    CHECK(s.wait([&] { return s.count("skip") == 1; }));
    CHECK_NEAR(s.last("skip").number("target"), 20, 0.1);
    s.run(800);
    CHECK(s.app.displayPosition() > 20 && s.app.displayPosition() < 22);

    s.mark();
    s.app.playIndex(0);
    s.app.skip(60);                                             // changes the mind before anything is open
    s.app.playIndex(1);
    CHECK_NEAR(s.app.displayPosition(), 0, 1e-9);
    CHECK(s.wait([&] { return s.count("restart") > 0; }));
    s.run(300);
    CHECK_EQ(s.count("skip"), size_t{0});
    CHECK(s.app.displayPosition() < 2);
}

// The film is not even in the list yet, but the window already shows the video view.
TEST(taps_count_while_a_chosen_folder_is_looked_up) {
    const SlowFolder folder;
    Stage s;
    s.mark();
    s.app.openPaths(folder.choice(), Open::PlayNow);
    if (!s.app.playlist().empty()) tooFast();
    for (int i = 0; i < 3; ++i) s.app.skip(10);
    CHECK(s.all & kPosition);
    CHECK_NEAR(s.app.displayPosition(), 30, 1e-9);
    CHECK(s.wait([&] { return s.count("skip") > 0; }, 30'000));
    s.run(300);
    CHECK_EQ(s.count("skip"), size_t{1});
    CHECK_NEAR(s.last("skip").number("target"), 30, 0.1);
    CHECK(s.app.displayPosition() >= 30);

    for (const bool otherFolder : {false, true}) {              // what was chosen instead starts at its beginning
        s.app.stop();
        s.mark();
        s.app.openPaths(folder.choice(), Open::PlayNow);
        if (!s.app.stopped() && s.count("load")) tooFast();
        s.app.skip(10);
        otherFolder ? s.open({"playlist"}) : s.app.playIndex(0);
        CHECK_NEAR(s.app.displayPosition(), 0, 1e-9);
        CHECK(s.wait([&] { return s.count("restart") > 0; }));
        s.run(500);
        CHECK_EQ(s.count("skip"), size_t{0});
    }
}

// Without a sound device the engine plays into nothing. In pause it then reports a moment before the place it has jumped to.
TEST(skips_in_a_paused_sound_file_add_up) {
    Stage s;
    for (const char* name : {"audio/pcm16.wav", "audio/pcm24-96k-71.wav", "audio/mp3.mp3"}) {
        for (const double speed : {1.0, 0.25, 4.0}) {
            REQUIRE(s.play({name}));
            s.app.setSpeed(speed);
            s.run(300);
            s.app.togglePlay();
            CHECK(s.settle());
            const double from = s.app.displayPosition();
            for (int i = 1; i <= 6; ++i) {
                s.app.skip(i % 2 ? 10 : -10);
                CHECK(s.settle());
                CHECK_NEAR(s.app.displayPosition(), i % 2 ? from + 10 : from, 1e-6);
            }
            s.app.togglePlay();
            CHECK(s.wait([&] { return s.app.displayPosition() > from + 0.3; }));       // and playing it moves again
        }
    }
}

TEST(a_file_of_unknown_length_can_be_skipped) {
    Stage s;
    for (const char* name : {"audio/truehd-51.thd"}) {          // with times; a_file_without_times_cannot_be_skipped has the other kind
        REQUIRE(s.play({name, kOne}));
        const size_t mine = s.playing();
        s.run(300);
        CHECK(s.app.player().duration < 0);
        s.mark();
        s.app.skip(2);
        CHECK(s.wait([&] { return s.count("restart") > 0; }));
        s.app.skip(60);                                         // far behind the end
        s.run(1500);
        CHECK_EQ(s.playing(), mine);
        CHECK(!s.app.stopped());
    }
}

// A bare stream of pictures has no times and the engine cannot jump in it. The player says so once, instead of "+10 s",
// and nothing else changes: the stream plays to its end and the next file follows.
TEST(a_file_without_times_cannot_be_skipped) {
    Stage s;
    REQUIRE(s.play({"odd/no duration.h264", kOne}));
    const size_t mine = s.playing();
    s.run(300);
    REQUIRE(!s.app.player().seekable);
    s.app.setSpeed(4);
    s.mark();
    for (const double delta : {10.0, 10.0, -10.0, 60.0}) s.app.skip(delta);
    s.app.previous();                                           // back to its start
    s.app.seekFraction(0.5, false);
    CHECK_EQ(s.count("cannot-skip"), size_t{1});                // once, not for every tap
    CHECK_EQ(s.count("skip"), size_t{0});
    CHECK_EQ(s.count("seek"), size_t{0});
    CHECK(s.app.displayPosition() < 3);
    for (int i = 0; i < 2; ++i) {                               // A-B would have to jump back at B
        s.app.pressAb();
        s.run(600);
    }
    CHECK_EQ(s.count("loop"), size_t{0});
    CHECK(s.wait([&] { return s.playing() != mine; }, 30'000));        // its end is not taken for the end of a skip
    CHECK_EQ(s.playing(), mine + 1);
    CHECK(!s.app.stopped());
}

// ---- the timeline and the A-B section ----------------------------------------------------------------------------

TEST(dragging_the_timeline_ends_exactly) {
    Stage s;
    REQUIRE(s.playPausedAt({kClip}, 5));
    s.mark();
    for (int i = 1; i <= 20; ++i) {
        s.app.seekFraction(i * 0.04, true);
        CHECK_NEAR(s.app.displayPosition(), i * 0.04 * 120, 0.001);
        s.run(16);
    }
    s.app.seekFraction(0.8, false);
    CHECK(s.settle());
    CHECK_NEAR(s.app.player().position, 96, kFrame);
    CHECK_EQ(s.last("seek").field("exact"), std::string("1"));
    s.app.seekFraction(7, false);
    CHECK_NEAR(s.app.displayPosition(), 119.96, 0.001);
}

TEST(only_the_section_repeats) {
    Stage s;
    REQUIRE(s.play({kClip}));
    s.app.setRepeat(RepeatMode::One);                           // the section comes first
    s.app.seekFraction(10 / 120.0, false);
    CHECK(s.settle());
    s.app.pressAb();
    s.run(700);
    s.app.pressAb();
    REQUIRE(s.app.loop().active());
    const double a = *s.app.loop().a(), b = *s.app.loop().b();
    s.run(100);
    s.mark();
    s.run(3000);
    CHECK(*std::ranges::min_element(s.shown) >= a - kFrame);
    CHECK(*std::ranges::max_element(s.shown) <= b + kFrame);
    CHECK(timesItWentBack(s.shown, 0.1) >= 3);

    s.app.dragMarker(false, (a + 0.3) / 120);                   // B moves in front of the picture on show
    s.run(1500);
    s.mark();
    s.run(800);
    CHECK(*std::ranges::max_element(s.shown) <= *s.app.loop().b() + kFrame);
    s.app.dragMarker(true, 60.0 / 120);                         // A cannot pass B
    CHECK(*s.app.loop().a() < *s.app.loop().b());
    s.app.clearAb();
    s.run(1500);
    CHECK(s.app.displayPosition() > a + 1);
}

TEST(a_section_up_to_the_end_repeats) {
    Stage s;
    REQUIRE(s.play({kOne, kTwo}));
    s.app.seekFraction(0.5, false);
    CHECK(s.settle());
    s.app.pressAb();
    s.run(900);
    s.app.pressAb();
    REQUIRE(s.app.loop().active());
    s.app.dragMarker(false, 1);
    s.mark();
    s.run(4000);
    CHECK_EQ(s.count("play-index"), size_t{0});
    CHECK(timesItWentBack(s.shown, 0.5) >= 1);
}

TEST(space_at_the_end_of_a_section_stays_in_it) {
    for (const bool playing : {false, true}) {
        Stage s;
        REQUIRE(s.playPausedAt({kShort, kOne}, 50));
        s.app.pressAb();
        CHECK(s.goTo(55));
        s.app.pressAb();
        REQUIRE(s.app.loop().active());
        s.app.dragMarker(false, 1);
        if (playing) s.app.togglePlay();
        CHECK(s.settle());
        s.mark();
        s.app.skip(10);
        if (!playing) CHECK(s.settle());
        s.app.togglePlay();                                     // pauses, or goes on from A
        CHECK_EQ(s.playing(), size_t{0});
        CHECK(s.app.loop().active());
        CHECK(s.wait([&] { return s.app.player().paused == playing; }, 1000));
        if (!playing) CHECK(s.wait([&] { return s.app.player().position < 52; }, 2000));
        CHECK_EQ(s.count("play-index"), size_t{0});
    }
}

TEST(too_short_a_section_is_refused) {
    Stage s;
    REQUIRE(s.playPausedAt({kClip}, 10));
    s.app.pressAb();
    s.app.pressAb();
    CHECK(s.app.loop().stage() == AbLoop::Stage::ASet);
    s.app.skip(60);                                             // A alone holds nobody back
    CHECK_NEAR(s.app.displayPosition(), 70, 0.001);
    s.app.playIndex(0);
    CHECK(s.app.loop().stage() == AbLoop::Stage::Off);
}

// ---- the playlist ------------------------------------------------------------------------------------------------

TEST(a_frame_step_means_nothing_to_a_sound_file) {
    Stage s;
    REQUIRE(s.play({"audio/mp3.mp3", kOne}));
    for (const bool forward : {true, false}) s.app.frameStep(forward);
    s.run(200);
    CHECK(!s.app.player().paused);
    s.app.togglePlay();                                         // one press is enough
    CHECK(s.wait([&] { return s.app.player().paused; }, 1000));
    s.app.togglePlay();
    s.app.frameStep(true);
    s.app.seekFraction(1 - 1 / s.app.player().duration, false);
    CHECK(s.wait([&] { return s.playing() == 1; }, 5000));
}

TEST(files_play_one_after_the_other_and_then_stop) {
    Stage s;
    s.mark();
    s.open({kOne, kTwo, kTen});
    CHECK(!s.app.stopped());
    CHECK_EQ(s.app.title(), std::wstring(L"clip 1.mp4"));
    CHECK(s.wait([&] { return s.app.stopped(); }, 15'000));
    std::vector<std::string> order;
    for (const Line& line : s.lines("load")) order.push_back(line.field("file"));
    CHECK(order == (std::vector<std::string>{"clip 1.mp4", "clip 2.mp4", "clip 10.mp4"}));
    CHECK_EQ(s.app.title(), std::wstring(L"Atom Player"));
    CHECK_NEAR(s.app.playlist().at(1).duration, 3, 0.1);
    s.app.togglePlay();
    CHECK_EQ(s.playing(), size_t{0});
}

TEST(repeat_modes) {
    Stage s;
    s.app.setRepeat(RepeatMode::One);
    REQUIRE(s.play({kOne, kTwo}));
    s.mark();
    s.run(4500);
    CHECK_EQ(s.count("play-index"), size_t{0});
    CHECK_EQ(timesItWentBack(s.shown, 1), 1);
    s.app.next();                                               // the button still goes on
    CHECK_EQ(s.playing(), size_t{1});
    s.app.cycleRepeat();
    CHECK(s.app.playlist().repeat() == RepeatMode::All);
    CHECK(s.wait([&] { return s.playing() == 0; }, 6000));
    s.app.cycleRepeat();
    CHECK(s.app.playlist().repeat() == RepeatMode::Off);
}

TEST(next_and_previous) {
    Stage s;
    REQUIRE(s.play({kShort, kClip}));
    s.app.previous();
    CHECK_EQ(s.playing(), size_t{0});
    s.mark();
    s.app.next();
    CHECK_EQ(s.playing(), size_t{1});
    s.app.next();                                               // there is none
    CHECK_EQ(s.playing(), size_t{1});
    CHECK(s.wait([&] { return s.count("restart") > 0; }));
    s.mark();
    s.app.skip(10);
    s.app.previous();                                           // more than 3 s in: to the start
    CHECK_NEAR(s.app.displayPosition(), 0, 1e-9);
    s.run(500);
    CHECK_EQ(s.count("play-index"), size_t{0});
    s.app.previous();
    CHECK_EQ(s.playing(), size_t{0});
}

TEST(after_the_repetition_the_end_is_an_end_again) {
    Stage s;
    s.app.setRepeat(RepeatMode::One);
    REQUIRE(s.play({kOne, kTwo}));
    s.app.skip(60);                                             // "End", and the engine starts over
    CHECK(s.wait([&] { return !s.app.nextTimerMs() && s.app.player().position < 1; }));
    s.mark();
    s.app.setRepeat(RepeatMode::Off);
    CHECK(s.wait([&] { return s.playing() == 1; }, 6000));

    REQUIRE(s.play({kShort, kOne}));
    const size_t first = s.playing();
    s.app.seekFraction(58 / 60.0, false);
    CHECK(s.settle());
    s.app.pressAb();
    s.run(600);
    s.app.pressAb();
    REQUIRE(s.app.loop().active());
    s.app.dragMarker(false, 1);
    s.app.skip(10);
    CHECK(s.wait([&] { return !s.app.nextTimerMs() && s.app.player().position < 59; }));
    s.app.clearAb();
    CHECK(s.wait([&] { return s.playing() == first + 1; }, 6000));
}

TEST(broken_files_are_marked_and_left_out) {
    Stage s;
    s.mark();
    s.open({kZero, kText, kNoise, kShort});
    CHECK(s.wait([&] { return s.app.player().loaded; }));
    CHECK_EQ(s.playing(), size_t{3});
    CHECK_EQ(s.count("load"), size_t{4});
    CHECK_EQ(s.count("failed"), size_t{3});
    for (size_t i = 0; i < 3; ++i) {
        CHECK(s.app.playlist().at(i).failed);
        CHECK(!s.app.playlist().at(i).failure.empty());
    }
    CHECK(!s.app.playlist().at(3).failed);
}

TEST(a_list_of_broken_files_comes_to_rest) {
    Stage s;
    s.app.setRepeat(RepeatMode::All);
    s.mark();
    s.open({kZero, kText, kNoise});
    CHECK(!s.app.stopped());
    CHECK(s.wait([&] { return s.app.stopped(); }));
    CHECK_EQ(s.count("load"), size_t{3});
    s.app.togglePlay();                                         // one more round for every Space
    CHECK(!s.app.stopped());
    CHECK(s.wait([&] { return s.app.stopped(); }));
    CHECK_EQ(s.count("load"), size_t{6});
    s.run(200);
    const double before = processSeconds();
    s.run(1000);
    CHECK(processSeconds() - before < 0.03);
    CHECK_EQ(s.count("load"), size_t{6});
}

TEST(files_without_anything_to_hear_do_not_spin) {
    const stage::fs::path click = stage::scratch() / "click.wav";
    {
        std::ofstream file(click, std::ios::binary);            // two samples
        file.write("RIFF\x28\0\0\0WAVEfmt \x10\0\0\0\1\0\1\0\x40\x1F\0\0\x80\x3E\0\0\2\0\x10\0data\4\0\0\0\0\0\0\0", 48);
    }
    Stage s;
    s.app.setRepeat(RepeatMode::All);
    s.mark();
    s.app.openPaths({click.wstring(), click.wstring()}, Open::PlayNow);
    CHECK(s.wait([&] { return s.app.stopped(); }));
    s.run(300);
    std::printf("  %zu loads\n", s.count("load"));
    CHECK(s.count("load") <= 4);
    CHECK(s.app.stopped());
}

TEST(removing_the_current_file_plays_what_takes_its_place) {
    Stage s;
    REQUIRE(s.play({kShort, kClip, kOne}));
    s.app.removeItems({0});
    CHECK_EQ(s.app.playlist().size(), size_t{2});
    CHECK_EQ(s.playing(), size_t{0});
    CHECK_EQ(s.app.title(), std::wstring(L"h264 1080p 2min.mp4"));
    CHECK(s.wait([&] { return s.app.player().loaded; }));
    s.mark();
    s.app.removeItems({1, 1, 99});                              // another one: the film goes on
    s.run(300);
    CHECK_EQ(s.count("play-index"), size_t{0});
    CHECK_EQ(s.app.playlist().size(), size_t{1});
    CHECK(!s.app.stopped());
    s.app.removeItems({0});
    CHECK(s.app.stopped());
    CHECK(s.app.playlist().empty());
    s.app.togglePlay();
    CHECK(s.app.stopped());
}

TEST(clearing_the_list_stops) {
    Stage s;
    REQUIRE(s.play({kShort, kClip}));
    s.app.clearPlaylist();
    CHECK(s.app.stopped());
    CHECK_EQ(s.app.title(), std::wstring(L"Atom Player"));
    s.run(200);
    CHECK(!s.app.player().loaded);
}

// ---- opening -----------------------------------------------------------------------------------------------------

TEST(folders_open_in_explorer_order) {
    Stage s;
    s.open({"playlist"});
    CHECK(s.wait([&] { return s.app.playlist().size() == 4; }));
    const wchar_t* order[] = {L"clip 1.mp4", L"clip 2.mp4", L"clip 10.mp4", L"clip 3.mp4"};
    for (size_t i = 0; i < 4; ++i) CHECK_EQ(s.app.playlist().at(i).title, std::wstring(order[i]));
    s.open({kShort}, Open::Append);
    s.app.openPaths({Stage::clip(kClip)}, Open::Append, 1);
    CHECK(s.wait([&] { return s.app.playlist().size() == 6; }));
    CHECK_EQ(s.app.playlist().at(1).title, std::wstring(L"h264 1080p 2min.mp4"));
    CHECK_EQ(s.playing(), size_t{0});
}

TEST(a_huge_folder_does_not_hold_the_window) {
    const stage::fs::path root = stage::scratch() / "huge";
    constexpr int kFolders = 2500;
    for (int i = 0; i < kFolders; ++i) {
        const stage::fs::path folder = root / std::to_wstring(i);
        stage::fs::create_directories(folder);
        std::ofstream(folder / "a.mp4");
    }
    {
        Stage s;
        REQUIRE(s.play({kShort, kOne}));
        const double begin = log::nowMs();
        s.app.openPaths({root.wstring()}, Open::Append, 1);
        const double held = log::nowMs() - begin;
        const bool late = s.app.playlist().size() == 2;
        s.open({kTwo}, Open::Append);                           // keeps its turn
        CHECK(s.wait([&] { return s.app.playlist().size() == 3 + kFolders; }, 30'000));
        std::printf("  %d folders: held the window for %.0f ms%s, ready after %.0f ms\n", kFolders, held, late ? "" : " (all of it)", log::nowMs() - begin);
        CHECK(held < 120);
        const Playlist& list = s.app.playlist();
        REQUIRE(list.size() == 3 + kFolders);
        CHECK_EQ(list.at(1).path, (root / "0" / "a.mp4").wstring());
        CHECK_EQ(list.at(kFolders).path, (root / std::to_wstring(kFolders - 1) / "a.mp4").wstring());
        CHECK_EQ(list.at(kFolders + 1).title, std::wstring(L"clip 1.mp4"));
        CHECK_EQ(list.at(kFolders + 2).title, std::wstring(L"clip 2.mp4"));
        CHECK_EQ(s.playing(), size_t{0});
    }
    stage::fs::remove_all(root);
}

TEST(a_file_to_play_does_not_wait_for_a_slow_folder) {
    const stage::fs::path root = stage::scratch() / "slow";
    for (int i = 0; i < 2500; ++i) stage::fs::create_directories(root / std::to_wstring(i));
    std::ofstream(root / "late.mp4");
    bool late;
    {
        Stage s;
        s.app.openPaths({root.wstring()}, Open::PlayNow);
        CHECK(!s.app.stopped());                                // chosen, even if nothing is known about it yet
        late = s.app.playlist().empty();
        s.open({kShort});
        CHECK(s.wait([&] { return s.app.player().loaded; }));
        CHECK(s.wait([&] { return s.app.playlist().size() == 2; }, 30'000));
        s.run(200);
        CHECK_EQ(s.app.title(), std::wstring(L"360p 60s.mp4")); // what was asked for last goes on
    }
    stage::fs::remove_all(root);
    if (!late) tooFast();
}

TEST(a_film_can_be_paused_while_a_slow_folder_is_looked_up) {
    const SlowFolder folder;
    Stage s;
    REQUIRE(s.play({kClip}));
    s.app.openPaths(folder.choice(), Open::PlayNow);
    s.app.togglePlay();
    s.app.skip(10);
    CHECK(s.app.displayPosition() >= 10);                       // the keys still belong to it
    CHECK(s.wait([&] { return s.app.player().paused; }, 100) || s.app.playlist().size() > 1);
    if (s.app.playlist().size() > 1) tooFast();
}

TEST(a_folder_without_media_is_answered) {
    const stage::fs::path empty = stage::scratch() / "empty";
    stage::fs::create_directories(empty);
    Stage s;
    s.app.openPaths({empty.wstring()}, Open::Append);
    CHECK(!s.wait([&] { return (s.all & kNotice) != 0; }, 300));
    s.app.openPaths({empty.wstring()}, Open::PlayNow);
    CHECK(s.wait([&] { return (s.all & kNotice) != 0; }));
    CHECK(s.app.stopped());
}

TEST(hostile_paths_are_refused) {
    Stage s;
    s.app.openPaths({L"", L"http://127.0.0.1/a.mp4", L"\\\\.\\PhysicalDrive0", L"\\\\.\\pipe\\x", L"\\\\?\\GLOBALROOT\\Device\\x", L"file://C:/a.mp4",
                     L"nul", L"con", std::wstring(40'000, L'a'), L"concat:C:\\a.mp4|C:\\b.mp4"}, Open::PlayNow);
    s.run(300);
    for (size_t i = 0; i < s.app.playlist().size(); ++i) std::printf("  accepted: %s\n", toUtf8(s.app.playlist().at(i).path).c_str());
    CHECK(s.app.playlist().empty());
    CHECK(s.app.stopped());
    CHECK_EQ(s.count("load"), size_t{0});

    s.app.openPaths(std::vector<std::wstring>(30'000, Stage::clip(kOne)), Open::Append);
    CHECK(s.wait([&] { return !s.app.playlist().empty(); }));
    CHECK(s.app.playlist().size() <= 10'000);
}

// The dialog may stay open while the playlist goes on.
TEST(chosen_subtitles_belong_to_their_video) {
    Stage s;
    REQUIRE(s.play({kOne, kTwo}));
    const uint32_t first = s.app.playlist().at(0).id;
    const std::vector<std::wstring> chosen{Stage::clip("subtitles/utf8.srt")};
    s.app.playIndex(1);
    CHECK(s.wait([&] { return s.app.player().loaded; }));
    s.mark();
    s.app.addSubtitles(first, {});                              // cancelled
    CHECK(s.app.notice().empty());
    s.app.addSubtitles(first, chosen);
    s.run(300);
    CHECK_EQ(s.count("subtitle"), size_t{0});
    CHECK(!s.app.notice().empty());
    s.app.addSubtitles(s.app.playlist().at(1).id, chosen);
    CHECK(s.wait([&] { return s.count("subtitle") == 1; }));
}

TEST(the_top_folder_of_a_share_may_be_opened) {
    const std::vector<std::wstring> shares{L"\\\\server\\films", L"\\\\server\\films\\"};
    CHECK(openablePaths(shares) == shares);                     // looks at the text only
    CHECK(openablePaths({L"\\\\server", L"\\\\server\\", L"\\\\server\\pipe", L"\\\\server\\mailslot", L"\\\\server\\IPC$", L"\\\\server@80\\films", L"\\\\.\\C:", L"\\\\?\\C:"}).empty());
}

TEST(a_refused_path_is_answered) {
    Stage s;
    s.app.openPaths({}, Open::PlayNow);                         // a dialog that was cancelled
    CHECK(s.app.notice().empty());
    s.app.openPaths({L"\\\\.\\PhysicalDrive0"}, Open::PlayNow);
    CHECK(s.all & kNotice);
    CHECK(!s.app.notice().empty());
    CHECK(s.app.stopped());
}

TEST(a_locked_file_is_explained_and_works_later) {
    const stage::fs::path copy = stage::scratch() / "locked.mp4";
    stage::fs::copy_file(Stage::clip(kOne), copy, stage::fs::copy_options::overwrite_existing);
    const HANDLE lock = CreateFileW(copy.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(lock != INVALID_HANDLE_VALUE);
    {
        Stage s;
        s.app.openPaths({copy.wstring()}, Open::PlayNow);
        CHECK(s.wait([&] { return s.app.stopped(); }));
        CloseHandle(lock);
        REQUIRE(s.app.playlist().size() == 1);
        std::printf("  it says: %s\n", toUtf8(s.app.playlist().at(0).failure).c_str());
        CHECK(!s.app.playlist().at(0).failure.empty());
        s.app.playIndex(0);                                     // now it works, and the mark goes away
        CHECK(s.wait([&] { return s.app.player().loaded; }));
        CHECK(!s.app.playlist().at(0).failed);
        CHECK(s.app.playlist().at(0).failure.empty());
    }
    stage::fs::remove(copy);
}

// ---- sound, picture, subtitles -----------------------------------------------------------------------------------

TEST(volume_goes_in_steps_from_0_to_200) {
    Stage s;
    s.app.setVolume(100);
    s.mark();
    s.app.changeVolume(5);
    CHECK_EQ(s.app.audio().volume, 105);
    for (int i = 0; i < 25; ++i) s.app.changeVolume(5);
    CHECK_EQ(s.app.audio().volume, 200);
    CHECK_EQ(s.count("volume"), size_t{20});                    // nothing to say beyond the end
    for (int i = 0; i < 50; ++i) s.app.changeVolume(-5);
    CHECK_EQ(s.app.audio().volume, 0);
    s.app.toggleMute();
    CHECK(s.app.muted());
    s.app.changeVolume(5);
    CHECK(!s.app.muted());
    CHECK_EQ(s.last("volume").text, std::string("volume value=5 muted=0"));
    s.app.setVolume(100);
}

TEST(what_belongs_to_a_file_ends_with_it) {
    Stage s;
    REQUIRE(s.play({kClip, kShort}));
    s.app.setEffects({.picture = {.brightness = 10}, .rotation = 90, .mirrorH = true, .crop = {.left = 0.1}, .aspect = "4:3", .subtitleDelay = 0.5, .subtitleScale = 1.5});
    s.app.setSpeed(2);
    s.app.pressAb();
    CHECK(s.wait([&] { return s.app.player().speed == 2; }));
    s.app.next();
    CHECK(s.wait([&] { return s.app.player().loaded; }));
    const VideoEffects& now = s.app.effects();
    CHECK_EQ(now.picture.brightness, 10);                       // these two last
    CHECK_NEAR(now.subtitleScale, 1.5, 0);
    CHECK_EQ(now.rotation, 0);
    CHECK(!now.mirrorH);
    CHECK(now.crop == CropSettings{});
    CHECK(now.aspect.empty());
    CHECK_NEAR(now.subtitleDelay, 0, 0);
    CHECK(s.app.loop().stage() == AbLoop::Stage::Off);
    CHECK(s.wait([&] { return s.app.player().speed == 1 && s.app.player().videoWidth == 640; }));
    s.app.rotateBy(-90);
    CHECK_EQ(s.app.effects().rotation, 270);
    CHECK(s.wait([&] { return s.app.player().videoWidth == 360; }));
    s.app.resetGeometry();
    s.app.resetPicture();
    CHECK_EQ(s.app.effects().rotation, 0);
    CHECK(s.app.effects().picture == PictureSettings{});
    CHECK_NEAR(s.app.effects().subtitleScale, 1.5, 0);
}

TEST(quick_presses_count_before_the_engine_answers) {
    Stage s;
    REQUIRE(s.play({"subtitles/many tracks.mkv"}));
    for (int i = 0; i < 4; ++i) s.app.togglePlay();
    for (int i = 0; i < 3; ++i) s.app.changeSpeed(1);
    s.mark();
    for (int i = 0; i < 4; ++i) s.app.cycleSubtitle();
    std::set<std::string> ids;
    for (const Line& line : s.lines("subtitle")) ids.insert(line.field("id"));
    CHECK(ids == (std::set<std::string>{"0", "1", "2", "3"}));
    s.run(300);
    CHECK(!s.app.player().paused);
    CHECK_NEAR(s.app.player().speed, 1.3, 1e-6);
    s.app.setSpeed(99);
    for (int i = 0; i < 60; ++i) s.app.changeSpeed(-1);
    CHECK(s.wait([&] { return s.app.player().speed == 0.25; }));
}

TEST(subtitles_join_their_video) {
    Stage s;
    const auto subtitles = [&s] {
        return std::ranges::count_if(s.app.player().tracks, [](const Track& t) { return t.type == TrackType::Subtitle && t.external; });
    };
    s.open({"subtitles/no match.mkv", "subtitles/utf8.srt"});   // dropped together
    CHECK(s.wait([&] { return subtitles() == 1; }));
    CHECK_EQ(s.app.playlist().size(), size_t{1});
    s.mark();
    s.open({"subtitles/captions.vtt"});                         // later, on its own: nothing starts over
    CHECK(s.wait([&] { return subtitles() == 2; }));
    CHECK_EQ(s.count("load"), size_t{0});
    s.app.addSubtitle(Stage::clip("subtitles/styled red.ass"));
    CHECK(s.wait([&] { return subtitles() == 3; }));
    for (int i = 0; i < 3; ++i) s.app.nudgeSubtitle(0.05);
    CHECK_EQ(s.last("subtitle").field("delay"), std::string("0.150"));
    s.app.stop();
    s.open({"subtitles/utf16.srt"});                            // without a video there is nothing to do
    s.run(100);
    CHECK(s.app.stopped());
    CHECK_EQ(s.app.playlist().size(), size_t{1});
}

// The engine once added such a subtitle to the next file and then hung for good.
TEST(a_subtitle_on_its_way_never_reaches_the_next_file) {
    Stage s;
    REQUIRE(s.play({kOne, kClip, kTwo}));
    std::mt19937 random(5);
    for (int round = 0; round < 80; ++round) {
        s.mark();
        s.app.playIndex(0);
        REQUIRE(s.wait([&] { return s.count("restart") > 0; }));
        s.open({"subtitles/utf8.srt"});
        s.app.seekFraction(0.75, false);
        s.run(random() % 25);
        s.app.playIndex(1);
        s.run(random() % 20);
        s.mark();
        s.app.playIndex(2);
        REQUIRE(s.wait([&] { return s.count("restart") > 0; }));
        REQUIRE(std::ranges::none_of(s.app.player().tracks, &Track::external));
    }
}

// ---- messages and the picture ------------------------------------------------------------------------------------

namespace {
using Kind = Message::Kind;

std::wstring words(const std::vector<Message>& messages) {
    std::wstring all;
    for (const Message& m : messages) all += (all.empty() ? L"" : L" | ") + m.text + (m.detail.empty() ? L"" : L" (" + m.detail + L")");
    return all;
}
}  // namespace

TEST(messages_keep_their_words) {               // those of 1.0.0
    Stage s;
    App& app = s.app;
    s.mark();
    app.changeVolume(5);
    app.setRepeat(RepeatMode::Off);
    CHECK(s.messages.empty());                                  // nothing is open, so there is nothing to say it over
    REQUIRE(s.play({"subtitles/many tracks.mkv"}));
    app.togglePlay();
    s.run(100);
    const auto change = [&app](auto edit) {
        VideoEffects fx = app.effects();
        edit(fx);
        app.setEffects(fx);
    };
    const struct { std::function<void()> act; Kind kind; const wchar_t* text; } cases[] = {
        {[&] { app.setVolume(100), app.changeVolume(5); }, Kind::Volume, L"Volume 105 %"},
        {[&] { app.toggleMute(); }, Kind::Muted, L"Sound off"},
        {[&] { app.toggleMute(); }, Kind::Volume, L"Volume 105 %"},
        {[&] { app.changeSpeed(1); }, Kind::Speed, L"Speed 1.1\u00D7"},
        {[&] { app.setSpeed(1); }, Kind::Speed, L"Speed 1\u00D7"},
        {[&] { app.cycleRepeat(); }, Kind::Repeat, L"Repeat: this file"},
        {[&] { app.cycleRepeat(); }, Kind::Repeat, L"Repeat: whole playlist"},
        {[&] { app.cycleRepeat(); }, Kind::Repeat, L"Repeat: off"},
        {[&] { change([](VideoEffects& fx) { fx.picture.brightness = 10; }); }, Kind::Picture, L"Brightness +10"},
        {[&] { change([](VideoEffects& fx) { fx.picture.hue = -20; }); }, Kind::Picture, L"Hue \u221220"},
        {[&] { app.resetPicture(); }, Kind::Picture, L"Picture: original"},
        {[&] { app.rotateBy(-90); }, Kind::Picture, L"Rotation 270\u00B0"},
        {[&] { change([](VideoEffects& fx) { fx.mirrorH = true; }); }, Kind::Picture, L"Mirrored horizontally"},
        {[&] { change([](VideoEffects& fx) { fx.mirrorV = true; }); }, Kind::Picture, L"Mirrored both ways"},
        {[&] { change([](VideoEffects& fx) { fx.mirrorH = false; }); }, Kind::Picture, L"Mirrored vertically"},
        {[&] { change([](VideoEffects& fx) { fx.mirrorV = false; }); }, Kind::Picture, L"Not mirrored"},
        {[&] { change([](VideoEffects& fx) { fx.crop.left = 0.1; }); }, Kind::Picture, L"Crop left 10 %"},
        {[&] { change([](VideoEffects& fx) { fx.crop = {}; }); }, Kind::Picture, L"Not cropped"},
        {[&] { change([](VideoEffects& fx) { fx.aspect = "4:3"; }); }, Kind::Picture, L"Aspect ratio: 4:3"},
        {[&] { change([](VideoEffects& fx) { fx.aspect = ""; }); }, Kind::Picture, L"Aspect ratio: original"},
        {[&] { app.nudgeSubtitle(0.05); }, Kind::Track, L"Subtitle timing +50 ms"},
        {[&] { change([](VideoEffects& fx) { fx.subtitleScale = 1.1; }); }, Kind::Track, L"Subtitle size 110 %"},
        {[&] { app.selectTrack(TrackType::Subtitle, 0); }, Kind::Track, L"Subtitles: off"},
        {[&] { app.selectTrack(TrackType::Audio, 0); }, Kind::Track, L"Audio: off"},
        {[&] { app.clearAb(); }, Kind::Loop, nullptr},          // there is none
        {[&] { app.addSubtitle(L"http://127.0.0.1/a.srt"); }, Kind::Warning, nullptr},      // refused in the notice window
    };
    unsigned serial = app.message().serial;
    for (const auto& [act, kind, text] : cases) {
        s.mark();
        act();
        if (!text) {
            CHECK(s.messages.empty());
            continue;
        }
        REQUIRE(!s.messages.empty());
        const Message& said = s.messages.back();
        CHECK_EQ(said.text, std::wstring(text));
        CHECK_EQ(static_cast<int>(said.kind), static_cast<int>(kind));
        CHECK(said.detail.empty());
        CHECK_EQ(said.ms, 1200);
        CHECK(said.serial > serial);
        serial = said.serial;
    }
    change([](VideoEffects& fx) { fx.subtitleScale = 1; });
    app.setVolume(100);

    REQUIRE(s.play({kShort}));
    s.app.togglePlay();
    s.mark();
    REQUIRE(s.goTo(12));
    app.pressAb();
    app.pressAb();
    app.skip(10);
    app.pressAb();
    app.pressAb();
    app.cycleSubtitle();
    CHECK_EQ(words(s.messages), std::wstring(L"A-B repeat from 00:12 | A-B repeat: this section is too short | +10 s (00:22 / 01:00) | "
                                             L"A-B repeat: 00:12 \u2013 00:22 | A-B repeat: off | No subtitles"));
    s.mark();
    app.addSubtitle(Stage::clip("subtitles/utf8.srt"));
    REQUIRE(s.wait([&] { return !s.messages.empty(); }, 3000));
    CHECK_EQ(words(s.messages), std::wstring(L"Subtitles: utf8.srt"));

    s.mark();
    app.openPaths({Stage::clip(kNoise), Stage::clip(kOne)}, Open::PlayNow);
    REQUIRE(s.wait([&] { return !s.messages.empty(); }));
    CHECK_EQ(words(s.messages), std::wstring(L"Skipped noise.mkv: it cannot be played"));
    CHECK_EQ(s.messages.back().ms, 3000);
    CHECK(s.messages.back().kind == Kind::Warning);
}

TEST(quick_taps_add_up_in_the_message) {
    Stage s;
    REQUIRE(s.playPausedAt({kClip}, 60));
    s.mark();
    for (int i = 0; i < 3; ++i) s.app.skip(10);
    CHECK_EQ(words(s.messages), std::wstring(L"+10 s (01:10 / 02:00) | +20 s (01:20 / 02:00) | +30 s (01:30 / 02:00)"));
    CHECK(s.messages.back().kind == Kind::Forward);
    CHECK_EQ(s.messages.back().serial, s.messages.front().serial + 2);
    CHECK_EQ(s.all, static_cast<uint32_t>(kPosition | kMessage));       // nothing else has to be drawn for a tap
    CHECK_EQ(s.shown.size(), size_t{3});
    s.mark();
    s.app.skip(-10);                                            // the other way it starts from anew
    s.app.skip(-60);
    CHECK_EQ(words(s.messages), std::wstring(L"\u221210 s (01:20 / 02:00) | \u221270 s (00:20 / 02:00)"));
    CHECK(s.messages.back().kind == Kind::Back);
    s.mark();
    s.app.skip(-60);
    CHECK_EQ(words(s.messages), std::wstring(L"Start (00:00 / 02:00)"));
    CHECK(s.messages.back().kind == Kind::Start);
    REQUIRE(s.settle());
    s.run(1300);                                                // longer than a message stays
    s.mark();
    s.app.skip(10);
    CHECK_EQ(words(s.messages), std::wstring(L"+10 s (00:10 / 02:00)"));
    for (int i = 0; i < 3; ++i) s.app.skip(60);
    CHECK_EQ(words({s.messages.back()}), std::wstring(L"End (01:59 / 02:00)"));       // the last frame lies before the end
    CHECK(s.messages.back().kind == Kind::End);
}

TEST(a_sound_file_has_messages_too) {
    Stage s;
    REQUIRE(s.play({"audio/mp3.mp3"}));
    CHECK(!s.app.player().hasVideo);
    s.mark();
    s.app.changeVolume(-5);
    s.app.skip(1);
    REQUIRE(s.messages.size() == 2);
    CHECK_EQ(s.messages[0].text, std::wstring(L"Volume 95 %"));
    CHECK_EQ(s.messages[1].text, std::wstring(L"+1 s"));
    s.app.changeVolume(5);
}

TEST(the_chain_reaches_the_app_without_a_file) {
    Stage s(Drawing::Composition);
    CHECK(!s.app.pictureChain());
    REQUIRE(s.wait([&] { return (s.all & kPictureChain) != 0; }));
    IDXGISwapChain* const chain = s.app.pictureChain();
    CHECK(chain != nullptr);
    CHECK(s.app.stopped());
    CHECK(s.app.drawing() == Drawing::Composition);
    const auto is = [&s](LONG width, LONG height) { return s.app.pictureSize().cx == width && s.app.pictureSize().cy == height; };
    CHECK(is(480, 270));
    s.mark();
    s.app.setPictureSize({320, 200});
    CHECK(s.wait([&] { return (s.all & kPictureChain) != 0 && is(320, 200); }, 3000));
    s.mark();
    if (Stage::hasClips()) {
        CHECK(s.play({kShort}));
        s.app.stop();
        CHECK(s.play({"audio/mp3.mp3", kOne}));
    }
    CHECK(!(s.all & kPictureChain));                            // files come and go, the chain stays
    CHECK(s.app.pictureChain() == chain);

    Stage other(Drawing::Window);
    REQUIRE(other.wait([&] { return other.count("engine-ready") > 0; }));
    CHECK(!other.app.pictureChain());
    CHECK(other.app.drawing() == Drawing::Window);
}

// ---- settings, start and end -------------------------------------------------------------------------------------

TEST(settings_are_kept_and_say_nothing_about_files) {
    const auto content = [] {
        std::ifstream file(settingsFile(), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    {
        Stage s;
        REQUIRE(s.play({kShort}));
        s.app.setVolume(65);
        const std::string before = content();
        CHECK(s.wait([&] { return content() != before; }, 5000));       // a few seconds later
        CHECK(!s.app.nextTimerMs());
        s.app.setVolume(170);
        s.app.setAutoUpdate(false);
    }
    CHECK(content().find("360p") == std::string::npos);
    CHECK(content().find("oracle") == std::string::npos);
    Stage s;
    CHECK_EQ(s.app.audio().volume, 100);                        // never loud at the start
    CHECK(!s.app.settings().autoUpdate);
    CHECK(s.app.playlist().empty());
    s.app.setAutoUpdate(true);
}

TEST(it_ends_quickly_and_nothing_works_afterwards) {
    Stage s;
    REQUIRE(s.play({kHeavy, kShort}));
    for (int i = 0; i < 5; ++i) s.app.skip(10);
    const double ms = s.shutDown();
    std::printf("  shutdown: %.0f ms\n", ms);
    CHECK(ms < 1000);
    s.app.skip(10);                                             // a command that was still waiting for its file dialog
    s.app.togglePlay();
    s.open({kShort});
    s.app.next();
    s.app.onTimer();
    s.app.onPlayerMessage();
    CHECK(!s.app.player().loaded);
}

TEST(without_an_engine_the_player_says_so) {
    Stage::clip(kShort);                                        // the copy needs some
    const stage::fs::path folder = stage::scratch() / "no engine", program = folder / "app_tests.exe";
    stage::fs::create_directories(folder);
    wchar_t exe[1024];
    GetModuleFileNameW(nullptr, exe, 1024);
    stage::fs::copy_file(exe, program, stage::fs::copy_options::overwrite_existing);
    std::wstring line = L"\"" + program.wstring() + L"\" --no-engine";
    STARTUPINFOW startup{sizeof startup};
    PROCESS_INFORMATION process{};
    std::fflush(stdout);
    REQUIRE(CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process));
    if (WaitForSingleObject(process.hProcess, 20'000) == WAIT_TIMEOUT) TerminateProcess(process.hProcess, 2);
    WaitForSingleObject(process.hProcess, 2000);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    CHECK_EQ(code, DWORD{0});
    stage::fs::remove_all(folder);
}

static int withoutEngine() {
    Stage s;
    s.open({kShort, kOne});
    s.app.setRepeat(RepeatMode::All);
    CHECK(s.wait([&] { return !s.app.notice().empty(); }));
    CHECK(s.all & kNotice);
    CHECK(s.app.stopped());
    CHECK_EQ(s.app.playlist().size(), size_t{2});
    CHECK_EQ(s.count("engine-failed"), size_t{1});
    std::printf("  it says: %s\n", toUtf8(s.app.notice()).c_str());
    s.mark();
    s.app.togglePlay();                                         // it says so again, and stays usable
    CHECK(s.all & kNotice);
    CHECK(s.app.stopped());
    CHECK_EQ(s.count("load"), size_t{0});
    s.app.skip(10);
    s.app.removeItems({0});
    CHECK_EQ(s.app.playlist().size(), size_t{1});
    return atom::test::failures;
}

// ---- everything at once ------------------------------------------------------------------------------------------

TEST(three_hundred_random_actions) {
    Stage s;
    REQUIRE(s.play({kShort, kClip, kOne, kZero, "audio/mp3.mp3", "subtitles/many tracks.mkv"}));
    std::mt19937 random(2026);
    const auto upTo = [&random](int n) { return static_cast<int>(random() % n); };
    App& app = s.app;
    const std::function<void()> actions[] = {
        [&] { app.skip(10); }, [&] { app.skip(-10); }, [&] { app.skip(upTo(2) ? 60 : -60); }, [&] { app.skip(10); app.skip(10); app.skip(-10); },
        [&] { app.togglePlay(); }, [&] { app.next(); }, [&] { app.previous(); }, [&] { app.playIndex(upTo(8)); },
        [&] { app.seekFraction(upTo(101) / 100.0, upTo(2)); }, [&] { app.frameStep(upTo(2)); }, [&] { app.changeSpeed(upTo(2) ? 1 : -1); }, [&] { app.cycleRepeat(); },
        [&] { app.pressAb(); }, [&] { app.dragMarker(upTo(2), upTo(101) / 100.0); }, [&] { app.clearAb(); }, [&] { app.changeVolume(upTo(2) ? 5 : -5); }, [&] { app.toggleMute(); },
        [&] { app.rotateBy(90); }, [&] { app.cycleSubtitle(); }, [&] { app.nudgeSubtitle(0.05); }, [&] { app.resetGeometry(); },
        [&] { app.moveItems({static_cast<size_t>(upTo(6))}, upTo(7)); }, [&] { app.removeItems({static_cast<size_t>(upTo(12))}); },
        [&] { s.open({upTo(2) ? kTwo : kTen}, upTo(3) ? Open::Append : Open::PlayNow); }, [&] { s.open({"subtitles/utf8.srt"}); }, [&] { if (!upTo(3)) app.stop(); }};
    double slowest = 0;
    for (int i = 0; i < 300; ++i) {
        const size_t action = random() % std::size(actions);
        const double begin = log::nowMs();
        actions[action]();
        slowest = std::max(slowest, log::nowMs() - begin);
        s.run(upTo(4) ? upTo(40) : upTo(400));

        const int before = atom::test::failures;
        const double length = app.player().duration;
        CHECK_EQ(app.stopped(), s.playing() == Playlist::npos);
        CHECK(app.displayPosition() >= 0);
        if (length > 0) CHECK(app.displayPosition() <= length + 0.1);
        if (app.loop().active()) CHECK(*app.loop().a() < *app.loop().b());
        CHECK(app.audio().volume >= 0 && app.audio().volume <= kMaxVolume);
        if (atom::test::failures != before) {
            std::printf("  after action %zu, number %d\n", action, i);
            break;
        }
    }
    std::printf("  slowest action: %.1f ms\n", slowest);
    CHECK(slowest < 60);
    if (app.muted()) app.toggleMute();
    app.setVolume(100);
    app.setRepeat(RepeatMode::Off);

    REQUIRE(s.playPausedAt({kClip}, 30));                       // and everything still works
    app.skip(10);
    CHECK(s.settle());
    CHECK_NEAR(app.player().position, 40, kFrame);
}

bool actAsSetup();                                              // app_update_tests.cpp

int main(int argc, char** argv) {
    if (actAsSetup()) return 0;
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);     // as hardenProcess() does
    SetEnvironmentVariableA("ATOM_AO", "null");
    setDataRoot((stage::scratch() / "data").wstring());
    if (argc > 2 && std::string_view(argv[1]) == "--drawing") {
        Stage::way = std::string_view(argv[2]) == "window" ? Drawing::Window : Drawing::Composition;
        argc -= 2, argv += 2;
    }
    const bool withEngine = argc < 2 || std::string_view(argv[1]) != "--no-engine";
    const int result = withEngine ? atom::test::run(argc, argv) : withoutEngine();
    log::open(L"");
    stage::fs::remove_all(stage::scratch());
    if (result || !atom::test::skipped || Stage::hasClips()) return result;
    std::printf("The skipped tests need clips: set ATOM_MEDIA to the folder that tests/make_media.py has filled.\n");
    return 77;
}
