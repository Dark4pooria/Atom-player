"""The most important feature: the arrow keys move exactly 10 seconds, always, at once, and never to another file."""
import random
import statistics
import time

import win32
from harness import Player
from support import FPS, Env, check, near
from win32 import VK_LEFT, VK_RIGHT

CLIP = "oracle/h264 1080p 2min.mp4"
SHORT = "oracle/360p 60s.mp4"
LONG = "oracle/1080p 30min.mkv"
UHD = "oracle/hevc10 4k60 2min.mkv"
TEN = 10 * FPS                  # frames
ONE_FRAME_MS = 17


def landed(player: Player, wanted: int) -> None:
    """The picture reaches the wanted frame and stays there."""
    win32.wait_until(lambda: abs(player.frame() - wanted) <= 1, 4)
    near(player.still_frame(), wanted, 1, "frame on screen")


def right_jumps_exactly_10_seconds(env: Env):
    with env.paused(CLIP) as (player, start):
        player.press(VK_RIGHT)
        near(player.wait("skip", delta=10).number("target"), start / FPS + 10, 0.04, "target")
        near(player.wait("restart").number("pos"), start / FPS + 10, 0.04, "position after the jump")
        landed(player, start + TEN)


def left_jumps_exactly_10_seconds(env: Env):
    with env.paused(CLIP) as (player, start):
        player.press(VK_RIGHT, ctrl=True)
        landed(player, start + 6 * TEN)
        player.press(VK_LEFT)
        player.wait("skip", delta=-10)
        landed(player, start + 5 * TEN)
        player.press(VK_LEFT, ctrl=True)
        player.wait("skip", delta=-60)


def three_quick_taps_make_30_seconds(env: Env):
    with env.paused(CLIP) as (player, start):
        player.taps(VK_RIGHT, 3, gap=0.1)
        third = player.wait_quiet("skip", quiet=0.3)
        near(third.number("target"), start / FPS + 30, 0.04, "target after the third tap")
        landed(player, start + 3 * TEN)
        last = player.logged("seek")[-1]
        check(last.matches("seek", {"exact": 1}), f"the last seek is not exact: {last}")


def taps_in_both_directions_add_up(env: Env):
    """150 taps in random directions, faster than the engine can follow."""
    directions = random.Random(7).choices((VK_LEFT, VK_RIGHT), weights=(2, 3), k=150)
    with env.paused(LONG) as (player, start):
        for _ in range(8):
            player.press(VK_RIGHT, ctrl=True)
        start += 48 * TEN
        landed(player, start)
        begin = player.set_mark()
        for vk in directions:
            player.press(vk)
            time.sleep(0.02)
        player.mark = begin
        player.wait_quiet("skip", quiet=0.3)
        net = sum(1 if vk == VK_RIGHT else -1 for vk in directions)
        landed(player, start + net * TEN)
        check(len(player.logged("skip")) == len(directions), f"{len(player.logged('skip'))} of {len(directions)} taps arrived")


def jumps_while_playing_and_keeps_playing(env: Env):
    with env.playing(CLIP) as player:
        player.press(VK_RIGHT)
        target = player.wait("skip").number("target")
        restart = player.wait("restart")
        near(restart.number("pos"), target, 0.04, "position after the jump")
        frame = player.wait_frame(lambda now: now >= target * FPS - 1)
        near(frame, (target + (player.now() - restart.ms) / 1000) * FPS, 5, "frame on screen")
        player.wait_frame(lambda now: now > frame + FPS)


def held_key_runs_and_stops_exactly(env: Env):
    with env.paused(LONG) as (player, start):
        taps = player.hold(VK_RIGHT, 2.0)
        released = player.now()
        landed(player, start + taps * TEN)
        seeks = player.logged("seek")
        slow = [s for s in seeks[1:] if s.ms < released and s.number("exact")]
        check(not slow, f"{len(slow)} exact seeks while the key was held")
        check(seeks[-1].number("exact") == 1, "the last seek is not exact")
        pictures = [r.ms for r in player.logged("restart") if r.ms < released]
        check(len(pictures) >= 8, f"only {len(pictures)} pictures appeared in 2 s of holding the key")
        env.note(f"{taps} taps, {len(pictures)} pictures while held")


def stops_at_the_start(env: Env):
    with env.paused(CLIP) as (player, start):
        check(start < TEN, "the clip did not start at the beginning")
        player.press(VK_LEFT)
        near(player.wait("skip", hit="start").number("target"), 0, 0.001, "target")
        landed(player, 0)
        player.press(VK_LEFT)
        player.wait("skip", hit="start")
        near(player.still_frame(), 0, 0, "frame on screen")


def stops_at_the_end_and_comes_back(env: Env):
    """The end holds the last frame, never opens the next file, and Left carries on playing from there."""
    last = 60 * FPS - 1
    with env.playing(SHORT, CLIP) as player:
        player.taps(VK_RIGHT, 8, gap=0.1)
        player.wait("skip", hit="end")
        player.never("play-index", 2.0)
        near(player.still_frame(), last, 1, "frame on screen")
        player.press(VK_RIGHT)
        player.never("play-index", 1.0)
        player.press(VK_LEFT)
        near(player.wait("skip").number("target"), 50, 0.1, "target")
        player.wait("restart")
        player.wait_frame(lambda frame: last - TEN + 10 < frame < last - TEN + 3 * FPS)


def stays_inside_an_ab_section(env: Env):
    with env.paused(CLIP) as (player, start):
        player.press("B")
        player.taps(VK_RIGHT, 2)
        landed(player, start + 2 * TEN)
        player.press("B")
        loop = player.wait("loop", stage="active")
        a, b = loop.number("a"), loop.number("b")
        near(b - a, 20, 0.05, "length of the section")
        player.taps(VK_LEFT, 5)
        near(player.wait_quiet("skip", 0.3).number("target"), a, 0.001, "target at the front")
        landed(player, start)
        player.taps(VK_RIGHT, 5)
        near(player.wait_quiet("skip", 0.3).number("target"), b, 0.05, "target at the back")
        landed(player, start + 2 * TEN - 1)


def works_while_the_search_field_has_focus(env: Env):
    with env.paused(CLIP) as (player, start):
        player.press("F", ctrl=True)
        player.wait("view", library=1)
        player.type("red")
        player.press(VK_RIGHT)
        near(player.wait("skip", delta=10).number("target"), start / FPS + 10, 0.04, "target")
        player.press(VK_LEFT)
        player.wait("skip", delta=-10)


def works_while_a_panel_has_focus(env: Env):
    with env.paused(CLIP) as (player, start):
        for shift in (False, True):         # video effects, audio effects
            player.press("E", ctrl=True, shift=shift)
            panel = player.wait_window()
            player.press(VK_RIGHT, window=panel)
            player.wait("skip", delta=10)
            player.press("E", ctrl=True, shift=shift)
        landed(player, start + 2 * TEN)


def taps_while_the_file_loads_do_no_harm(env: Env):
    with env.player(UHD, SHORT) as player:
        player.taps(VK_RIGHT, 10, gap=0.03)
        player.wait("restart", timeout=15, since=0)
        player.never("play-index", 1.5, index=1)
        player.press(VK_RIGHT)
        player.wait("skip", delta=10)
        player.wait("restart")


def timed_jumps(player: Player, start: int, fps: int, count: int = 9) -> tuple[list[float], list[float]]:
    """Single jumps forward. Milliseconds from each key to a new picture and to the exact frame, as seen on screen."""
    first, exact = [], []
    for n in range(1, count + 1):
        before, begin = player.frame(), time.perf_counter()
        player.press(VK_RIGHT)
        player.wait_frame(lambda now: now != before)
        first.append((time.perf_counter() - begin) * 1000)
        player.wait_frame(lambda now: abs(now - start - n * 10 * fps) <= 1)
        exact.append((time.perf_counter() - begin) * 1000)
        time.sleep(0.5)
        check(player.logged("seek")[-1].number("exact") == 1, "a jump did not end with an exact seek")
    return first, exact


def picture_follows_fast_on_1080p(env: Env):
    with env.paused(CLIP) as (player, start):
        _, exact = timed_jumps(player, start, FPS)
        env.note(f"exact picture: median {statistics.median(exact):.0f}, worst {max(exact):.0f} ms")
        check(max(exact) <= 350, f"the exact picture came after {max(exact):.0f} ms, allowed 350")


def picture_follows_fast_on_4k60(env: Env):
    """A near picture first, then the exact one. The first jump may be slower: from it the player learns what a seek costs."""
    with env.paused(UHD) as (player, start):
        first, exact = timed_jumps(player, start, 60)
        env.note(f"first picture: median {statistics.median(first):.0f}, worst {max(first[1:]):.0f} ms; exact: worst {max(exact):.0f} ms")
        check(max(first[1:]) <= 150, f"the first picture came after {max(first[1:]):.0f} ms, allowed 150")


def screen_reacts_at_once(env: Env):
    """From the key message to changed pixels in the control bar, as seen from outside. Includes the time of a screenshot."""
    with env.paused(CLIP) as (player, _):
        times = []
        for _ in range(8):
            before = player.control_bar()
            begin = time.perf_counter()
            player.press(VK_RIGHT)
            changed = win32.wait_until(lambda: player.control_bar().data != before.data, 1, interval=0)
            check(changed, "the control bar did not change")
            times.append((time.perf_counter() - begin) * 1000)
            time.sleep(0.4)
            near(player.wait("skip").ms - player.wait("key").ms, 0, ONE_FRAME_MS, "ms from key to new target")
        env.note(f"median {statistics.median(times):.0f}, worst {max(times):.0f} ms")
        check(statistics.median(times) <= 50, f"the control bar changed after {statistics.median(times):.0f} ms, allowed 50")
