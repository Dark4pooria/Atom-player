"""Full screen. Short, because it covers the screen of the person at the PC."""
import time

import win32
from support import FPS, Env, check
from win32 import VK_ESCAPE, VK_F11, VK_RETURN, VK_RIGHT, wait_until

CLIP = "oracle/h264 1080p 2min.mp4"
BLACK = "subtitles/no match.mkv"        # whatever is lit does not belong to the film


def covers_the_screen_and_comes_back(env: Env):
    with env.paused(CLIP) as (player, start):
        before, screen = win32.window_rect(player.main), win32.monitor_rect(player.main)
        player.press("F")
        player.wait("fullscreen", on=1)
        check(wait_until(lambda: win32.client_rect(player.main) == screen, 1), f"the window is {win32.client_rect(player.main)}, the screen {screen}")
        check(player.place("picture") == (0, 0, *screen[2:]), f"the video has only {player.place('picture')}")
        player.press(VK_RIGHT)
        player.wait("restart")
        check(wait_until(lambda: player.frame() == start + 10 * FPS, 1), f"the arrow key went to frame {player.frame()}, wanted {start + 10 * FPS}")
        player.press(VK_ESCAPE)
        player.wait("fullscreen", on=0)
        check(wait_until(lambda: win32.window_rect(player.main) == before, 1), f"the window came back as {win32.window_rect(player.main)}, was {before}")


def every_key_for_it_works(env: Env):
    with env.playing(CLIP) as player:
        for on, (key, alt) in enumerate([("F", False), (VK_F11, False), (VK_RETURN, True), (VK_ESCAPE, False)], 1):
            player.press(key, alt=alt)
            player.wait("fullscreen", on=on % 2)


def controls_appear_with_the_mouse_and_fade(env: Env):
    with env.playing(BLACK) as player:
        player.press("F")
        player.wait("fullscreen", on=1)
        player.wait("bars", shown=0)
        time.sleep(0.4)                             # it fades
        without = player.screenshot()
        check(without.brightness() < 1, "something lies over the film although the controls are away")
        player.show_bars()
        time.sleep(0.4)
        _, _, width, _ = win32.client_rect(player.main)
        title, bar = (player.place(name) for name in ("title", "track"))
        with_bars = player.screenshot()
        for name, (x, y, w, h) in (("title", title), ("control", bar)):
            check(0 < x and x + w < width, f"the {name} bar is as wide as the screen")
            check(with_bars.crop(x, y, w, h).brightness() > 10, f"the {name} bar does not show")
        player.wait("bars", shown=0)
        check(wait_until(lambda: player.screenshot().data == without.data, 1), "the controls have left something on the screen")
        player.press(VK_ESCAPE)
