"""Repeat one, repeat all and the A-B section."""
import time

from support import FPS, Env, check, near
from test_playlist import GREEN, LONG, RED, shows_colour


def repeat_button_cycles(env: Env):
    with env.playing(LONG) as player:
        for mode in ("one", "all", "off"):
            player.press("R")
            player.wait("repeat", mode=mode)


def repeat_one_plays_the_same_file_again(env: Env):
    with env.playing(RED, GREEN) as player:
        player.press("R")
        player.wait("repeat", mode="one")
        player.never("play-index", 7.0, index=1)            # the clip lasts 3 s
        positions = [event.number("pos") for event in player.logged("position")]
        rounds = sum(later < earlier for earlier, later in zip(positions, positions[1:]))
        check(rounds >= 1, f"the file did not start over: {positions}")
        shows_colour(player, "red")


def repeat_all_starts_the_list_again(env: Env):
    with env.playing(RED, GREEN) as player:
        player.taps("R", 2)
        player.wait("repeat", mode="all")
        player.wait("play-index", timeout=6, index=1)
        player.wait("play-index", timeout=6, index=0)
        shows_colour(player, "red")


def only_the_ab_section_repeats(env: Env):
    with env.playing(LONG) as player:
        player.press("B")
        player.wait("loop", stage="a")
        time.sleep(1.0)
        player.press("B")
        loop = player.wait("loop", stage="active")
        a, b = loop.number("a") * FPS, loop.number("b") * FPS
        near(b - a, 30, 8, "length of the section in frames")
        time.sleep(0.4)                             # a few more frames may show before the first jump back
        frames, end = [], time.perf_counter() + 4
        while time.perf_counter() < end:
            frames.append(player.frame())
            time.sleep(0.03)
        check(min(frames) >= a - 1 and max(frames) <= b + 1, f"frames {min(frames)} to {max(frames)}, section {a:.0f} to {b:.0f}")
        rounds = sum(later < earlier for earlier, later in zip(frames, frames[1:]))
        check(rounds >= 2, f"the section started over {rounds} times in 4 s")
        player.press("B")
        player.wait("loop", stage="off")
        player.wait_frame(lambda frame: frame > b + 15)


def too_short_a_section_is_refused(env: Env):
    with env.paused(LONG) as (player, _):
        player.press("B")
        player.wait("loop", stage="a")
        player.press("B")
        player.never("loop", 0.4, stage="active")
