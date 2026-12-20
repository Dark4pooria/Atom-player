"""The most important feature: the arrow keys move exactly 10 seconds, always, at once, and never to another file."""
import random
import statistics
import time
from pathlib import Path

import win32
from harness import Player
from support import FPS, Env, check, near
from win32 import VK_DOWN, VK_ESCAPE, VK_LEFT, VK_MENU, VK_RIGHT

CLIP = "oracle/h264 1080p 2min.mp4"
SHORT = "oracle/360p 60s.mp4"
LONG = "oracle/1080p 30min.mkv"
UHD = "oracle/hevc10 4k60 2min.mkv"
FILMS = ((CLIP, FPS), (UHD, 60))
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


def skips_both_ways(player: Player, start: int, fps: int, window: int | None = None) -> None:
    """Right and Left again, from the still frame `start`. The keys go to `window`, by default the main window."""
    for delta, wanted in ((10, start + 10 * fps), (-10, start)):
        player.press(VK_RIGHT if delta > 0 else VK_LEFT, window=window)
        near(player.wait("skip", delta=delta).number("target"), wanted / fps, 0.04, "target")
        landed(player, wanted)


def works_while_the_search_field_has_focus(env: Env):
    for clip, fps in FILMS:
        with env.paused(clip) as (player, start):
            player.press("F", ctrl=True)
            player.wait("view", library=1)
            player.type("red")
            skips_both_ways(player, start, fps)


def works_while_the_list_has_focus(env: Env):
    for clip, fps in FILMS:
        with env.paused(clip, SHORT) as (player, start):
            player.press("L")
            player.wait("view", library=1)
            player.click(player.dips(400), player.dips(28 + 24 + 24 + 12))     # below title bar, menu bar and header: the first row
            player.press(VK_DOWN)
            player.never("volume", 0.2)             # it moves the selection
            skips_both_ways(player, start, fps)


def works_after_a_slider_was_used(env: Env):
    for clip, fps in FILMS:
        with env.paused(clip) as (player, start):
            _, _, width, height = win32.client_rect(player.main)
            player.click(width - player.dips(110), height - player.dips(18))
            player.wait("volume")
            skips_both_ways(player, start, fps)
            player.click(width * 0.55, height - player.dips(18))               # the timeline
            player.wait("seek")
            time.sleep(0.5)
            skips_both_ways(player, player.still_frame(), fps)


def works_while_the_mouse_holds_a_slider(env: Env):
    for clip, fps in FILMS:
        with env.paused(clip) as (player, start):
            _, _, width, height = win32.client_rect(player.main)
            target, *at = win32.window_at(player.main, width - player.dips(110), height - player.dips(18))
            down, up, _, held = win32.BUTTON_MESSAGES["left"]
            win32.post(target, down, held, win32.point(*at))
            player.wait("volume")
            skips_both_ways(player, start, fps)
            win32.post(target, up, 0, win32.point(*at))


def works_while_a_panel_has_focus(env: Env):
    for clip, fps in FILMS:
        with env.paused(clip) as (player, start):
            for shift in (False, True):             # video effects, audio effects
                player.press("E", ctrl=True, shift=shift)
                skips_both_ways(player, start, fps, player.wait_window())
                player.press("E", ctrl=True, shift=shift)


def works_while_the_menu_bar_is_active(env: Env):
    for clip, fps in FILMS:
        with env.paused(clip) as (player, start):
            small = player.video_area().height
            player.press(VK_MENU, alt=True)
            check(win32.wait_until(lambda: player.video_area().height < small, 1), "Alt does not show the menu bar")
            skips_both_ways(player, start, fps)


def works_in_full_screen(env: Env):
    for clip, fps in FILMS:
        with env.paused(clip) as (player, start):
            player.press("F")
            player.wait("fullscreen", on=1)
            skips_both_ways(player, start, fps)
            player.press(VK_ESCAPE)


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
    """A near picture first, then the exact one."""
    with env.paused(UHD) as (player, start):
        first, exact = timed_jumps(player, start, 60)
        env.note(f"first picture: median {statistics.median(first):.0f}, worst {max(first):.0f} ms; exact: worst {max(exact):.0f} ms")
        check(max(first) <= 150, f"the first picture came after {max(first):.0f} ms, allowed 150")


def every_tap_of_a_steady_rhythm_shows_at_once(env: Env):
    """The next tap comes while the last jump is still on its way to the exact frame: its picture must not wait for that."""
    with env.paused(UHD) as (player, _):
        player.press(VK_LEFT)           # to a key frame: so short a jump must not make the player think that all are
        landed(player, 0)
        time.sleep(0.3)                 # else the next tap would belong to the same burst
        for gap in (0.25, 0.4):
            slowest = 0
            begin, aim = time.perf_counter(), player.frame()
            for n in range(5):
                time.sleep(max(0, begin + n * gap - time.perf_counter()))
                pressed = time.perf_counter()
                player.press(VK_RIGHT)
                player.wait_frame(lambda now: now > aim + 1)        # the key frames lie just behind the previous target
                slowest = max(slowest, (time.perf_counter() - pressed) * 1000)
                aim += 600
            landed(player, aim)
            env.note(f"a tap every {gap * 1000:.0f} ms: pictures within {slowest:.0f} ms")
            check(slowest <= 150, f"the picture came {slowest:.0f} ms after a tap, allowed 150")


def screen_reacts_at_once(env: Env):
    """From the key message to changed pixels in the control bar, as seen from outside. Includes the time of a screenshot."""
    for clip, _ in FILMS:
        position_shows_at_once(env, clip)


def position_shows_at_once(env: Env, clip: str) -> None:
    with env.paused(clip) as (player, _):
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
        env.note(f"{Path(clip).stem}: median {statistics.median(times):.0f}, worst {max(times):.0f} ms")
        check(statistics.median(times) <= 50, f"the control bar changed after {statistics.median(times):.0f} ms, allowed 50")
