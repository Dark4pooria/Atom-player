// The player with the real engine, in a small window that never takes the focus and without sound.
// player_tests [part of a test name]. Clips are made once by FFmpeg in <folder of this program>\player_test.
#include "player_stage.h"

#include <psapi.h>

#include <cstdio>
#include <format>
#include <fstream>
#include <set>

#include "check.h"
#include "core/media_types.h"
#include "core/settings.h"
#include "engine/engine_file.h"
#include "engine/engine_options.h"
#include "engine/media_path.h"
#include "engine/mpv_api.h"
#include "engine/picture_geometry.h"
#include "engine/track_label.h"

using namespace atom;
using namespace stage;

namespace {

constexpr double kFrame = 0.04;         // all clips have 25 frames per second
constexpr const wchar_t* kH264 = L" -c:v libx264 -preset veryfast -pix_fmt yuv420p ";

// 30 seconds with one key frame every 10 seconds, as films have.
std::wstring film() {
    return clip(L"film.mp4", std::wstring(L"-f lavfi -i testsrc2=s=640x360:r=25:d=30 -f lavfi -i sine=440:d=30") + kH264 + L"-g 250 -c:a aac -shortest");
}
std::wstring shortFilm() { return clip(L"short.mp4", std::wstring(L"-f lavfi -i testsrc=s=320x180:r=25:d=2") + kH264); }
// Red, green / blue, white.
std::wstring corners() {
    return clip(L"corners.mp4", std::wstring(L"-f lavfi -i \"color=red:s=320x180:r=25:d=60[a];color=lime:s=320x180:r=25:d=60[b];color=blue:s=320x180:r=25:d=60[c];"
                                             L"color=white:s=320x180:r=25:d=60[d];[a][b][c][d]xstack=inputs=4:layout=0_0|w0_0|0_h0|w0_h0\"") + kH264);
}
// Recordings, 30 seconds: one with a key frame every second, one with the key frames of the film above.
const std::wstring kTv = L"-f lavfi -i testsrc=s=320x180:r=25:d=30 -f lavfi -i sine=r=48000:d=30 -c:v mpeg2video -q:v 4 -c:a mp2 -g ";
std::wstring recording() { return clip(L"tv.ts", kTv + L"25"); }
std::wstring farRecording() { return clip(L"far key frames.ts", L"-i \"" + film() + L"\" -c copy"); }
// The first three quarters of the film in an AVI file, which has its index at the end.
std::wstring cutDownload() {
    const std::filesystem::path whole = clip(L"whole.avi", L"-i \"" + film() + L"\" -c:v copy -c:a libmp3lame"), cut = folder() / L"cut download.avi";
    std::error_code ignored;
    std::filesystem::copy_file(whole, cut, ignored);
    std::filesystem::resize_file(cut, std::filesystem::file_size(whole) * 3 / 4, ignored);
    return cut;
}
std::wstring tone(const wchar_t* name, const wchar_t* volume) {
    return clip(name, std::wstring(L"-f lavfi -i \"sine=1000:r=48000:d=1200,volume=") + volume + L"\" -ac 2 -compression_level 0");
}

// How often the player may keep the window waiting: every call, and every turn of the message loop.
constexpr double kLimitMs = 5;
constexpr int kHiccups = 1;             // on a busy PC, Windows may stop any thread for a moment
struct CallTimer {
    double longest = 0;
    int slow = 0;
    std::string slowest;
    template <class Call>
    void operator()(const char* name, Call call) {
        const auto start = Clock::now();
        call();
        const double ms = msSince(start);
        slow += ms > kLimitMs;
        if (ms > longest) longest = ms, slowest = name;
    }
};

}  // namespace

// ------------------------------------------------------------------------------------------------- pure logic

TEST(mirror_and_crop_follow_the_rotation) {
    CHECK_EQ(normalRotation(-90), 270);
    CHECK_EQ(normalRotation(450), 90);
    CHECK(sourceMirror({true, false}, 0) == (Mirror{true, false}));
    CHECK(sourceMirror({true, false}, 90) == (Mirror{false, true}));
    CHECK(sourceMirror({true, true}, 270) == (Mirror{true, true}));
    const CropSettings crop{.1, .2, .3, .4};        // left, top, right, bottom
    CHECK(sourceCrop(crop, {}, 0) == crop);
    CHECK(sourceCrop(crop, {true, false}, 0) == (CropSettings{.3, .2, .1, .4}));
    CHECK(sourceCrop(crop, {}, 90) == (CropSettings{.2, .3, .4, .1}));
    CHECK(sourceCrop(crop, {}, 180) == (CropSettings{.3, .4, .1, .2}));
    CHECK(sourceCrop(crop, {}, 270) == (CropSettings{.4, .1, .2, .3}));
    const SourcePicture picture{0, 0, 640, 360, 640, 360, 0}, inner{8, 60, 704, 360, 853, 360, 90};       // the second: wide pixels, black bars, turned
    CHECK_EQ(cropRect({}, picture), "");
    CHECK_EQ(cropRect({.25, 0, 0, 0}, picture), "480x360+160+0");
    CHECK_EQ(cropRect({.1, 0, 0, 0}, {}), "");
    CHECK_EQ(cropRect({0, .1, .25, 0}, inner), "528x324+8+96");
    CHECK_EQ(sizeOnScreen({.25, 0, 0, 0}, picture).width, 480);
    CHECK_EQ(sizeOnScreen({0, .5, .25, 0}, inner).width, 198);      // never more than 45 % off one edge
    CHECK_EQ(sizeOnScreen({0, 0, .25, 0}, inner).height, 640);
    CHECK_EQ(sourceAspect("", 90), "no");
    CHECK_EQ(sourceAspect("4:3", 0), "4:3");
}

TEST(track_labels) {
    const auto label = [](TrackInfo info) { return trackLabel(info); };
    CHECK_EQ(label({1, TrackType::Audio, "", "eng", "aac", "5.1"}), L"English (AAC 5.1)");
    CHECK_EQ(label({1, TrackType::Audio, "Commentary", "", "aac", "stereo"}), L"Commentary");
    CHECK_EQ(label({2, TrackType::Subtitle, "", "", "", ""}), L"Track 2");
    CHECK_EQ(label({3, TrackType::Subtitle, "", "", "subrip", "", "C:\\films\\a film.srt"}), L"a film.srt");
    CHECK(label({1, TrackType::Subtitle, "", "ger", "subrip"}).starts_with(L"German"));
    CHECK_EQ(displayText("a\r\nb\tc"), L"a b c");
    CHECK_EQ(displayText("gpj.\xE2\x80\xAE" "exe"), L"gpj.exe");        // "right-to-left override"
    CHECK(displayText(std::string(5000, 'x')).size() <= 201);
}

// ----------------------------------------------------------------------------------------------------- playback

TEST(starts_fast) {
    const std::wstring path = film();
    Stage s;
    CHECK(s.startMs < 5);
    s.player().load(path);          // before the engine is ready: kept in order
    s.player().seek(12, true);
    REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
    const double ready = s.last(PlayerEvent::Ready)->ms, frame = s.last(PlayerEvent::PlaybackRestart)->ms;
    std::printf("  start() %.1f ms, ready after %.0f ms, first frame after %.0f ms\n", s.startMs, ready, frame);
    CHECK_EQ(s.events.front().type, PlayerEvent::Ready);
    CHECK_EQ(s.count(PlayerEvent::FileLoaded), 1);
    CHECK_NEAR(s.state().position, 12, 2 * kFrame);
    CHECK(s.state().ready && s.state().loaded && s.state().hasVideo && !s.state().paused && !s.state().atEnd);
    CHECK_NEAR(s.state().duration, 30, .1);
    CHECK_EQ(s.state().videoWidth, 640);
    CHECK_EQ(s.state().videoHeight, 360);
    CHECK_EQ(s.state().hwdec.empty(), false);
    CHECK(ready < 1500 && frame < 2500);
}

TEST(log_file_only_on_request) {
    const fs::path log = folder() / "engine log.txt";
    fs::remove(log);
    { Stage s; s.waitFor(PlayerEvent::Ready); }
    CHECK(!fs::exists(log));
    { Stage s(kWidth, kHeight, log); s.waitFor(PlayerEvent::Ready); }
    CHECK(fs::exists(log) && fs::file_size(log) > 0);
}

TEST(loaded_comes_with_the_whole_state) {
    const std::wstring path = film();
    Stage s;
    bool seen = false;
    s.onEvent = [&](PlayerEvent type) {
        if (type != PlayerEvent::FileLoaded) return;
        seen = true;
        CHECK(s.state().loaded && s.state().hasVideo);
        CHECK_NEAR(s.state().duration, 30, .1);
        CHECK_EQ(s.state().tracks.size(), size_t{2});
        CHECK_EQ(s.state().mediaTitle, L"film.mp4");
    };
    CHECK(s.open(path));
    CHECK(seen);
}

TEST(exact_seeks) {
    const std::wstring path = film();
    Stage s;
    REQUIRE(s.open(path));
    s.player().setPaused(true);
    REQUIRE(s.wait([&] { return s.state().paused; }));
    double slowest = 0;
    for (const double target : {10.0, 20.0, 0.0, 3.21, 13.2, 23.2, 9.96, 19.96, 29.0, 19.0, 9.0}) {
        const auto start = Clock::now();
        REQUIRE(s.seek(target));
        slowest = std::max(slowest, msSince(start));
        REQUIRE(s.wait([&] { return std::abs(s.state().position - target) <= kFrame; }, 1000));
    }
    std::printf("  slowest exact seek %.0f ms\n", slowest);
    REQUIRE(s.seek(17, false));
    s.run(50);
    CHECK_NEAR(s.state().position, 10, kFrame);       // a fast seek goes to a key frame
    CHECK(s.state().paused);
}

// Taps come faster than exact pictures. A picture that was already on its way must not pass for that of the newest jump:
// the next tap would count from a wrong place.
TEST(a_new_seek_overtakes_an_exact_one) {
    const std::wstring path = film();
    Stage s;
    REQUIRE(s.open(path));
    s.player().setPaused(true);
    const auto start = Clock::now();
    REQUIRE(s.seek(9.9));
    const double cost = msSince(start);
    int late = 0;
    constexpr int kRounds = 80;
    for (int i = 0; i < kRounds; ++i) {                 // from far too early to well after the exact picture
        REQUIRE(s.seek(0));
        s.clear();
        s.player().seek(9.9, true);
        const auto sent = Clock::now();
        while (msSince(sent) < 1.5 * cost * i / kRounds) s.run(1);
        late += s.count(PlayerEvent::PlaybackRestart);
        s.clear();
        s.player().seek(25, false);                     // key frame at 20
        REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart, 1000));
        s.run(80);
        CHECK_EQ(s.count(PlayerEvent::PlaybackRestart), 1);
        CHECK(s.wait([&] { return std::abs(s.state().position - 20) <= kFrame; }, 1000));     // the engine may tell it a little later
    }
    std::printf("  an exact seek takes %.0f ms; %d of %d were on screen before the next jump\n", cost, late, kRounds);
    CHECK(late > 0 && late < kRounds);
}

// Recordings from TV, camcorders and discs do not list their key frames. The engine lands between two and shows the next one.
TEST(exact_seeks_in_files_without_an_index) {
    for (const std::wstring& path : {farRecording(), recording(), clip(L"camera.m2ts", kTv + L"12"), clip(L"disc.vob", kTv + L"15"), clip(L"far key frames.mpg", kTv + L"200")}) {
        std::printf("  %ls\n", std::filesystem::path(path).filename().c_str());
        Stage s;
        s.player().load(path);
        REQUIRE(s.seek(12.4));              // while it opens
        s.run(200);
        CHECK_EQ(s.count(PlayerEvent::PlaybackRestart), 1);
        CHECK(s.state().position > 12.3 && s.state().position < 12.9);
        s.player().setPaused(true);
        for (const double target : {12.4, 22.4, 12.4, 2.4, 0.0, 10.0, 25.6}) {
            s.clear();
            REQUIRE(s.seek(target));
            s.run(200);                     // on its way the engine reports the target, and the true place a little later
            CHECK_EQ(s.count(PlayerEvent::PlaybackRestart), 1);
            CHECK_NEAR(s.state().position, target, kFrame);
            CHECK_EQ(s.count(PlayerEvent::EndReached), 0);
        }
    }
}

// Behind the last key frame there is no later one to land on: the sound arrives, but the old picture stays.
TEST(exact_seeks_to_the_end_of_a_recording) {
    const std::wstring path = clip(L"far key frames ac3.ts", L"-i \"" + film() + L"\" -c:v copy -c:a ac3");
    for (const double target : {24.0, 29.0}) {
        Stage s;
        s.player().load(path);
        s.player().setPaused(true);         // before any sound is on its way: the engine then says that it is where it should be
        REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
        const auto look = [&](double seconds) {
            CHECK(s.seek(seconds));
            s.run(200);
            CHECK_NEAR(s.state().position, seconds, kFrame);
            return s.capture().pixels;
        };
        const std::vector<uint32_t> first = look(target), other = look(target - 1), again = look(target);
        CHECK(first == again);
        CHECK(first != other);
    }
}

// The engine takes every picture of such a file for a key frame.
TEST(exact_seeks_in_a_download_that_was_cut_off) {
    Stage s;
    REQUIRE(s.open(cutDownload()));
    REQUIRE(s.seek(19));
    for (const bool paused : {true, false}) {
        for (const double target : {0.2, 10.2, 5.0, 12.4}) {
            s.player().setPaused(paused);
            s.clear();
            REQUIRE(s.seek(target));
            s.player().setPaused(true);     // the position is now that of the picture, not that of the sound
            s.run(200);
            CHECK_EQ(s.count(PlayerEvent::PlaybackRestart), 1);
            CHECK_NEAR(s.state().position, target, paused ? kFrame : 0.2);
        }
    }
}

// Some cameras write nothing but pictures. A jump must not end such a film.
TEST(a_film_without_times_plays_on) {
    Stage s;
    REQUIRE(s.open(film()));
    CHECK(s.state().seekable);
    s.player().load(clip(L"camera.h264", L"-i \"" + film() + L"\" -c copy -an"));
    s.player().seek(10, true);
    REQUIRE(s.waitFor(PlayerEvent::FileLoaded));
    s.run(500);
    CHECK(!s.state().seekable);
    for (const double target : {10.0, 0.0}) {
        s.clear();
        const double before = s.state().position;
        REQUIRE(s.seek(target));
        s.player().frameStep(false);
        s.run(500);
        CHECK(s.state().position > before + 0.3 && s.state().position < before + 2);
        CHECK_EQ(s.count(PlayerEvent::EndReached), 0);
    }
    REQUIRE(s.open(film()));
    CHECK(s.state().seekable);
}

// Where the last jump of one file went must not matter to the next one.
TEST(a_recording_starts_at_its_beginning) {
    const std::wstring path = recording();
    for (const std::wstring& before : {film(), corners(), path}) {
        Stage s;
        REQUIRE(s.open(before));
        s.player().setPaused(true);
        REQUIRE(s.seek(before == corners() ? 50 : 20));         // 50 s is beyond the end of the recording
        for (int i = 0; i < 2; ++i) {
            REQUIRE(s.open(path));
            s.run(300);
            CHECK(s.state().position < 1);
            CHECK_EQ(s.count(PlayerEvent::PlaybackRestart), 1);
            CHECK_EQ(s.count(PlayerEvent::EndReached), 0);
        }
    }
}

// The film plays on while the window is busy. That must not pass for a jump that went wrong.
TEST(a_busy_window_does_not_repeat_a_jump) {
    Stage s;
    REQUIRE(s.open(recording()));
    s.player().setSpeed(4);
    REQUIRE(s.wait([&] { return s.state().speed == 4; }));
    s.clear();
    s.player().seek(10, true);
    Sleep(600);
    REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
    s.run(300);
    CHECK_EQ(s.count(PlayerEvent::PlaybackRestart), 1);
    double lowest = 99;
    for (const Stage::Happened& event : s.events) if (event.type == PlayerEvent::PositionChanged) lowest = std::min(lowest, event.position);
    std::printf("  the first position after the jump to 10: %.2f\n", lowest);
    CHECK(lowest > 10.5 && lowest < 99);

    REQUIRE(s.open(farRecording()));                            // and one that did go wrong is still put right
    REQUIRE(s.seek(17));
    CHECK(s.state().position >= 17 - kFrame);
    s.run(300);
    CHECK_NEAR(s.state().position, 17.3, .3);
}

TEST(end_and_back) {
    const std::wstring path = shortFilm();
    Stage s;
    REQUIRE(s.open(path));
    REQUIRE(s.waitFor(PlayerEvent::EndReached, 5000));
    CHECK(s.state().atEnd && s.state().loaded && !s.state().paused);
    CHECK_NEAR(s.state().position, 2, 2 * kFrame);
    s.run(300);
    CHECK_EQ(s.count(PlayerEvent::EndReached), 1);

    REQUIRE(s.seek(.5));                            // "10 seconds back" at the end goes on playing
    CHECK(!s.state().atEnd);
    REQUIRE(s.wait([&] { return s.state().position > 1; }, 3000));
    REQUIRE(s.waitFor(PlayerEvent::EndReached, 5000));
    CHECK_EQ(s.count(PlayerEvent::EndReached), 1);

    s.clear();
    s.player().seek(100, true);                     // beyond the end
    s.run(400);
    CHECK(s.state().atEnd);
    REQUIRE(s.open(path));                          // the same file again
    CHECK(!s.state().atEnd);
    CHECK_EQ(s.count(PlayerEvent::EndReached), 0);
}

TEST(loops) {
    const std::wstring path = film(), small = shortFilm();
    Stage s;
    REQUIRE(s.open(path));
    REQUIRE(s.seek(5));
    s.player().setAbLoop(5.0, 5.6);
    s.clear();
    double low = 99, high = 0;
    int jumps = 0;
    double before = s.state().position;
    s.wait([&] {
        const double now = s.state().position;
        low = std::min(low, now), high = std::max(high, now);
        jumps += now < before - .3;
        before = now;
        return false;
    }, 2500);
    std::printf("  A-B 5.0 to 5.6: positions %.3f to %.3f, %d jumps\n", low, high, jumps);
    CHECK(low >= 5 - kFrame && high <= 5.6 + kFrame && jumps >= 3);
    s.player().setAbLoop(std::nullopt, std::nullopt);
    CHECK(s.wait([&] { return s.state().position > 6; }, 3000));

    s.player().setLoopFile(true);
    REQUIRE(s.open(small));
    s.run(3000);
    CHECK_EQ(s.count(PlayerEvent::EndReached), 0);
    CHECK(s.state().position < 1.5 && !s.state().atEnd);
    s.player().setLoopFile(false);
    CHECK(s.waitFor(PlayerEvent::EndReached, 4000));
}

TEST(twenty_files_in_a_row) {
    const std::wstring path = film(), small = shortFilm(), bad = folder() / "missing.mp4";
    Stage s;
    REQUIRE(s.open(small));
    for (int i = 0; i < 20; ++i) {
        s.clear();
        s.player().load(i == 19 ? path : i % 3 ? small : bad);
        s.player().seek(i, true);
        if (i % 4 == 2) s.run(15);
    }
    REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
    s.run(300);
    CHECK_EQ(s.count(PlayerEvent::FileLoaded), 1);
    CHECK_EQ(s.count(PlayerEvent::FileFailed), 0);
    CHECK_EQ(s.count(PlayerEvent::EndReached), 0);
    CHECK_EQ(s.state().mediaTitle, L"film.mp4");
    CHECK_NEAR(s.state().duration, 30, .1);
    CHECK_NEAR(s.state().position, 19.3, .3);
}

TEST(failed_files) {
    const fs::path bad = folder() / "bad";
    fs::create_directories(bad / "folder.mp4");
    std::ofstream(bad / "empty.mp4");
    std::ofstream(bad / "text.avi") << "This is not a film.\n";
    { std::ofstream noise(bad / "noise.mkv", std::ios::binary); for (unsigned i = 1; i < 60'000; ++i) noise.put(static_cast<char>(i * i >> 7)); }
    std::ofstream(bad / "locked.mp4") << "x";
    const std::wstring good = film();

    Stage s;
    REQUIRE(s.open(good));
    const std::wstring damaged = L"The file is damaged or not a media file";
    const std::pair<std::wstring, std::wstring> expected[] = {
        {bad / "missing.mp4", L"The file was not found"}, {bad / "no such folder" / "a.mp4", L"The file was not found"},
        {bad / "empty.mp4", damaged}, {bad / "text.avi", damaged}, {bad / "noise.mkv", damaged}, {bad / "folder.mp4", damaged},
        {L"https://127.0.0.1/film.mp4", L"Only files on this PC or in shared folders can be opened"},
        {bad / "locked.mp4", L"The file cannot be read. Another program may be using it, or you have no permission."},
    };
    const HANDLE lock = CreateFileW((bad / "locked.mp4").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    for (const auto& [path, text] : expected) {
        CHECK(!s.open(path));
        s.run(50);
        CHECK_EQ(s.count(PlayerEvent::FileFailed), 1);
        CHECK_EQ(s.count(PlayerEvent::FileLoaded), 0);
        if (const auto* failed = s.last(PlayerEvent::FileFailed)) CHECK_EQ(failed->text, text);
        CHECK(!s.state().loaded && !s.state().hasVideo && s.state().tracks.empty() && s.state().duration == -1);
    }
    CloseHandle(lock);
    CHECK(s.open(good));
    s.clear();
    s.player().stop();
    CHECK(s.waitFor(PlayerEvent::StateChanged));
    s.run(100);
    CHECK_EQ(s.count(PlayerEvent::FileFailed), 0);
    CHECK(!s.state().loaded && !s.state().hasVideo);
}

TEST(odd_file_names) {
    const std::wstring source = shortFilm();
    const fs::path names = folder() / "names";
    const fs::path deep = names / std::wstring(120, L'd') / std::wstring(120, L'e');
    const auto extended = [](const fs::path& path) { return L"\\\\?\\" + path.wstring(); };
    CreateDirectoryW(names.c_str(), nullptr);
    CreateDirectoryW(extended(names / std::wstring(120, L'd')).c_str(), nullptr);
    CreateDirectoryW(extended(deep).c_str(), nullptr);

    std::vector<fs::path> paths;
    for (const wchar_t* name : {L"100% #1 [x] & 'y'; %20.mp4", L"\U0001F3AC film \U0001F37F.mp4", L"--pause=yes.mp4", L"-", L"${path} $ ${filename}.mp4", L"~~home.mp4", L"a,b=c;d.mp4",
                                L"%3%abc.mp4", L"memory.mp4", L"\u06CC\u202Etest.mp4"})
        paths.push_back(names / name);
    paths.push_back(deep / L"more than 260 characters.mp4");

    Stage s;
    for (const fs::path& path : paths) {
        CopyFileW(source.c_str(), extended(path).c_str(), FALSE);
        CHECK(s.open(path));
        CHECK(s.state().loaded && !s.state().paused);
        CHECK_NEAR(s.state().duration, 2, .1);
        if (!s.state().loaded) std::printf("  did not open: %s\n", toUtf8(path.wstring()).c_str());
    }
    SetCurrentDirectoryW(names.c_str());
    CHECK(s.open(L"--pause=yes.mp4"));              // relative, as from a command line
    CHECK(s.open(L"-"));
    SetCurrentDirectoryW(folder().c_str());
}

TEST(speed_pause_and_frames) {
    const std::wstring path = film();
    Stage s;
    REQUIRE(s.open(path));
    s.player().setSpeed(2);
    REQUIRE(s.wait([&] { return s.state().speed == 2; }));
    s.run(500);                                     // sound that was prepared before still has the old speed
    const auto start = Clock::now();
    const double from = s.state().position;
    s.run(1000);
    CHECK_NEAR((s.state().position - from) / msSince(start) * 1000, 2, .2);
    s.player().setPaused(true);
    REQUIRE(s.wait([&] { return s.state().paused; }));
    s.run(100);
    const double still = s.state().position;
    s.player().frameStep(true);
    CHECK(s.wait([&] { return std::abs(s.state().position - still - kFrame) < .01; }, 1000));
    s.player().frameStep(false);
    CHECK(s.wait([&] { return std::abs(s.state().position - still) < .01; }, 2000));
    CHECK(s.state().paused);

    REQUIRE(s.open(path));                          // the next file starts fresh
    CHECK(s.state().speed == 1 && !s.state().paused);
}

TEST(tracks_and_subtitles) {
    const fs::path subtitle = folder() / "extra.srt", twin = folder() / "tracks.de.srt";
    for (const fs::path& path : {subtitle, twin}) std::ofstream(path) << "1\n00:00:00,000 --> 00:00:30,000\nHello\n";
    const std::wstring path = clip(L"tracks.mkv", std::wstring(L"-f lavfi -i testsrc2=s=320x180:r=25:d=20 -f lavfi -i sine=300:d=20 -f lavfi -i sine=600:d=20 -i extra.srt -map 0 -map 1 -map 2 -map 3")
        + kH264 + L"-c:a aac -ac:a:0 6 -c:s srt -metadata:s:a:0 language=eng -metadata:s:a:1 title=Commentary -metadata:s:a:1 language=fra -metadata:s:s:0 language=eng");
    Stage s;
    REQUIRE(s.open(path));
    const auto find = [&](TrackType type, std::wstring_view label) -> const Track* {
        for (const Track& t : s.state().tracks) if (t.type == type && t.label == label) return &t;
        return nullptr;
    };
    for (const Track& t : s.state().tracks) std::printf("  track %d %d \"%s\"%s%s\n", static_cast<int>(t.type), t.id, toUtf8(t.label).c_str(), t.selected ? " selected" : "", t.external ? " external" : "");
    REQUIRE(find(TrackType::Audio, L"English (AAC 5.1)"));
    const Track* second = nullptr;
    for (const Track& t : s.state().tracks) if (t.type == TrackType::Audio && t.label.find(L"Commentary") != t.label.npos) second = &t;
    REQUIRE(second);
    const int id = second->id;
    s.player().selectTrack(TrackType::Audio, id);
    CHECK(s.wait([&] { for (const Track& t : s.state().tracks) if (t.type == TrackType::Audio && t.selected) return t.id == id; return false; }, 2000));

    const auto selected = [&] { std::wstring label; for (const Track& t : s.state().tracks) if (t.type == TrackType::Subtitle && t.selected) label = t.label; return label; };
    CHECK(s.wait([&] { return find(TrackType::Subtitle, L"tracks.de.srt") != nullptr; }, 2000));     // same name as the film: found by itself
    s.player().addSubtitle(subtitle);
    CHECK(s.wait([&] { return selected() == L"extra.srt"; }, 2000));
    CHECK(find(TrackType::Subtitle, L"extra.srt") && find(TrackType::Subtitle, L"extra.srt")->external);
    const size_t tracks = s.state().tracks.size();
    s.player().addSubtitle(twin);                   // it is there already: selected, not added twice
    CHECK(s.wait([&] { return selected() == L"tracks.de.srt"; }, 2000));
    CHECK_EQ(s.state().tracks.size(), tracks);
    s.player().selectTrack(TrackType::Subtitle, 0);
    CHECK(s.wait([&] { return selected().empty(); }, 2000));
    s.player().setSubtitleDelay(-1.5);
    s.player().setSubtitleScale(9);
    s.run(100);
    CHECK(s.state().loaded);
}

// A choice is for one film: the next one may have fewer tracks.
TEST(the_next_film_chooses_its_own_tracks) {
    const std::wstring two = clip(L"two of each.mkv", std::wstring(L"-f lavfi -i testsrc2=s=320x180:r=25:d=20 -f lavfi -i testsrc=s=320x180:r=25:d=20 -f lavfi -i sine=300:d=20 -f lavfi -i sine=600:d=20"
                                                                   L" -map 0 -map 1 -map 2 -map 3") + kH264 + L"-c:a aac");
    const auto selected = [](const PlayerState& state, TrackType type) {
        for (const Track& t : state.tracks) if (t.type == type && t.selected) return t.id;
        return 0;
    };
    for (const int id : {2, 0}) {
        Stage s;
        REQUIRE(s.open(two));
        s.player().selectTrack(TrackType::Audio, id);
        CHECK(s.wait([&] { return selected(s.state(), TrackType::Audio) == id; }, 2000));
        s.player().selectTrack(TrackType::Video, 2);
        CHECK(s.wait([&] { return selected(s.state(), TrackType::Video) == 2; }, 2000));
        REQUIRE(s.open(film()));
        s.run(200);
        CHECK_EQ(selected(s.state(), TrackType::Audio), 1);
        CHECK_EQ(selected(s.state(), TrackType::Video), 1);
    }
}

TEST(sound_files_ignore_frame_steps) {
    Stage s;
    REQUIRE(s.open(tone(L"quiet.flac", L"0.4")));
    for (const bool forward : {true, false}) {
        s.player().frameStep(forward);
        s.run(300);
        std::printf("  after a step %s: %s at %.2f\n", forward ? "forward" : "back", s.state().paused ? "paused" : "playing", s.state().position);
        const double before = s.state().position;
        s.run(400);
        CHECK(!s.state().paused);
        CHECK(s.state().position > before + .2);
    }
}

TEST(sound_files_have_no_picture) {
    const std::wstring cover = clip(L"cover.png", L"-f lavfi -i color=red:s=64x64 -frames:v 1");
    const std::wstring song = clip(L"song.mp3", L"-f lavfi -i sine=440:d=3 -i cover.png -map 0 -map 1 -c:v copy -id3v2_version 3 -metadata title=\"A song\" -disposition:v attached_pic");
    const std::wstring video = corners();
    Stage s;
    REQUIRE(s.open(video));
    REQUIRE(s.open(song));
    CHECK(s.state().loaded && !s.state().hasVideo);
    CHECK_EQ(s.state().videoWidth, 0);
    CHECK_EQ(s.state().mediaTitle, L"A song");
    CHECK_EQ(s.state().tracks.size(), size_t{1});
    CHECK_EQ(s.corners("...."), "....");
    CHECK(s.waitFor(PlayerEvent::EndReached, 5000));
}

// ------------------------------------------------------------------------------------------------------ picture

TEST(rotate_mirror_and_crop_as_seen) {
    const std::wstring path = corners();
    Stage s;
    REQUIRE(s.open(path));
    s.player().setPaused(true);
    CHECK_EQ(s.corners("RGBW"), "RGBW");
    s.player().setMirror(true, false);
    CHECK_EQ(s.corners("GRWB"), "GRWB");
    s.player().setMirror(false, true);
    CHECK_EQ(s.corners("BWRG"), "BWRG");
    s.player().setMirror(true, true);
    CHECK_EQ(s.corners("WBGR"), "WBGR");
    s.player().setMirror(false, false);

    s.player().setRotation(90);
    CHECK_EQ(s.corners("BRWG"), "BRWG");
    CHECK(s.wait([&] { return s.state().videoWidth == 360 && s.state().videoHeight == 640; }, 1000));
    s.player().setMirror(true, false);
    CHECK_EQ(s.corners("RBGW"), "RBGW");
    s.player().setCrop({.45, 0, 0, 0});             // the left edge as seen now: red over green goes, blue over white stays
    CHECK_EQ(s.corners("BBWW"), "BBWW");
    s.player().setRotation(180);
    s.player().setMirror(false, false);             // upside down: white blue / green red
    CHECK_EQ(s.corners("BBRR"), "BBRR");
    s.player().setCrop({0, .45, 0, 0});
    CHECK_EQ(s.corners("GRGR"), "GRGR");
    s.player().setRotation(270);                    // green white / red blue
    CHECK_EQ(s.corners("RBRB"), "RBRB");

    s.player().resetPerFileSettings();
    CHECK_EQ(s.corners("RGBW"), "RGBW");
    s.player().setAspect("4:3");
    CHECK(s.wait([&] { return s.capture().at(.05, .3) == '.'; }, 2000));
    CHECK_EQ(s.capture().at(.2, .3), 'R');
    s.player().setAspect("");
    CHECK(s.wait([&] { return s.capture().at(.02, .3) == 'R'; }, 2000));

    s.player().setPicture({.brightness = -100});
    CHECK(s.wait([&] { return s.capture().at(.2, .3) != 'R'; }, 2000));
    s.player().setPicture({});
    CHECK_EQ(s.corners("RGBW"), "RGBW");
}

TEST(rotation_from_the_file) {
    corners();
    const std::wstring path = clip(L"phone.mp4", L"-display_rotation:v:0 270 -i corners.mp4 -c copy -t 20");
    Stage s;
    REQUIRE(s.open(path));
    CHECK_EQ(s.corners("BRWG"), "BRWG");
    CHECK_EQ(s.state().videoWidth, 360);
    CHECK_EQ(s.state().videoHeight, 640);
    s.player().setMirror(true, false);
    CHECK_EQ(s.corners("RBGW"), "RBGW");
    s.player().setCrop({0, 0, 0, .45});
    CHECK_EQ(s.corners("RBRB"), "RBRB");
    s.player().setRotation(270);                    // back to lying down, still mirrored as seen
    s.player().setCrop({});
    CHECK_EQ(s.corners("GRWB"), "GRWB");
}

// While the next file opens, the last picture stays, mirrored as it was. The new file starts plain.
TEST(no_flash_between_files) {
    const std::wstring path = corners(), next = film();
    Stage s;
    REQUIRE(s.open(path));
    s.player().setMirror(true, false);
    REQUIRE(s.corners("GRWB") == "GRWB");
    s.clear();
    s.player().load(next);
    std::set<std::string> seen;
    s.wait([&] { if (!s.count(PlayerEvent::FileLoaded)) seen.insert(s.capture().corners()); return s.count(PlayerEvent::PlaybackRestart) > 0; });
    CHECK(!seen.contains("RGBW"));
    CHECK(!seen.contains("...."));
    REQUIRE(s.open(path));
    CHECK_EQ(s.corners("RGBW"), "RGBW");
    CHECK(s.state().videoWidth == 640 && s.state().videoHeight == 360);
}

// The graphics card takes over while the software decoder may have used up the only key frame: the picture once stood still.
TEST(picture_moves_from_the_start) {
    const std::wstring path = clip(L"one key frame.mp4", std::wstring(L"-f lavfi -i color=red:s=640x360:r=25:d=0.2 -f lavfi -i color=lime:s=640x360:r=25:d=20 -filter_complex concat")
        + kH264 + L"-g 1000 -sc_threshold 0");
    for (const DWORD busy : {0, 5, 10, 20, 30, 50, 80, 120}) {
        Stage s;                                    // the first file: its picture takes longest to appear
        REQUIRE(s.waitFor(PlayerEvent::Ready));
        s.player().load(path);
        Sleep(busy);                                // the window may be late to hear that the file is open
        CHECK_EQ(s.corners("GGGG"), "GGGG");
    }
}

TEST(messages) {
    const std::wstring path = corners();
    Stage s;
    REQUIRE(s.open(path));
    s.player().setPaused(true);
    REQUIRE(s.wait([&] { return s.state().paused; }));
    s.run(200);
    const Picture plain = s.capture();
    const auto changed = [&] {                      // the area that differs from the plain picture
        const Picture now = s.capture();
        RECT r{now.width, now.height, 0, 0};
        for (int y = 0; y < now.height; ++y)
            for (int x = 0; x < now.width; ++x)
                if (now.pixels[y * now.width + x] != plain.pixels[y * now.width + x])
                    r = {std::min<LONG>(r.left, x), std::min<LONG>(r.top, y), std::max<LONG>(r.right, x), std::max<LONG>(r.bottom, y)};
        return r;
    };
    s.player().showMessage(L"Volume 150 %", 1500);
    RECT box{};
    CHECK(s.wait([&] { box = changed(); return box.right > 0; }, 1000));
    s.run(100);
    box = changed();
    std::printf("  message from %ld,%ld to %ld,%ld in %d x %d\n", box.left, box.top, box.right, box.bottom, plain.width, plain.height);
    CHECK(box.left < 20 && box.top < 20 && box.right < 160 && box.bottom < 55);
    CHECK(s.wait([&] { return changed().right == 0; }, 3000));

    const auto width = [&](const wchar_t* text) { s.player().showMessage(text, 60'000); s.run(250); return changed().right; };
    const LONG literal = width(L"${=pause}");       // would be "no" if the engine filled it in
    CHECK(literal > width(L"no") + 15);
}

// The box around a message at 100 and 150 %, from the smallest window to a large one. In the pictures the letters have a good
// two thirds of the size, so 24 is a little larger than the text in the menus.
TEST(messages_are_readable_in_every_window) {
    CHECK_NEAR(messageSize(1080, 1), 45, 0.01);                 // a large picture gets large letters, whatever the monitor
    CHECK_NEAR(messageSize(2160, 1.5), 90, 0.01);
    CHECK_NEAR(messageSize(108, 1), 18, 0.01);                  // the preview beside the list
    CHECK_NEAR(messageSize(0, 1), 12, 0.01);
    for (const double scale : {1.0, 1.5}) {
        double before = 0;
        for (const auto& [width, height] : {std::pair(480, 256), {560, 296}, {960, 556}, {1200, 700}}) {
            const int w = static_cast<int>(width * scale), h = static_cast<int>(height * scale);
            Stage s(w, h);
            s.player().forceMonitorScale(scale);
            REQUIRE(s.open(corners()));
            s.player().setPaused(true);
            s.run(300);
            const Picture plain = s.capture();
            s.player().showMessage(L"Volume 200 %", 60'000);
            s.run(400);
            const Picture shown = s.capture();
            int top = h, bottom = 0, bright = 0;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    const uint32_t now = shown.pixels[y * w + x];
                    if (now == plain.pixels[y * w + x]) continue;
                    top = std::min(top, y), bottom = std::max(bottom, y);
                    bright += (now & 0xFF) > 200 && (now >> 8 & 0xFF) > 200 && (now >> 16 & 0xFF) > 200;
                }
            const double size = (bottom - top) / 1.6;           // with 0.3 of it above and below
            std::printf("  %4d x %3d at %.0f %%: box %d high, size %.1f, %d bright pixels\n", w, h, scale * 100, bottom - top, size, bright);
            CHECK_NEAR(size, std::max(24 * scale, h / 24.0), 2 * scale);
            CHECK(size >= before - 1);
            CHECK(bright > 200 * scale * scale);
            before = size;
        }
    }
}

TEST(mouse_and_keyboard_stay_with_the_host) {
    const std::wstring path = film();
    Stage s;
    REQUIRE(s.open(path));
    s.run(100);
    const HWND engine = GetWindow(s.host, GW_CHILD);
    REQUIRE(engine != nullptr);
    CHECK(!IsWindowEnabled(engine));
    SetWindowPos(s.window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    RECT r;
    GetWindowRect(s.host, &r);
    const POINT middle{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    CHECK(WindowFromPoint(middle) == s.host);
    CHECK(GetForegroundWindow() != s.window && GetForegroundWindow() != engine);

    REQUIRE(s.open(corners()));                     // another size: the engine sets up its window again
    SetWindowPos(s.window, nullptr, 0, 0, 400, 300, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(s.host, nullptr, 0, 0, 400, 300, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    s.run(200);
    CHECK(!IsWindowEnabled(GetWindow(s.host, GW_CHILD)));
    RECT child;
    GetClientRect(GetWindow(s.host, GW_CHILD), &child);
    CHECK_EQ(child.right, 400L);                    // it follows the host by itself
    CHECK_EQ(child.bottom, 300L);
}

// -------------------------------------------------------------------------------------------------------- sound

namespace {

struct Recording {
    std::vector<float> samples;         // first channel
    // Loudest sample of a part, from and to as fractions of the whole.
    float peak(double from, double to) const {
        float loudest = 0;
        for (size_t i = static_cast<size_t>(from * samples.size()); i < static_cast<size_t>(to * samples.size()); ++i) loudest = std::max(loudest, std::abs(samples[i]));
        return loudest;
    }
};

// Plays into a file instead of a sound card, as fast as the engine can.
Recording record(const std::wstring& path, const std::function<void(Stage&)>& use) {
    const fs::path work = folder() / "recording";
    fs::create_directories(work);
    SetCurrentDirectoryW(work.c_str());
    SetEnvironmentVariableA("ATOM_AO", "pcm");
    {
        Stage s;
        if (s.open(path)) use(s);
    }
    SetEnvironmentVariableA("ATOM_AO", "null");
    SetCurrentDirectoryW(folder().c_str());
    std::ifstream file(work / "audiodump.wav", std::ios::binary);
    const std::vector<char> data((std::istreambuf_iterator<char>(file)), {});
    Recording r;
    const auto u16 = [&](size_t at) { return static_cast<uint16_t>(static_cast<uint8_t>(data[at]) | static_cast<uint8_t>(data[at + 1]) << 8); };
    if (data.size() < 100) return r;
    size_t at = 12;                                 // the chunks of a WAV file
    while (at + 8 < data.size() && std::string_view(&data[at], 4) != "data") at += 8 + u16(at + 4) + (u16(at + 6) << 16);
    const int channels = u16(22), bytes = u16(34) / 8;
    const bool real = (u16(20) == 0xFFFE ? u16(44) : u16(20)) == 3;     // the format may stand in the extended header
    for (at += 8; at + channels * bytes <= data.size(); at += channels * bytes) {
        if (real) { float v; memcpy(&v, &data[at], 4); r.samples.push_back(v); }
        else r.samples.push_back(static_cast<int16_t>(u16(at + bytes - 2)) / 32768.0f);
    }
    std::error_code ignored;
    fs::remove(work / "audiodump.wav", ignored);
    return r;
}

AudioSettings volume(int percent) { AudioSettings a; a.volume = percent; return a; }

}  // namespace

TEST(boost_is_louder_and_never_clips) {
    const std::wstring quiet = tone(L"quiet.flac", L"0.4"), loud = tone(L"loud.flac", L"11");
    const Recording plain = record(quiet, [](Stage& s) { s.player().setAudio(volume(100)); s.run(100); });
    const Recording boosted = record(quiet, [](Stage& s) { s.player().setAudio(volume(200)); s.run(200); });
    const float before = plain.peak(0, 1), after = boosted.peak(.7, 1);
    const Recording loudPlain = record(loud, [](Stage& s) { s.run(50); });
    const Recording limited = record(loud, [](Stage& s) { s.player().setAudio(volume(200)); s.run(200); });
    std::printf("  quiet tone: %.3f, at 200 %% %.3f. Loud tone: %.3f, at 200 %% %.3f\n", before, after, loudPlain.peak(0, 1), limited.peak(.3, 1));
    CHECK_NEAR(after / before, 8, .2);              // (200 %)^3, as the volume below 100 % works
    CHECK(loudPlain.peak(0, 1) > .9f);
    CHECK(limited.peak(.3, 1) < .99f && limited.peak(.7, 1) > .9f);
}

TEST(slider_drags_do_not_interrupt) {
    const std::wstring quiet = tone(L"quiet.flac", L"0.4");
    const Recording r = record(quiet, [](Stage& s) {
        s.player().setAudio(volume(101));
        s.run(100);
        for (int v = 102; v <= 180; v += 2) { s.player().setAudio(volume(v)); s.run(5); }
        s.run(100);
    });
    REQUIRE(r.samples.size() > 48'000);
    size_t longest = 0, still = 0, gaps = 0;        // silence inside the tone
    for (size_t i = 0; i < r.samples.size(); ++i) {
        still = std::abs(r.samples[i]) < .002f ? still + 1 : 0;
        gaps += still == 12;
        longest = std::max(longest, still);
    }
    std::printf("  %.1f s of sound, %zu gaps, the longest %zu samples, level %.3f to %.3f\n", r.samples.size() / 48e3, gaps, longest, r.peak(0, .02), r.peak(.98, 1));
    CHECK(gaps <= 1 && longest <= 240);             // 5 ms when the filters come in, nothing for the 40 steps after that
    CHECK(r.peak(.98, 1) > 4 * r.peak(0, .02));
}

// The engine itself forgets live changes at every seek and file.
TEST(boost_survives_seeks_and_files) {
    const std::wstring quiet = tone(L"quiet.flac", L"0.4");
    float reference = 0;
    for (const int how : {0, 1, 2, 3}) {
        const Recording r = record(quiet, [&](Stage& s) {
            s.player().setAudio(volume(110));
            s.run(50);
            s.player().setAudio(volume(200));
            s.run(50);
            if (how == 1) s.seek(5);
            if (how == 2) s.open(quiet);
            if (how == 3) { s.player().setAbLoop(1.0, 60.0); s.run(400); }
            s.run(100);
        });
        const float level = r.peak(.97, 1);
        if (!how) reference = level;
        CHECK_NEAR(level, reference, .02);
    }
    std::printf("  level %.3f\n", reference);
}

// ------------------------------------------------------------------------------------------- speed and stability

TEST(two_hundred_seeks) {
    const std::wstring path = film();
    Stage s;
    REQUIRE(s.open(path));
    CallTimer timed;
    for (int i = 0; i < 200; ++i) {
        timed("seek", [&] { s.player().seek((i * 7) % 29, i % 3 != 0); });
        if (i % 10 == 0) timed("pause", [&] { s.player().setPaused(i % 20 == 0); });
        s.run(i % 5);
    }
    s.player().setPaused(false);
    REQUIRE(s.seek(15));
    s.run(500);
    CHECK_NEAR(s.state().position, 15.5, .3);
    std::printf("  longest call %.2f ms, longest pump %.2f ms\n", timed.longest, std::ranges::max(s.pumpMs));
    CHECK(timed.slow <= kHiccups);
    CHECK(std::ranges::count_if(s.pumpMs, [](double ms) { return ms > kLimitMs; }) <= kHiccups);
}

TEST(no_call_blocks_the_window) {
    const std::wstring path = film(), other = corners(), song = tone(L"quiet.flac", L"0.4");
    Stage s;
    CallTimer timed;
    Player& p = s.player();
    timed("load before ready", [&] { p.load(path); });
    REQUIRE(s.waitFor(PlayerEvent::PlaybackRestart));
    for (int round = 0; round < 10; ++round) {
        timed("load", [&] { p.load(round % 3 == 0 ? path : round % 3 == 1 ? other : song); });
        s.run(round * 15);
        timed("setAudio", [&] { p.setAudio(volume(100 + 10 * round)); });
        timed("setRotation", [&] { p.setRotation(round * 90); });
        timed("setMirror", [&] { p.setMirror(round & 1, round & 2); });
        timed("setCrop", [&] { p.setCrop({.1, 0, 0, .1}); });
        timed("setAspect", [&] { p.setAspect("4:3"); });
        timed("setPicture", [&] { p.setPicture({.contrast = round}); });
        timed("setAbLoop", [&] { p.setAbLoop(1.0, 2.0); });
        timed("setSpeed", [&] { p.setSpeed(1.5); });
        timed("frameStep", [&] { p.frameStep(round & 1); });
        timed("selectTrack", [&] { p.selectTrack(TrackType::Audio, 1); });
        timed("showMessage", [&] { p.showMessage(L"Text"); });
        timed("addSubtitle", [&] { p.addSubtitle(folder() / "extra.srt"); });
        timed("setMuted", [&] { p.setMuted(round & 1); });
        s.run(60);
        timed("stop", [&] { p.stop(); });
    }
    std::printf("  longest call %.2f ms (%s), longest pump %.2f ms\n", timed.longest, timed.slowest.c_str(), std::ranges::max(s.pumpMs));
    CHECK(timed.slow <= kHiccups);
    CHECK(std::ranges::count_if(s.pumpMs, [](double ms) { return ms > kLimitMs; }) <= kHiccups);
}

TEST(shuts_down_fast) {
    const std::wstring path = film();
    const auto measure = [](const char* when, const std::function<void(Stage&)>& use) {
        Stage s;
        use(s);
        const double ms = s.shutDown();
        std::printf("  %s: %.0f ms\n", when, ms);
        CHECK(ms < 1000);
    };
    measure("at once", [](Stage&) {});
    measure("after 50 ms", [](Stage& s) { s.run(50); });
    measure("when ready", [](Stage& s) { s.waitFor(PlayerEvent::Ready); });
    measure("while opening", [&](Stage& s) { s.waitFor(PlayerEvent::Ready); s.player().load(path); });
    measure("while playing", [&](Stage& s) { s.open(path); s.run(200); });
    measure("while seeking", [&](Stage& s) { s.open(path); for (int i = 0; i < 20; ++i) s.player().seek(i, true); });
}

#include "player_subtitles.inl"
#include "player_security.inl"

int main(int argc, char** argv) {
    const std::string_view mode = argc > 1 ? argv[1] : "";
    if (mode == "--load-engine") return loadEngineAlone();
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);     // as hardenProcess() does
    SetEnvironmentVariableA("ATOM_AO", "null");
    SetCurrentDirectoryW(folder().c_str());
    setDataRoot(folder() / "data");
    fs::create_directories(folder() / "data");
    return mode == "--close-hanging" ? closeWhileHanging() : atom::test::run(argc, argv);
}
