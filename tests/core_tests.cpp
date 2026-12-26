// Unit tests of src/core. Usage: core_tests [part of a test name]
#include <windows.h>

#include <algorithm>
#include <clocale>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <sstream>
#include <thread>

#include "check.h"
#include "core/ab_loop.h"
#include "core/audio_chain.h"
#include "core/format.h"
#include "core/json.h"
#include "core/log.h"
#include "core/media_types.h"
#include "core/memory_cap.h"
#include "core/playlist.h"
#include "core/release_feed.h"
#include "core/seek.h"
#include "core/settings.h"
#include "core/sha256.h"
#include "core/test_switches.h"
#include "core/update_keys.h"
#include "core/version.h"
#include "signing.h"

using namespace atom;
namespace fs = std::filesystem;

namespace {

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

std::string readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

void writeFile(const fs::path& path, std::string_view text = "x") { std::ofstream(path, std::ios::binary) << text; }

// An empty folder that disappears again.
class TempFolder {
public:
    TempFolder() : path_(fs::temp_directory_path() / (L"atom core " + std::to_wstring(GetCurrentProcessId()))) {
        fs::remove_all(path_);
        fs::create_directories(path_);
    }
    ~TempFolder() {
        std::error_code ignored;
        fs::remove_all(L"\\\\?\\" + path_.wstring(), ignored);
    }
    const fs::path& path() const { return path_; }
private:
    fs::path path_;
};

void run(const std::wstring& command) {
    std::wstring line = L"cmd.exe /d /c \"" + command + L" >nul 2>&1\"";
    STARTUPINFOW startup{.cb = sizeof startup};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) return;
    WaitForSingleObject(process.hProcess, INFINITE);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

std::string replaced(std::string text, std::string_view from, std::string_view to) {
    const size_t at = text.find(from);
    return at == text.npos ? text : text.replace(at, from.size(), to);
}

// ---- seek ----

constexpr SeekRange kFile{0, 120};
constexpr SeekRange kLong{0, 7200};

SeekController at(double position) {
    SeekController c;
    c.setPosition(position);
    return c;
}

bool is(const std::optional<SeekCommand>& command, double target, bool exact) {
    return command && command->target == target && command->exact == exact;
}

// Makes the controller measure that an exact seek in this file takes `cost` ms.
void learnExactCost(SeekController& c, double position, double cost) {
    c.seekTo(position, false, kLong, 0);
    c.onPlaybackRestart(cost);
}

}  // namespace

TEST(seek_single_tap_is_exact) {
    auto c = at(42.5);
    const auto r = c.skip(10, kFile, 1000);
    CHECK(is(r.command, 52.5, true));
    CHECK(!r.hitStart && !r.hitEnd);
    CHECK(c.pending());
    CHECK_EQ(c.displayPosition(), 52.5);
    CHECK(!c.onPlaybackRestart(1100));
    CHECK(!c.pending());
    CHECK_EQ(c.displayPosition(), 52.5);
    CHECK(!c.nextDeadline());
}

TEST(seek_three_quick_taps_add_up) {
    auto c = at(42.5);
    CHECK(is(c.skip(10, kFile, 0).command, 52.5, true));
    CHECK(is(c.skip(10, kFile, 100).command, 62.5, false));     // nobody waits for a picture that is out of date
    CHECK(!c.skip(10, kFile, 200).command);             // the preview is on its way
    CHECK_EQ(c.displayPosition(), 72.5);                // right after the third tap
    CHECK(is(c.onPlaybackRestart(250), 72.5, false));   // still a burst: preview
    CHECK(!c.onPlaybackRestart(300));                   // preview shown, 100 ms of quiet so far
    REQUIRE(c.nextDeadline().has_value());
    CHECK_EQ(*c.nextDeadline(), 200 + SeekController::kSettleMs);
    CHECK(!c.onTimer(350));
    CHECK(is(c.onTimer(360), 72.5, true));
    CHECK(!c.onPlaybackRestart(500));
    CHECK(!c.pending());
    CHECK_EQ(c.displayPosition(), 72.5);
}

TEST(seek_burst_after_landing_previews_at_once) {
    auto c = at(100);
    CHECK(is(c.skip(-10, kLong, 0).command, 90, true));
    c.onPlaybackRestart(80);
    CHECK(is(c.skip(-10, kLong, 150).command, 80, false));
    c.onPlaybackRestart(190);
    CHECK(is(c.onTimer(310), 80, true));
}

TEST(seek_taps_apart_are_each_exact) {
    auto c = at(100);
    for (int i = 1; i <= 5; ++i) {
        CHECK(is(c.skip(10, kLong, i * 250.0).command, 100 + i * 10, true));
        CHECK(!c.onPlaybackRestart(i * 250.0 + 120));
    }
}

TEST(seek_a_tap_overtakes_a_running_exact_seek) {
    auto c = at(100);
    CHECK(is(c.skip(10, kLong, 0).command, 110, true));
    CHECK(is(c.skip(10, kLong, 250).command, 120, false));
    CHECK(is(c.onPlaybackRestart(275), 120, true));     // not a burst: no need to wait for more taps
    CHECK(is(c.skip(10, kLong, 500).command, 130, false));
    CHECK(is(c.onPlaybackRestart(525), 130, true));
    CHECK(!c.onPlaybackRestart(800));
    CHECK(!c.pending());
    CHECK_EQ(c.displayPosition(), 130.0);
}

TEST(seek_a_tap_that_changes_nothing_overtakes_nothing) {
    auto c = at(110);
    CHECK(is(c.skip(10, kFile, 0).command, 119.96, true));
    CHECK(!c.skip(10, kFile, 100).command);             // already on the way to the end
    CHECK(!c.onPlaybackRestart(200));
    CHECK(!c.pending());
}

TEST(seek_stops_at_the_start) {
    auto c = at(4);
    const auto r = c.skip(-10, kFile, 0);
    CHECK(is(r.command, 0, true));
    CHECK(r.hitStart && !r.hitEnd);
}

TEST(seek_stops_at_the_end) {
    auto c = at(115);
    const auto r = c.skip(10, kFile, 0);
    CHECK(r.command && r.command->exact);
    CHECK_NEAR(c.displayPosition(), 119.96, 1e-9);
    CHECK(r.hitEnd && !r.hitStart);
}

TEST(seek_unknown_length_has_no_end) {
    auto c = at(115);
    const auto r = c.skip(60, SeekRange{}, 0);
    CHECK(is(r.command, 175, true));
    CHECK(!r.hitEnd);
}

TEST(seek_stays_inside_a_loop) {
    constexpr SeekRange loop{20, 30};
    auto right = at(25);
    CHECK(right.skip(10, loop, 0).hitEnd);
    CHECK_NEAR(right.displayPosition(), 29.96, 1e-9);
    auto left = at(25);
    CHECK(left.skip(-10, loop, 0).hitStart);
    CHECK_EQ(left.displayPosition(), 20.0);
    auto tiny = at(5);
    tiny.skip(10, SeekRange{5, 5.02}, 0);               // shorter than the end margin
    CHECK_EQ(tiny.displayPosition(), 5.0);
}

TEST(seek_nothing_to_do_at_an_edge) {
    for (const double position : {119.92, 119.96, 120.0}) {   // last frame held
        auto c = at(position);
        for (int i = 0; i < 20; ++i) {
            const auto r = c.skip(10, kFile, i * 300.0);
            CHECK(!r.command);
            CHECK(r.hitEnd);
        }
        CHECK(!c.pending());
        CHECK_EQ(c.displayPosition(), position);
        CHECK(is(c.skip(-10, kFile, 9000).command, position - 10, true));
    }
    auto start = at(0);
    CHECK(!start.skip(-10, kFile, 0).command);
    CHECK(start.skip(-10, kFile, 33).hitStart);
    CHECK(is(at(0.033).skip(-10, kFile, 0).command, 0, true));   // the second frame is not the first
}

TEST(seek_holding_left_at_the_start_lets_the_film_play) {
    auto c = at(4);
    int commands = 0;
    double now = 0;
    for (; now < 3000; now += 33) {
        commands += c.skip(-10, kFile, now).command.has_value();
        if (now > 100) {
            c.onPlaybackRestart(now);
            c.setPosition((now - 100) / 1000);
        }
    }
    CHECK_EQ(commands, 1);
    CHECK_NEAR(c.displayPosition(), 2.87, 0.05);
    CHECK(is(c.skip(-10, kFile, now + 500).command, 0, true));   // a new tap starts over
}

TEST(seek_holding_at_the_end_settles_while_held) {
    auto c = at(100);
    int commands = 0;
    for (double now = 0; now < 2000; now += 33) {
        commands += c.skip(10, kFile, now).command.has_value();
        commands += c.onPlaybackRestart(now + 10).has_value();
        if (c.nextDeadline() && *c.nextDeadline() <= now + 20) commands += c.onTimer(now + 20).has_value();
    }
    CHECK(!c.pending());
    CHECK(commands <= 4);
    CHECK_NEAR(c.displayPosition(), 119.96, 1e-9);
}

TEST(seek_slow_files_preview_first) {
    auto c = at(0);
    learnExactCost(c, 100, 900);
    CHECK(is(c.skip(10, kLong, 5000).command, 110, false));
    CHECK(is(c.onPlaybackRestart(5050), 110, true));
    CHECK(!c.onPlaybackRestart(6000));
    CHECK(!c.pending());
    CHECK(is(c.skip(10, kLong, 9000).command, 120, false));
    CHECK(is(c.onPlaybackRestart(9040), 120, true));
    CHECK(is(c.skip(10, kLong, 9100).command, 130, false));     // a burst: overtakes, and then waits for more taps
    CHECK(!c.onPlaybackRestart(9140));
    CHECK(is(c.onTimer(9260), 130, true));
}

TEST(seek_previews_always_if_told_so) {
    auto c = at(0);
    c.previewAlways();
    for (int i = 0; i < 5; ++i) {                       // the exact ones are fast, but the next may not be
        CHECK(is(c.skip(10, kLong, 1000 * i).command, 10 * (i + 1), false));
        CHECK(is(c.onPlaybackRestart(1000 * i + 20), 10 * (i + 1), true));
        CHECK(!c.onPlaybackRestart(1000 * i + 25));
    }
    c.reset();
    c.setPosition(0);
    CHECK(is(c.skip(10, kLong, 5000).command, 10, true));
}

TEST(seek_overtaken_exact_seeks_count_as_slow) {
    auto c = at(100);
    c.skip(10, kLong, 0);
    c.skip(10, kLong, 800);                             // the first one ran for 800 ms and was not there yet
    c.onPlaybackRestart(825);
    c.onPlaybackRestart(900);
    CHECK(is(c.skip(10, kLong, 2000).command, 130, false));
}

TEST(seek_fast_files_never_preview_single_taps) {
    auto c = at(0);
    learnExactCost(c, 100, 280);
    CHECK(is(c.skip(10, kLong, 5000).command, 110, true));
}

TEST(seek_one_hiccup_is_forgotten) {
    auto c = at(0);
    learnExactCost(c, 100, 900);
    int previewedTaps = 0;
    for (double now = 5000; previewedTaps < 10; now += 1000, ++previewedTaps) {
        const auto command = c.skip(10, kLong, now).command;
        REQUIRE(command.has_value());
        if (command->exact) break;
        c.onPlaybackRestart(now + 40);
        c.onPlaybackRestart(now + 140);                 // this exact seek took 100 ms
    }
    CHECK(previewedTaps > 1 && previewedTaps < 10);
}

TEST(seek_target_survives_stale_position_reports) {
    auto c = at(42.5);
    c.skip(10, kFile, 0);
    c.setPosition(42.6);
    CHECK_EQ(c.displayPosition(), 52.5);
    c.skip(10, kFile, 100);
    CHECK_EQ(c.displayPosition(), 62.5);
    c.setPosition(52.5);
    c.onPlaybackRestart(150);
    c.onPlaybackRestart(200);
    c.onTimer(260);
    c.onPlaybackRestart(300);
    CHECK_EQ(c.displayPosition(), 62.5);
    c.setPosition(62.6);
    CHECK_EQ(c.displayPosition(), 62.6);
}

TEST(seek_a_report_a_little_behind_does_not_move_a_landed_position) {
    constexpr double kLag = 0.25;
    auto c = at(42.5);
    for (int i = 1; i <= 6; ++i) {                      // paused: what the silent output reports would add up
        const double target = i % 2 ? 52.5 : 42.5, now = i * 500;
        CHECK(is(c.skip(i % 2 ? 10 : -10, kFile, now).command, target, true));
        c.onPlaybackRestart(now + 40);
        c.setPosition(target - 0.18, kLag);
        c.setPosition(target - 0.17, kLag);
        CHECK_EQ(c.displayPosition(), target);
    }
    c.setPosition(42.6, kLag);                          // ahead: it has played on
    CHECK_EQ(c.displayPosition(), 42.6);
    c.setPosition(42.5, kLag);                          // and is no longer where the skip went
    CHECK_EQ(c.displayPosition(), 42.5);

    c.skip(10, kFile, 9000);
    c.onPlaybackRestart(9040);
    c.setPosition(52.2, kLag);                          // too far for that
    CHECK_EQ(c.displayPosition(), 52.2);

    c.skip(10, kFile, 10000);
    c.onPlaybackRestart(10040);
    c.setPosition(62.1);                                // playing: every report counts
    CHECK_EQ(c.displayPosition(), 62.1);
    c.setPosition(62.0, kLag);
    CHECK_EQ(c.displayPosition(), 62.0);
}

// The engine gets a target with six decimals, so what it reports may be up to half a microsecond ahead.
TEST(seek_a_rounded_report_does_not_move_a_landed_position) {
    constexpr double kLag = 0.25, kRounded = 0.0000005;
    auto c = at(42.5);
    for (int i = 1; i <= 6; ++i) {
        const double target = i % 2 ? 52.5 : 42.5, now = i * 500;
        CHECK(is(c.skip(i % 2 ? 10 : -10, kFile, now).command, target, true));
        c.onPlaybackRestart(now + 40);
        c.setPosition(target + kRounded, kLag);
        c.setPosition(target - 0.18, kLag);
        CHECK_EQ(c.displayPosition(), target);
    }
}

TEST(seek_held_key) {
    constexpr int kTaps = 61;                           // every 33 ms for 2 s
    for (const double exactMs : {120.0, 1100.0}) {
        auto c = at(1000);
        std::vector<SeekCommand> whileHeld, after;
        std::optional<double> restartAt;
        double now = 0, nextTap = 0;
        int taps = 0;
        const auto send = [&](const std::optional<SeekCommand>& command) {
            if (!command) return;
            restartAt = now + (command->exact ? exactMs : 45);
            (taps < kTaps ? whileHeld : after).push_back(*command);
        };
        for (; now < 8000; ++now) {
            if (restartAt && now >= *restartAt) { restartAt.reset(); send(c.onPlaybackRestart(now)); }
            if (c.nextDeadline() && now >= *c.nextDeadline()) send(c.onTimer(now));
            if (taps < kTaps && now >= nextTap) {
                send(c.skip(10, kLong, now).command);
                ++taps;
                nextTap += 33;
                CHECK_EQ(c.displayPosition(), 1000.0 + 10 * taps);
            }
        }
        REQUIRE(!whileHeld.empty() && !after.empty());
        CHECK(whileHeld.front().exact);                 // the first press cannot know that it will be held
        for (size_t i = 1; i < whileHeld.size(); ++i) CHECK(!whileHeld[i].exact);
        CHECK(is(after.back(), 1000 + 10 * kTaps, true));
        CHECK_EQ(std::count_if(after.begin(), after.end(), [](const SeekCommand& s) { return s.exact; }), 1);
        CHECK(!c.pending());
        CHECK(whileHeld.size() <= 2 + kTaps * 33 / 45);     // the first press, then one preview after the other
        std::printf("  exact %.0f ms: %zu commands while held, %zu after\n", exactMs, whileHeld.size(), after.size());
    }
}

TEST(seek_missing_restart_does_not_block) {
    auto c = at(42.5);
    c.skip(10, kFile, 0);
    c.skip(10, kFile, 100);
    REQUIRE(c.nextDeadline().has_value());
    CHECK_EQ(*c.nextDeadline(), 3100.0);
    CHECK(!c.onTimer(3099));
    CHECK(is(c.onTimer(3100), 62.5, true));             // the preview is lost: exact at once
    CHECK(!c.onTimer(6100));
    CHECK(!c.pending());
    CHECK_EQ(c.displayPosition(), 62.5);

    auto late = at(42.5);                               // no timer came: the next tap notices
    late.skip(10, kFile, 0);
    CHECK(late.skip(10, kFile, 4000).command.has_value());
    CHECK_EQ(late.displayPosition(), 62.5);
}

TEST(seek_drag) {
    auto c = at(10);
    CHECK(is(c.seekTo(50, true, kFile, 0).command, 50, false));
    CHECK(!c.seekTo(55, true, kFile, 10).command);
    CHECK(!c.seekTo(60, true, kFile, 20).command);
    CHECK_EQ(c.displayPosition(), 60.0);
    CHECK(is(c.onPlaybackRestart(50), 60, false));
    CHECK(!c.seekTo(61, false, kFile, 70).command);
    CHECK(is(c.onPlaybackRestart(90), 61, true));       // released: exact as soon as possible
    CHECK(!c.onPlaybackRestart(200));
    CHECK_EQ(c.displayPosition(), 61.0);

    auto rest = at(10);                                 // the mouse rests while the button is down
    rest.seekTo(50, true, kFile, 0);
    rest.onPlaybackRestart(40);
    CHECK(is(rest.onTimer(160), 50, true));
    rest.onPlaybackRestart(250);
    CHECK(!rest.seekTo(50, true, kFile, 300).command);  // no flicker back to a keyframe
    CHECK(is(rest.seekTo(51, true, kFile, 310).command, 51, false));
    rest.onPlaybackRestart(340);
    CHECK(is(rest.onTimer(470), 51, true));
    CHECK(is(rest.seekTo(60, true, kFile, 480).command, 60, false));    // moves on at once
    rest.onPlaybackRestart(510);
    CHECK(is(rest.onTimer(640), 60, true));
    CHECK(!rest.seekTo(61, false, kFile, 650).command); // released beside it: the picture is near, so no step back to a keyframe
    CHECK(is(rest.onPlaybackRestart(800), 61, true));
}

TEST(seek_click_on_the_timeline) {
    auto c = at(10);
    CHECK(is(c.seekTo(50, false, kFile, 0).command, 50, true));
    auto end = at(10);
    CHECK(end.seekTo(120, false, kFile, 0).hitEnd);
    CHECK_NEAR(end.displayPosition(), 119.96, 1e-9);

    auto slow = at(0);
    learnExactCost(slow, 100, 900);
    CHECK(is(slow.seekTo(300, false, kLong, 5000).command, 300, false));
    CHECK(is(slow.onPlaybackRestart(5040), 300, true));
    slow.onPlaybackRestart(5900);
    CHECK(is(slow.seekTo(400, true, kLong, 9000).command, 400, false));
    slow.onPlaybackRestart(9040);
    CHECK(is(slow.seekTo(401, false, kLong, 9060).command, 401, true));   // end of a drag: the picture is already near
}

TEST(seek_reset_forgets_everything) {
    auto c = at(0);
    learnExactCost(c, 100, 900);
    c.skip(10, kLong, 5000);
    c.reset();
    CHECK(!c.pending());
    CHECK(!c.nextDeadline());
    CHECK_EQ(c.displayPosition(), 0.0);
    CHECK(!c.onPlaybackRestart(5010));                  // belongs to the old file
    CHECK(is(c.skip(10, kLong, 5050).command, 10, true));   // neither a burst nor slow
}

// Random taps, drags, restarts and timers against a plain model of what must happen.
TEST(seek_random_against_model) {
    std::mt19937 random(20261220);
    const auto uniform = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
    const auto chance = [&](double p) { return uniform(0, 1) < p; };

    SeekController c;
    double now = 0, position = 60, sentAt = 0, lastTap = -1e9, settleUntil = 0;
    std::optional<double> target, cutAt;
    std::optional<SeekCommand> inFlight, last;
    SeekRange range = kFile;
    bool shown = false;                                  // a preview of the current target is on screen
    bool landed = false;                                 // position is where an exact seek went
    size_t landings = 0, previews = 0, exacts = 0, edgeStays = 0, timeouts = 0;
    c.setPosition(position);

    const auto display = [&] { return target.value_or(position); };
    const auto timedOut = [&] { return inFlight && now - sentAt >= 3000; };
    const auto finish = [&] {
        const SeekCommand done = *inFlight;
        inFlight.reset();
        if (done.target != target) return;
        shown = !done.exact;
        if (done.exact) {
            CHECK(last && last->exact && last->target == done.target);   // every burst ends exact, on the final target
            position = *target;
            landed = true;
            target.reset();
            ++landings;
        }
    };
    const auto expire = [&] { if (timedOut()) { finish(); ++timeouts; } };
    const auto take = [&](const std::optional<SeekCommand>& command) {
        if (!command) return;
        CHECK(!inFlight || (inFlight->exact && inFlight->target != *target && !command->exact));   // only a preview overtakes
        CHECK(target && command->target == *target);     // always the newest target
        CHECK(!command->exact || now >= settleUntil);    // never exact in the middle of a burst
        CHECK(command->exact || !shown);                 // never the same preview twice
        inFlight = last = command;
        sentAt = now;
        ++(command->exact ? exacts : previews);
    };
    const auto clampTo = [&](double seconds) { return std::max(range.start, std::min(seconds, range.end - SeekController::kEndMargin)); };

    const auto tap = [&](double delta) {
        expire();
        const double sum = display() + delta, goal = clampTo(sum);
        const bool burst = now - lastTap < SeekController::kBurstGapMs, cut = goal != sum;
        const double tolerance = sum > goal ? 0.1 : 0;   // the start is reached exactly
        const bool stays = cut && !target && ((burst && cutAt == goal) || std::abs(position - goal) <= tolerance);
        lastTap = now;
        cutAt = cut ? std::optional(goal) : std::nullopt;
        edgeStays += stays;
        if (!stays && target != goal) {
            target = goal;
            shown = false;
            settleUntil = burst ? now + SeekController::kSettleMs : 0;
        }
        const auto result = c.skip(delta, range, now);
        CHECK_EQ(result.hitStart, sum < range.start);
        CHECK_EQ(result.hitEnd, sum > range.end - SeekController::kEndMargin);
        take(result.command);
    };
    const auto drag = [&](bool dragging) {
        expire();
        const double goal = clampTo(uniform(range.start - 5, range.end + 5));
        if (!dragging || display() != goal) {            // moving the mouse beyond the edge changes nothing
            target = goal;
            shown = false;
            settleUntil = dragging ? now + SeekController::kSettleMs : 0;
        }
        cutAt.reset();
        take(c.seekTo(goal, dragging, range, now).command);
    };
    const auto restart = [&] { if (inFlight) finish(); take(c.onPlaybackRestart(now)); };
    const auto timer = [&] { expire(); take(c.onTimer(now)); };
    const auto report = [&] {
        const double p = chance(0.5) ? position + uniform(-0.4, 0.1) : uniform(0, 120), lag = chance(0.5) ? 0.25 : 0;
        const bool behind = landed && p <= position && p >= position - lag;
        if (!target && !behind) position = p, landed = false;
        c.setPosition(p, lag);
    };

    std::discrete_distribution<int> action{30, 8, 25, 20, 8, 5, 2, 1, 1};
    const int failuresBefore = test::failures;
    for (int step = 0; step < 100'000 && test::failures == failuresBefore; ++step) {
        now += chance(0.02) ? uniform(0, 4000) : uniform(0, 120);
        switch (action(random)) {
            case 0: tap(chance(0.5) ? 10 : -10); break;
            case 1: tap(std::round(uniform(-60, 60))); break;
            case 2: restart(); break;
            case 3: if (c.nextDeadline() && now >= *c.nextDeadline()) timer(); break;
            case 4: report(); break;
            case 5: drag(chance(0.7)); break;
            case 6: timer(); break;                      // too early: must be harmless
            case 7: range = chance(0.5) ? kFile : SeekRange{20, 30}; break;
            case 8:                                      // let it come to rest
                for (int sent = 0; c.pending(); ++sent) {
                    REQUIRE(sent < 12 && c.nextDeadline());
                    if (inFlight && chance(0.9)) {
                        now += uniform(5, 1500);
                        if (timedOut()) timer(); else restart();
                    } else {
                        now = std::max(now, *c.nextDeadline());
                        timer();
                    }
                }
                break;
        }
        CHECK_EQ(c.displayPosition(), display());
        CHECK_EQ(c.pending(), target.has_value());
        CHECK(!c.pending() || c.nextDeadline());         // never stuck
        if (test::failures != failuresBefore) std::printf("  at step %d\n", step);
    }
    std::printf("  %zu landings, %zu previews, %zu exact, %zu at an edge, %zu timeouts\n", landings, previews, exacts, edgeStays, timeouts);
    CHECK(landings > 3000 && previews > 3000 && edgeStays > 100 && timeouts > 100);
}

// ---- playlist ----

namespace {
std::wstring order(const Playlist& list) {
    std::wstring out;
    for (size_t i = 0; i < list.size(); ++i) out += list.at(i).title;
    return out;
}
Playlist letters(const std::wstring& names, size_t current = Playlist::npos) {
    Playlist list;
    std::vector<std::wstring> paths;
    for (const wchar_t c : names) paths.push_back(L"C:\\clips\\" + std::wstring(1, c));
    list.add(paths);
    list.setCurrent(current);
    return list;
}
}  // namespace

TEST(playlist_add) {
    auto list = letters(L"ab", 1);
    CHECK_EQ(list.add({L"D:/x/c", L"d"}, 1), size_t{1});
    CHECK_EQ(order(list), L"acdb");
    CHECK_EQ(list.current(), size_t{3});                 // still b
    CHECK_EQ(list.add({L"e"}), size_t{4});
    CHECK_EQ(list.add({L"f"}, 99), size_t{5});
    CHECK_EQ(list.add({}), Playlist::npos);
    CHECK_EQ(order(list), L"acdbef");
    CHECK_EQ(list.at(0).path, L"C:\\clips\\a");
    CHECK_EQ(list.at(0).duration, -1.0);
}

// "Holiday<turn the text round>4pm.trailer.mkv" looks like another name with another ending.
TEST(playlist_shows_names_as_they_are) {
    Playlist list;
    const std::wstring tricky = L"C:\\v\\Holiday\u202E4pm\u2066.trailer\u2028.mkv", persian = L"\u0645\u06CC\u200C\u0631\u0648\u0645.mkv", longName = std::wstring(250, L'a') + L".mkv";
    list.add({tricky, L"C:\\v\\" + persian, L"C:\\v\\" + longName});
    CHECK_EQ(list.at(0).title, L"Holiday4pm.trailer.mkv");
    CHECK_EQ(list.at(0).path, tricky);                   // opened by its real name
    CHECK_EQ(list.at(1).title, persian);                 // real languages need some of these characters
    CHECK_EQ(list.at(2).title, longName);
}

TEST(playlist_ids_are_never_reused) {
    auto list = letters(L"ab");
    const uint32_t b = list.at(1).id;
    list.clear();
    CHECK(list.empty());
    CHECK_EQ(list.current(), Playlist::npos);
    list.add({L"c"});
    CHECK(list.at(0).id > b);
    CHECK_EQ(list.indexOf(b), Playlist::npos);
    list.setTitle(b, L"gone");                           // unknown ids are ignored
    list.setDuration(list.at(0).id, 12.5);
    list.setTitle(list.at(0).id, L"C major");
    CHECK_EQ(list.at(0).duration, 12.5);
    CHECK_EQ(list.at(0).title, L"C major");
}

TEST(playlist_remove) {
    auto list = letters(L"abcdef", 3);
    auto r = list.remove({0, 5, 5, 77});
    CHECK(!r.currentRemoved);
    CHECK_EQ(r.replacement, Playlist::npos);
    CHECK_EQ(order(list), L"bcde");
    CHECK_EQ(list.at(list.current()).title, L"d");

    r = list.remove({2, 0});                             // b and the current d
    CHECK(r.currentRemoved);
    CHECK_EQ(order(list), L"ce");
    CHECK_EQ(r.replacement, size_t{1});                  // e
    CHECK_EQ(list.current(), Playlist::npos);

    list.setCurrent(1);
    r = list.remove({1});
    CHECK(r.currentRemoved);
    CHECK_EQ(r.replacement, Playlist::npos);             // nothing follows
    CHECK(!list.remove({}).currentRemoved);
}

TEST(playlist_move_around_the_current_item) {
    auto list = letters(L"abcdef", 2);
    const auto current = [&] { return list.at(list.current()).title; };
    CHECK_EQ(list.move({0}, 4), size_t{3});
    CHECK_EQ(order(list), L"bcdaef");
    CHECK_EQ(current(), L"c");
    CHECK_EQ(list.move({5, 1}, 0), size_t{0});           // c and f, order kept
    CHECK_EQ(order(list), L"cfbdae");
    CHECK_EQ(current(), L"c");
    CHECK_EQ(list.move({0, 2}, 6), size_t{4});
    CHECK_EQ(order(list), L"fdaecb");
    CHECK_EQ(current(), L"c");
    CHECK_EQ(list.move({1, 2}, 2), size_t{1});           // dropped onto itself
    CHECK_EQ(order(list), L"fdaecb");
    CHECK_EQ(list.move({9}, 0), Playlist::npos);
}

TEST(playlist_repeat_off) {
    auto list = letters(L"abc", 0);
    CHECK(list.nextAfterEnd() == size_t{1});
    list.setFailed(list.at(1).id, true);
    CHECK(list.nextAfterEnd() == size_t{2});
    CHECK(list.nextForUser() == size_t{2});
    list.setCurrent(2);
    CHECK(!list.nextAfterEnd());
    CHECK(!list.nextForUser());
    CHECK(list.previousForUser() == size_t{0});
    list.setCurrent(0);
    CHECK(!list.previousForUser());
    CHECK(!list.setCurrent(3));
    CHECK_EQ(list.current(), size_t{0});
}

TEST(playlist_repeat_one) {
    auto list = letters(L"ab", 0);
    list.setRepeat(RepeatMode::One);
    CHECK(list.nextAfterEnd() == size_t{0});
    CHECK(list.nextForUser() == size_t{1});
    list.setFailed(list.at(0).id, true);
    CHECK(!list.nextAfterEnd());
    list.setCurrent(1);
    CHECK(!list.nextForUser());
}

TEST(playlist_repeat_all) {
    auto list = letters(L"abc", 2);
    list.setRepeat(RepeatMode::All);
    CHECK(list.nextAfterEnd() == size_t{0});
    CHECK(list.nextForUser() == size_t{0});
    list.setCurrent(0);
    CHECK(list.previousForUser() == size_t{2});
    list.setFailed(list.at(1).id, true);
    list.setFailed(list.at(2).id, true);
    CHECK(list.nextAfterEnd() == size_t{0});             // the only playable one: again
    CHECK(list.previousForUser() == size_t{0});
    list.setFailed(list.at(0).id, true);
    CHECK(!list.nextAfterEnd());
    CHECK(!list.nextForUser());
    CHECK(!list.previousForUser());
    CHECK(!list.first());
}

TEST(playlist_without_current) {
    auto list = letters(L"abc");
    list.setFailed(list.at(0).id, true);
    CHECK(list.first() == size_t{1});
    CHECK(list.nextForUser() == size_t{1});
    CHECK(!list.previousForUser());
    CHECK(!list.nextAfterEnd());
    CHECK(!Playlist().first());
    CHECK(Playlist::nextMode(RepeatMode::Off) == RepeatMode::One);
    CHECK(Playlist::nextMode(RepeatMode::One) == RepeatMode::All);
    CHECK(Playlist::nextMode(RepeatMode::All) == RepeatMode::Off);
}

// ---- A-B loop ----

TEST(ab_loop_press) {
    AbLoop loop;
    CHECK(loop.stage() == AbLoop::Stage::Off);
    CHECK(loop.press(10));
    CHECK(loop.stage() == AbLoop::Stage::ASet);
    CHECK(!loop.active());
    CHECK(loop.press(20));
    CHECK(loop.active());
    CHECK(loop.a() == 10.0 && loop.b() == 20.0);
    CHECK(loop.press(15));
    CHECK(loop.stage() == AbLoop::Stage::Off);
    CHECK(!loop.a() && !loop.b());

    loop.press(20);
    loop.press(10);                                      // B before A: swapped
    CHECK(loop.a() == 10.0 && loop.b() == 20.0);
}

TEST(ab_loop_refuses_tiny_sections) {
    AbLoop loop;
    loop.press(10);
    CHECK(!loop.press(10.1));
    CHECK(!loop.press(9.9));
    CHECK(loop.stage() == AbLoop::Stage::ASet);
    CHECK(loop.a() == 10.0);
    CHECK(loop.press(10.25));
}

TEST(ab_loop_drag_limits) {
    AbLoop loop;
    loop.dragA(5, 100);                                  // nothing to drag yet
    loop.dragB(5, 100);
    CHECK(loop.stage() == AbLoop::Stage::Off);
    loop.press(10);
    loop.dragB(50, 100);
    CHECK(!loop.active());
    loop.dragA(200, 100);
    CHECK(loop.a() == 99.75);
    loop.dragA(10, 100);
    loop.press(20);
    loop.dragA(-5, 100);
    CHECK(loop.a() == 0.0);
    loop.dragA(50, 100);
    CHECK(loop.a() == 19.75);
    loop.dragB(0, 100);
    CHECK(loop.b() == 20.0);
    loop.dragB(500, 100);
    CHECK(loop.b() == 100.0);
    loop.dragB(500, -1);
    CHECK(loop.b() == 500.0);
}

// ---- sound ----

TEST(audio_chain_only_when_needed) {
    AudioSettings audio;
    CHECK(!needsChain(audio));
    CHECK_EQ(engineVolume(audio), 100);
    audio.volume = 40;
    CHECK(!needsChain(audio));
    CHECK_EQ(engineVolume(audio), 40);
    CHECK_EQ(boostGain(audio), 1.0);
    audio.volume = 200;
    CHECK(needsChain(audio));
    CHECK_EQ(engineVolume(audio), 100);
    CHECK_EQ(boostGain(audio), 8.0);
    audio = {.eqEnabled = true};
    CHECK(needsChain(audio));
}

TEST(audio_chain_gain) {
    AudioSettings audio{.volume = 150, .preampDb = 6};
    CHECK_NEAR(boostGain(audio), 3.375, 1e-9);           // the preamp belongs to the equalizer
    audio.eqEnabled = true;
    CHECK_NEAR(boostGain(audio), 3.375 * 1.99526, 1e-4);
    audio = {.volume = 200, .eqEnabled = true, .preampDb = 20};
    CHECK_EQ(boostGain(audio), 64.0);                    // the limiter's own maximum
}

TEST(audio_chain_text) {
    const AudioSettings audio{.volume = 200, .eqEnabled = true, .bandsDb = {1.5, 0, 0, 0, 0, 0, 0, 0, 0, -12.25}};
    CHECK(std::setlocale(LC_ALL, "de-DE") != nullptr);   // decimal comma
    const std::string chain = buildChain(audio);
    std::setlocale(LC_ALL, "C");
    CHECK(chain.starts_with("@atom:lavfi=["));
    CHECK(chain.find("equalizer@b0=f=60:t=o:w=1.6:g=1.5,") != chain.npos);
    CHECK(chain.find("equalizer@b9=f=16000:t=o:w=0.2:g=-12.25,") != chain.npos);
    CHECK(chain.find(",alimiter@lim=level_in=8:limit=0.95:level=0,") != chain.npos);
    CHECK(chain.ends_with(']'));
}

TEST(audio_chain_updates) {
    AudioSettings from{.volume = 120, .eqEnabled = true}, to = from;
    CHECK(chainUpdates(from, to).empty());
    to.bandsDb[6] = 6;
    auto updates = chainUpdates(from, to);
    REQUIRE(updates.size() == 1);
    CHECK_EQ(updates[0].target, "equalizer@b6");
    CHECK_EQ(updates[0].command, "g");
    CHECK_EQ(updates[0].argument, "6");
    to.volume = 200;
    updates = chainUpdates(from, to);
    REQUIRE(updates.size() == 2);
    CHECK_EQ(updates[1].target, "alimiter@lim");
    CHECK_EQ(updates[1].command, "level_in");
    CHECK_EQ(updates[1].argument, "8");
    from = to;
    to.eqEnabled = false;                                // only the band that was not flat
    updates = chainUpdates(from, to);
    REQUIRE(updates.size() == 1);
    CHECK_EQ(updates[0].argument, "0");
}

TEST(audio_presets) {
    const auto& presets = eqPresets();
    CHECK(presets.size() >= 10);
    CHECK_EQ(presets[0].name, L"Flat");
    CHECK(presets[0].bandsDb == (std::array<double, kEqBands>{}));
    for (const EqPreset& preset : presets) {
        CHECK(std::abs(preset.preampDb) <= kEqRangeDb);
        for (const double gain : preset.bandsDb) CHECK(std::abs(gain) <= kEqRangeDb);
    }
}

// ---- text ----

TEST(format_time) {
    CHECK_EQ(formatTime(0), L"00:00");
    CHECK_EQ(formatTime(96.4), L"01:36");
    CHECK_EQ(formatTime(59.999), L"00:59");
    CHECK_EQ(formatTime(3723), L"1:02:03");
    CHECK_EQ(formatTime(360000), L"100:00:00");
    for (const double unknown : {-1.0, -0.001, kNan, std::numeric_limits<double>::infinity(), 1e300}) CHECK_EQ(formatTime(unknown), L"--:--");
    CHECK_EQ(formatRemaining(96.4, 234.9), L"\u221202:18");
    CHECK_EQ(formatRemaining(130, 120), L"\u221200:00");
    CHECK_EQ(formatRemaining(10, -1), L"--:--");
    CHECK_EQ(formatRemaining(kNan, 10), L"--:--");
}

TEST(format_utf8) {
    const std::wstring text = L"Am\u00E9lie \u2013 \u4E03\u4EBA\u306E\u4F8D \U0001F3AC";
    CHECK_EQ(fromUtf8(toUtf8(text)), text);
    CHECK_EQ(toUtf8(L"\u00E9"), "\xC3\xA9");
    CHECK_EQ(fromUtf8("a\xFF" "b"), L"a\uFFFDb");
    CHECK_EQ(toUtf8(std::wstring(1, wchar_t{0xD800})), "\xEF\xBF\xBD");
    CHECK(toUtf8(L"").empty() && fromUtf8("").empty());
}

TEST(version_parse) {
    CHECK(parseVersion("1.2.3") == (Version{1, 2, 3}));
    CHECK(parseVersion("v10.0.21") == (Version{10, 0, 21}));
    for (const char* bad : {"", "v", "1", "1.2", "1.2.", "1.2.3.4", "1.2.3 ", " 1.2.3", "V1.2.3", "vv1.2.3", "1.2.3-beta", "-1.2.3",
                            "1.-2.3", "+1.2.3", "1..3", "01.2.3", "1.2.03", "99999999999.0.0", "a.b.c"})
        CHECK(!parseVersion(bad));
    CHECK((Version{1, 10, 0} > Version{1, 9, 9}));
    CHECK_EQ(toString({1, 2, 3}), "1.2.3");
    std::string file = readFile(ATOM_ROOT "/VERSION");
    file.erase(file.find_last_not_of(" \r\n") + 1);
    CHECK_EQ(toString(appVersion()), file);
}

// ---- JSON and releases ----

TEST(json_parse) {
    const auto v = json::parse(R"( {"a": [1, -2.5e1, true, null, "x\"\\\/\n\u00e9\ud83d\ude80"], "b": {}, "c": []} )");
    REQUIRE(v.has_value());
    const auto& items = v->array("a");
    REQUIRE(items.size() == 5);
    CHECK_EQ(items[1].number, -25.0);
    CHECK(items[2].boolean);
    CHECK_EQ(items[4].string, "x\"\\/\n\xC3\xA9\xF0\x9F\x9A\x80");
    CHECK(v->find("b") && !v->find("z") && v->array("b").empty() && v->text("a").empty());
    for (const char* bad : {"", " ", "{", "[1,]", "{\"a\"}", "{\"a\":1,}", "[1 2]", "tru", "-", "-inf", "nan", "\"a", "\"\\x\"", "\"\\u12\"",
                            "\"\\ud800\"", "\"\\udc00\"", "[1] x", "{a:1}", "\"\n\"", "'a'"})
        CHECK(!json::parse(bad));
    CHECK(!json::parse(std::string(100'000, '[')));      // no stack overflow
}

TEST(release_json_survives_damage) {
    const std::string feed = readFile(ATOM_ROOT "/tests/data/app_release.json");
    CHECK(pickRelease(feed, {}).has_value());
    for (size_t length = 0; length + 3 < feed.size(); ++length) CHECK(!pickRelease(std::string_view(feed).substr(0, length), {}));
    std::mt19937 random(7);
    for (int i = 0; i < 20'000; ++i) {
        std::string damaged = feed;
        for (int n = 0; n < 3; ++n) damaged[random() % damaged.size()] = static_cast<char>(random() % 256);
        pickRelease(damaged, {});
    }
}

TEST(release_pick) {
    const std::string json = readFile(ATOM_ROOT "/tests/data/app_release.json");
    const auto release = pickRelease(json, {1, 1, 9});
    REQUIRE(release.has_value());
    CHECK(release->version == (Version{1, 2, 0}));
    CHECK_EQ(release->setupName, "AtomPlayer-Setup-1.2.0.exe");
    CHECK_EQ(release->setupSize, uint64_t{31457280});
    const std::string folder = "https://github.com/Dark4pooria/Atom-player/releases/download/v1.2.0/";
    CHECK_EQ(release->setupUrl, folder + "AtomPlayer-Setup-1.2.0.exe");
    CHECK_EQ(release->manifestUrl, folder + "AtomPlayer-1.2.0.update");
    CHECK(!pickRelease(json, {1, 2, 0}));
    CHECK(!pickRelease(json, {2, 0, 0}));                // never a downgrade
}

TEST(release_refuses_unusable_ones) {
    const std::string json = readFile(ATOM_ROOT "/tests/data/app_release.json");
    const auto works = [&](std::string_view from, std::string_view to, bool local = false) {
        const std::string changed = replaced(json, from, to);
        CHECK(changed != json);
        return pickRelease(changed, {1, 0, 0}, local).has_value();
    };
    const std::string setup = "\"AtomPlayer-Setup-1.2.0.exe\"", manifest = "\"AtomPlayer-1.2.0.update\"";
    CHECK(works("Faster", "Slower"));
    CHECK(!works("\"v1.2.0\"", "\"1.2.0\""));
    CHECK(!works("\"v1.2.0\"", "\"v1.2\""));
    CHECK(!works("\"v1.2.0\"", "\"v1.3.0\""));             // no files for it
    CHECK(!works("\"draft\": false", "\"draft\": true"));
    CHECK(!works("\"prerelease\": false", "\"prerelease\": true"));
    CHECK(!works(manifest, "\"AtomPlayer-1.2.1.update\""));
    CHECK(!works(manifest, "\"atomplayer-1.2.0.update\""));
    CHECK(!works(setup, "\"AtomPlayer-Setup-1.2.0.msi\""));
    CHECK(!works(setup, "\"../AtomPlayer-Setup-1.2.0.exe\""));
    for (const char* file : {"AtomPlayer-Setup-1.2.0.exe", "AtomPlayer-1.2.0.update"}) {
        const std::string url = "\"https://github.com/Dark4pooria/Atom-player/releases/download/v1.2.0/" + std::string(file) + "\"";
        CHECK(works(url, "\"https://objects.githubusercontent.com/x\""));
        CHECK(!works(url, "\"https://evil.example/x\""));
        CHECK(!works(url, "\"http://github.com/x\""));
        CHECK(!works(url, "null"));
        CHECK(!works(url, "\"http://127.0.0.1:8000/x\""));
        CHECK(works(url, "\"http://127.0.0.1:8000/x\"", true));
    }
    CHECK(works("31457280", "209715200"));
    for (const char* size : {"0", "209715201", "-1", "1e300", "\"31457280\"", "null"}) CHECK(!works("31457280", size));
    for (const char* bad : {"", "null", "[]", "{}", "not json", "{\"tag_name\": \"v9.0.0\"}", "{\"tag_name\": \"v9.0.0\", \"assets\": [null, 1, []]}",
                            "{\"message\": \"Not Found\", \"status\": \"404\"}"})
        CHECK(!pickRelease(bad, {}));
}

TEST(release_allowed_urls) {
    for (const char* good : {"https://github.com/a/b", "https://api.github.com/repos/x", "HTTPS://GitHub.com/a", "https://github.com",
                             "https://release-assets.githubusercontent.com/x?sig=a%2Bb&x=1", "https://objects.githubusercontent.com/"})
        CHECK(allowedUrl(good, false));
    for (const char* bad : {"", "github.com/a", "http://github.com/a", "ftp://github.com/a", "https://github.com.evil.com/a", "https://evilgithub.com/",
                            "https://evilgithubusercontent.com/", "https://.githubusercontent.com/", "https://github.com@evil.com/",
                            "https://evil.com/github.com", "https://evil.com#github.com", "https://evil.com\\@github.com/", "https://github.com:444/",
                            "https://gist.github.com/", "https://github.com /a", "https://github.com/a\r\nHost: x", "https://127.0.0.1/",
                            "http://127.0.0.1/", "https://"})
        CHECK(!allowedUrl(bad, false));
    CHECK(allowedUrl("http://127.0.0.1:8123/feed", true));
    CHECK(allowedUrl("http://127.0.0.1/feed", true));
    for (const char* bad : {"http://127.0.0.1.evil.com/", "http://127.0.0.1:80@evil.com/", "http://127.0.0.1:/", "http://127.0.0.10/",
                            "http://localhost/", "http://github.com/"})
        CHECK(!allowedUrl(bad, true));
}

// ---- signed updates ----

TEST(sha256) {
    const auto hex = [](std::string_view text, size_t piece) {
        Sha256 hash;
        for (size_t at = 0; at < text.size(); at += piece) hash.add(text.data() + at, std::min(piece, text.size() - at));
        Sha256Digest digest{};
        CHECK(hash.finish(digest));
        return toHex(digest);
    };
    CHECK_EQ(hex("", 1), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK_EQ(hex("abc", 3), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK_EQ(hex("abc", 1), hex("abc", 3));
}

const test::SigningKey& updateKey() { static const test::SigningKey key; return key; }
const std::string kManifest = test::manifestText("1.0.1", 41234567, std::string(60, '0') + "beef");

bool genuine(std::string_view bytes) { return verifyManifest(bytes, {&updateKey().publicKey, 1}).has_value(); }
bool genuineOnceSigned(const std::string& text) { return genuine(updateKey().signManifest(text)); }

TEST(manifest_genuine) {
    const std::string bytes = updateKey().signManifest(kManifest);
    const test::SigningKey other;
    const auto manifest = verifyManifest(bytes, {&updateKey().publicKey, 1});
    REQUIRE(manifest.has_value());
    CHECK(manifest->version == (Version{1, 0, 1}));
    CHECK_EQ(manifest->file, "AtomPlayer-Setup-1.0.1.exe");
    CHECK_EQ(manifest->size, uint64_t{41234567});
    CHECK_EQ(manifest->sha256, std::string(60, '0') + "beef");
    const PublicKey both[] = {other.publicKey, updateKey().publicKey};
    CHECK(verifyManifest(bytes, both).has_value());      // any of the keys will do
    CHECK(genuineOnceSigned(test::manifestText("1.0.1", kMaxSetupBytes, std::string(64, 'a'))));
}

TEST(manifest_signed_by_someone_else) {
    const std::string bytes = updateKey().signManifest(kManifest);
    const test::SigningKey other;
    CHECK(!verifyManifest(bytes, {&other.publicKey, 1}));
    CHECK(!verifyManifest(bytes, {}));
    CHECK(!verifyManifest(bytes, kUpdateKeys));          // a key made here is not the user's
    CHECK(!genuine(other.signManifest(kManifest)));
    const PublicKey notOnTheCurve{};
    CHECK(!verifyManifest(bytes, {&notOnTheCurve, 1}));
    const BCRYPT_ECCKEY_BLOB header{BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32};     // the built-in key is a usable one
    std::vector<uint8_t> blob(sizeof header + sizeof(PublicKey));
    std::memcpy(blob.data(), &header, sizeof header);
    std::memcpy(blob.data() + sizeof header, kUpdateKeys[0].data(), sizeof(PublicKey));
    BCRYPT_KEY_HANDLE handle = nullptr;
    CHECK(BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, nullptr, BCRYPT_ECCPUBLIC_BLOB, &handle, blob.data(), static_cast<ULONG>(blob.size()), 0) == 0);
    if (handle) BCryptDestroyKey(handle);
}

TEST(manifest_any_change_breaks_it) {
    const std::string bytes = updateKey().signManifest(kManifest);
    for (size_t i = 0; i < bytes.size(); ++i) {
        for (const int flip : {0x01, 0x20, 0x80}) {
            std::string changed = bytes;
            changed[i] = static_cast<char>(changed[i] ^ flip);
            CHECK(!genuine(changed));
        }
        CHECK(!genuine(std::string_view(bytes).substr(0, i)));
        std::string shorter = bytes, longer = bytes;
        CHECK(!genuine(shorter.erase(i, 1)));
        CHECK(!genuine(longer.insert(i, 1, '\n')));
    }
    CHECK(!genuine(bytes + "\n"));
    CHECK(!genuine(bytes + "x"));
    CHECK(!genuine(bytes + bytes));
    CHECK(!genuine(kManifest));
    CHECK(!genuine(kManifest + "signature=\n"));
    CHECK(!genuine(kManifest + "signature=" + std::string(88, 'A') + "\n"));
    CHECK(!genuine(kManifest + "signature=" + std::string(86, 'A') + "==\n"));   // r = s = 0
    CHECK(!genuine(replaced(bytes, "size=4", "size=5")));
}

// A genuine signature does not excuse a strange layout.
TEST(manifest_layout_is_strict) {
    CHECK(genuineOnceSigned(kManifest));
    const auto works = [](std::string_view from, std::string_view to) {
        const std::string changed = replaced(kManifest, from, to);
        CHECK(changed != kManifest);
        return genuineOnceSigned(changed);
    };
    CHECK(!works("update 1", "update 2"));
    CHECK(!works("atom-player-update 1\n", "atom-player-update 1 \n"));
    CHECK(!works("atom-player-update 1\n", ""));
    CHECK(!works("version=1.0.1", "version=v1.0.1"));
    CHECK(!works("version=1.0.1", "version=1.0.2"));     // does not match the file name
    CHECK(!works("version=1.0.1", "version=1.0.1 "));
    CHECK(!works("version=1.0.1\n", "version=1.0.1\nversion=1.0.1\n"));
    CHECK(!works("Setup-1.0.1", "Setup-1.0.2"));
    CHECK(!works("file=Atom", "file=..\\Atom"));
    CHECK(!works("file=Atom", "file=atom"));
    for (const char* size : {"size=", "size=0", "size=-5", "size=+5", "size=05", "size=5 ", "size=5k", "size=209715201", "size=99999999999999999999999"})
        CHECK(!works("size=41234567", size));
    CHECK(!works("beef", "BEEF"));
    CHECK(!works("beef", "bee"));
    CHECK(!works("beef", "beef0"));
    CHECK(!works("beef", "beeg"));
    CHECK(!genuineOnceSigned(kManifest + "note=hello\n"));
    CHECK(!genuineOnceSigned(kManifest + "\n"));
    CHECK(!genuineOnceSigned("\n" + kManifest));
    CHECK(!genuineOnceSigned("\xEF\xBB\xBF" + kManifest));
    CHECK(!genuineOnceSigned(""));
    CHECK(!genuineOnceSigned("\n"));

    std::string windowsLines;
    for (const char c : kManifest) windowsLines += c == '\n' ? "\r\n" : std::string(1, c);
    CHECK(!genuineOnceSigned(windowsLines));
    CHECK(!genuineOnceSigned(replaced(replaced(kManifest, "version=1.0.1\n", ""), "size=", "version=1.0.1\nsize=")));     // other order
    CHECK(!genuine(updateKey().signManifest(updateKey().signManifest(kManifest))));                                      // two signatures
    CHECK(!genuineOnceSigned(std::string(5000, 'a') + "\n" + kManifest));
    CHECK(!genuineOnceSigned(kManifest + std::string(1, '\0') + "\n"));
}

// ---- settings ----

TEST(settings_round_trip) {
    Settings s;
    s.audio = {.volume = 73, .eqEnabled = true, .preampDb = -3.1, .bandsDb = {0.1, -20, 20, 1.0 / 3, 0, 0, 0, 0, 0, 7}};
    s.windowX = -1800; s.windowY = 40; s.windowW = 960; s.windowH = 620;
    s.maximized = true;
    s.autoUpdate = false;
    s.lastUpdateCheck = 1'797'000'000'000;
    s.failedUpdate = "1.2.3";
    s.failedUpdateCount = 2;
    const Settings back = parseSettings(writeSettings(s));
    CHECK(back.audio == s.audio);
    CHECK(back.windowX == s.windowX && back.windowY == s.windowY && back.windowW == s.windowW && back.windowH == s.windowH);
    CHECK(back.maximized && !back.autoUpdate);
    CHECK_EQ(back.lastUpdateCheck, s.lastUpdateCheck);
    CHECK_EQ(back.failedUpdate, "1.2.3");
    CHECK_EQ(back.failedUpdateCount, 2);
    CHECK_EQ(writeSettings(parseSettings(writeSettings({}))), writeSettings({}));
    CHECK_EQ(parseSettings(writeSettings({})).windowX, INT_MIN);
}

TEST(settings_volume_is_capped) {
    Settings s;
    s.audio.volume = 180;
    CHECK_EQ(parseSettings(writeSettings(s)).audio.volume, 100);
}

TEST(settings_tolerate_garbage) {
    const std::string defaults = writeSettings({});
    for (const char* bad : {"", "\n\n\r\n", "=", "[", "[audio", "[]\n=1", "volume=50", "[audio]\nvolume=loud\npreamp=nan\nequalizer=maybe\nbands=1,2,3",
                            "[audio]\nvolume=-5\npreamp=1e999\nbands=0,0,0,0,0,0,0,0,0,21", "[audio]\nbands=0,0,0,0,0,0,0,0,0,0,0\nvolume=99999999999999",
                            "[window]\nx=1e5\ny=\nwidth=-4\nheight=12px\nmaximized=2",
                            "[updates]\nauto=maybe\nlast_check=-1\nfailed_update=../x\nfailed_update_count=-1"})
        CHECK_EQ(writeSettings(parseSettings(bad)), defaults);
    CHECK_EQ(writeSettings(parseSettings(std::string(5000, '\0') + "\xFF\xFE")), defaults);
    const Settings s = parseSettings("\xEF\xBB\xBF; a comment\r\n [audio] \r\n  volume = 35  \r\n[other]\nvolume=3\n[window]\nmaximized=1");
    CHECK_EQ(s.audio.volume, 35);
    CHECK(s.maximized);
}

TEST(settings_files) {
    const TempFolder temp;
    const std::wstring root = (temp.path() / L"d\u00E4ta folder").wstring();
    const auto filesInRoot = [&] { return std::distance(fs::directory_iterator(root), fs::directory_iterator()); };
    setDataRoot(root + L"\\");
    CHECK_EQ(settingsFile(), root + L"\\settings.ini");
    CHECK_EQ(localDataFolder(), root);
    CHECK(fs::is_directory(root));
    CHECK_EQ(loadSettings(settingsFile()).audio.volume, 100);            // no file yet

    Settings s;
    s.audio.volume = 42;
    CHECK(saveSettings(settingsFile(), s));
    s.audio.volume = 43;
    CHECK(saveSettings(settingsFile(), s));
    CHECK_EQ(loadSettings(settingsFile()).audio.volume, 43);
    CHECK_EQ(filesInRoot(), 1);                          // no temp file left

    // The old file stays whole when it cannot be replaced.
    const HANDLE lock = CreateFileW(settingsFile().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    s.audio.volume = 44;
    CHECK(!saveSettings(settingsFile(), s));
    CloseHandle(lock);
    CHECK_EQ(loadSettings(settingsFile()).audio.volume, 43);
    CHECK_EQ(filesInRoot(), 1);
    CHECK(!saveSettings(root + L"\\missing\\settings.ini", s));

    setDataRoot(L"");
    CHECK(settingsFile().ends_with(L"\\Atom Player\\settings.ini"));
}

// ---- log ----

TEST(log_lines) {
    const TempFolder temp;
    const fs::path file = temp.path() / L"atom.log";
    CHECK(!log::enabled());
    log::write("ignored");
    log::open(file.wstring());
    CHECK(log::enabled());
    log::write("skip", "delta=10 target=42.500");
    log::write("exit");
    log::write("failed", "text=two\r\nlines");
    const std::string text = readFile(file);             // while it is still open for writing
    CHECK(text.find(" skip delta=10 target=42.500\n") != text.npos);
    CHECK(text.find(" exit\n") != text.npos);
    CHECK(text.find(" failed text=two  lines\n") != text.npos);
    CHECK(text[0] >= '0' && text[0] <= '9');

    constexpr int kThreads = 8, kLines = 500;
    {
        std::vector<std::jthread> threads;
        for (int t = 0; t < kThreads; ++t)
            threads.emplace_back([t] { for (int i = 0; i < kLines; ++i) log::write("thread", "t=" + std::to_string(t) + " i=" + std::to_string(i) + " end"); });
    }
    std::istringstream lines(readFile(file));
    int whole = 0;
    for (std::string line; std::getline(lines, line);) whole += line.find(" thread t=") != line.npos && line.ends_with(" end");
    CHECK_EQ(whole, kThreads * kLines);
    log::open(L"");
    CHECK(!log::enabled());
}

TEST(log_clock) {
    const double before = log::nowMs();
    Sleep(30);
    const double passed = log::nowMs() - before;
    CHECK(before > 0 && before < 10 * 60'000);
    CHECK(passed >= 25 && passed < 500);
}

// ---- files ----

TEST(media_extensions) {
    for (const wchar_t* ext : {L".mkv", L".MP4", L".Mov", L".avi", L".wmv", L".flv", L".webm", L".mpg", L".ts", L".m2ts", L".vob", L".ogv", L".3gp", L".rmvb",
                               L".dv", L".mxf", L".mjpg", L".h264", L".hevc", L".y4m", L".nut", L".wtv", L".amv", L".mp3", L".m4a", L".flac", L".opus", L".ape",
                               L".dts", L".tta"})
        CHECK(isMediaExtension(ext) && !isSubtitleExtension(ext));
    for (const wchar_t* ext : {L".srt", L".ASS", L".ssa", L".vtt", L".sub", L".idx", L".sup", L".smi", L".lrc", L".mpl2"})
        CHECK(isSubtitleExtension(ext) && !isMediaExtension(ext));
    for (const wchar_t* ext : {L"", L".", L"mkv", L".jpg", L".swf", L".mid", L".m3u", L".exe", L".mkvx"})
        CHECK(!isMediaExtension(ext) && !isSubtitleExtension(ext));
    CHECK(mediaExtensions().size() >= 100);
    for (const wchar_t* ext : mediaExtensions()) CHECK(isMediaExtension(ext) && !isSubtitleExtension(ext));
}

TEST(media_natural_order) {
    CHECK(naturalLess(L"file2", L"file10"));
    CHECK(!naturalLess(L"file10", L"file2"));
    CHECK(naturalLess(L"A", L"b") && naturalLess(L"a", L"B"));
    CHECK(!naturalLess(L"a", L"A") && !naturalLess(L"A", L"a"));
    CHECK_EQ(fileTitle(L"C:\\Films\\A film.mkv"), L"A film.mkv");
    CHECK_EQ(fileTitle(L"C:/Films/b.mkv"), L"b.mkv");
    CHECK_EQ(fileTitle(L"c.mkv"), L"c.mkv");
}

TEST(media_expand_folders) {
    const TempFolder temp;
    const fs::path root = temp.path() / L"F\u00EFlms 100% #1";
    fs::create_directories(root / L"e3 folder" / L"deep");
    for (const wchar_t* name : {L"e10.mkv", L"e2.MKV", L"E1.mp4", L"notes.doc", L"e2.srt", L"._e1.mp4", L"no extension", L"hidden.mkv",
                                L"e3 folder\\x.mp3", L"e3 folder\\deep\\\u4E03.avi"})
        writeFile(root / name);
    SetFileAttributesW((root / L"hidden.mkv").c_str(), FILE_ATTRIBUTE_HIDDEN);

    using Paths = std::vector<std::wstring>;
    const std::wstring base = root.wstring() + L"\\";
    auto found = expandPaths({root.wstring()});
    CHECK(found.media == (Paths{base + L"E1.mp4", base + L"e2.MKV", base + L"e3 folder\\deep\\\u4E03.avi", base + L"e3 folder\\x.mp3", base + L"e10.mkv"}));
    CHECK(found.subtitles.empty());                      // only the ones picked by hand

    found = expandPaths({base + L"notes.doc", base + L"e2.srt", base + L"gone.mkv", L"", base + L"e10.mkv", base + L"e3 folder\\", base + L"e10.mkv"});
    CHECK(found.media == (Paths{base + L"notes.doc", base + L"gone.mkv", base + L"e10.mkv", base + L"e3 folder\\deep\\\u4E03.avi",
                                base + L"e3 folder\\x.mp3", base + L"e10.mkv"}));
    CHECK(found.subtitles == Paths{base + L"e2.srt"});

    CHECK(classify(base + L"e10.mkv") == PathKind::Media);
    CHECK(classify(base + L"e2.srt") == PathKind::Subtitle);
    CHECK(classify(base + L"notes.doc") == PathKind::Other);
    CHECK(classify(base + L"gone.mkv") == PathKind::Missing);
    CHECK(classify(root.wstring()) == PathKind::Folder);
}

TEST(media_expand_survives_links_and_locked_folders) {
    const TempFolder temp;
    const fs::path root = temp.path();
    for (const wchar_t* folder : {L"a\\b", L"locked", L"other"}) fs::create_directories(root / folder);
    for (const wchar_t* file : {L"a\\1.mkv", L"a\\b\\2.mkv", L"locked\\3.mkv", L"other\\4.mkv"}) writeFile(root / file);
    const auto quoted = [&](const wchar_t* name) { return L"\"" + (root / name).wstring() + L"\""; };
    run(L"mklink /J " + quoted(L"a\\b\\loop") + L" " + quoted(L"a"));
    run(L"mklink /J " + quoted(L"a\\elsewhere") + L" " + quoted(L"other"));
    run(L"mklink /J " + quoted(L"a\\dangling") + L" " + quoted(L"nowhere"));
    CHECK(fs::exists(root / L"a\\b\\loop\\1.mkv"));
    run(L"icacls " + quoted(L"locked") + L" /deny *S-1-1-0:(RD)");
    std::error_code error;
    fs::directory_iterator(root / L"locked", error);
    CHECK_EQ(error.value(), ERROR_ACCESS_DENIED);

    const auto found = expandPaths({(root / L"a").wstring(), (root / L"locked").wstring()});
    run(L"icacls " + quoted(L"locked") + L" /remove:d *S-1-1-0");
    const std::wstring a = (root / L"a").wstring();
    CHECK(found.media == (std::vector<std::wstring>{a + L"\\1.mkv", a + L"\\b\\2.mkv", a + L"\\elsewhere\\4.mkv"}));
    for (const wchar_t* link : {L"a\\b\\loop", L"a\\elsewhere", L"a\\dangling"}) RemoveDirectoryW((root / link).c_str());
    CHECK(fs::exists(root / L"other\\4.mkv"));
}

TEST(media_long_paths) {
    const TempFolder temp;
    std::wstring folder = temp.path().wstring();
    while (folder.size() < 400) {
        folder += L"\\a folder with a rather long name";
        CHECK(CreateDirectoryW(longPath(folder).c_str(), nullptr));
    }
    const std::wstring file = folder + L"\\film.mkv";
    writeFile(longPath(file));
    CHECK(classify(file) == PathKind::Media);
    CHECK(classify(folder) == PathKind::Folder);
    CHECK(expandPaths({temp.path().wstring()}).media == std::vector<std::wstring>{file});
    CHECK_EQ(longPath(file), L"\\\\?\\" + file);
    CHECK_EQ(longPath(longPath(file)), L"\\\\?\\" + file);
    CHECK_EQ(longPath(L"C:\\short.mkv"), L"C:\\short.mkv");
    const std::wstring tail(300, L'x');
    CHECK_EQ(longPath(L"\\\\server\\share\\" + tail), L"\\\\?\\UNC\\server\\share\\" + tail);
}

// ---- memory cap ----

constexpr int kCapMB = 300, kLessMB = 100, kMoreMB = 400;

bool canHave(int megabytes) {
    void* memory = VirtualAlloc(nullptr, static_cast<size_t>(megabytes) << 20, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    return memory && VirtualFree(memory, 0, MEM_RELEASE);
}

// This program once more, as the updater starts a setup: with no flag that frees it from jobs. With a job, it is in there from the start.
DWORD runMyself(const wchar_t* mode, HANDLE job = nullptr) {
    wchar_t exe[1024];
    GetModuleFileNameW(nullptr, exe, 1024);
    std::wstring line = std::wstring(L"\"") + exe + L"\" " + mode;
    STARTUPINFOW startup{.cb = sizeof startup};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe, line.data(), nullptr, nullptr, FALSE, job ? CREATE_SUSPENDED : 0, nullptr, nullptr, &startup, &process)) return ~0u;
    if (job) {
        CHECK(AssignProcessToJobObject(job, process.hProcess));
        ResumeThread(process.hThread);
    }
    WaitForSingleObject(process.hProcess, 20'000);
    DWORD code = ~0u;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return code;
}

enum CapFacts : DWORD { kCapSet = 1, kLessAllowed = 2, kMoreRefused = 4, kChildIsFree = 8, kAllWell = 15 };

DWORD tryCap() {
    const bool set = capMemory(uint64_t{kCapMB} << 20);
    return (set ? kCapSet : 0) | (canHave(kLessMB) ? kLessAllowed : 0) | (canHave(kMoreMB) ? 0 : kMoreRefused) | (runMyself(L"--try-memory") == 0 ? kChildIsFree : 0);
}

TEST(memory_cap_suits_the_pc) {
    constexpr uint64_t kMB = 1 << 20, kGB = 1 << 30;
    CHECK_EQ(memoryCapFor(2 * kGB), 3500 * kMB);
    CHECK_EQ(memoryCapFor(8 * kGB), 4096 * kMB);
    CHECK_EQ(memoryCapFor(16 * kGB), 6000 * kMB);
    CHECK_EQ(memoryCapFor(128 * kGB), 6000 * kMB);
}

TEST(memory_cap_holds_for_this_program_only) { CHECK_EQ(runMyself(L"--try-cap"), DWORD{kAllWell}); }

// As under a test tool, a store app or a launcher that keeps its programs in a job.
TEST(memory_cap_works_inside_another_job) {
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    limits.ProcessMemoryLimit = size_t{2000} << 20;
    CHECK(SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits));
    CHECK_EQ(runMyself(L"--try-cap", job), DWORD{kAllWell});
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION counted{};
    QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &counted, sizeof counted, nullptr);
    CHECK_EQ(counted.TotalProcesses, DWORD{2});         // the other job keeps both of them
    CloseHandle(job);
}

// Only these three words exist, spelled exactly like this. Nothing else in the variable has an effect.
TEST(test_switches_are_a_closed_list) {
    const auto on = [](const char* value) {
        SetEnvironmentVariableA("ATOM_TEST", value);
        std::string words;
        for (const char* word : {"bare", "solid", "engine-window", "glass", "Bare", "", "bare,solid"}) if (testSwitch(word)) words += std::string(word) + "|";
        return words;
    };
    CHECK_EQ(on(nullptr), "");
    CHECK_EQ(on(""), "");
    CHECK_EQ(on("bare"), "bare|");
    CHECK_EQ(on("solid,bare"), "bare|solid|");
    CHECK_EQ(on(",,engine-window,"), "engine-window|");
    CHECK_EQ(on("bare,solid,engine-window"), "bare|solid|engine-window|");
    CHECK_EQ(on("glass,Bare,barefoot,engine window, solid"), "");
    CHECK_EQ(on((std::string(5000, ',') + "bare").c_str()), "");
    SetEnvironmentVariableA("ATOM_TEST", nullptr);
}

int main(int argc, char** argv) {
    const std::string_view mode = argc > 1 ? argv[1] : "";
    if (mode == "--try-memory") return canHave(kMoreMB) ? 0 : 1;
    if (mode == "--try-cap") return static_cast<int>(tryCap());
    return atom::test::run(argc, argv);
}
