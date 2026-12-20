"""Full screen. Short, because it covers the screen of the person at the PC."""
import win32
from support import FPS, Env, check
from win32 import VK_ESCAPE, VK_F11, VK_RETURN, VK_RIGHT, wait_until

CLIP = "oracle/h264 1080p 2min.mp4"


def covers_the_screen_and_comes_back(env: Env):
    with env.paused(CLIP) as (player, start):
        before, screen = win32.window_rect(player.main), win32.monitor_rect(player.main)
        player.press("F")
        player.wait("fullscreen", on=1)
        check(wait_until(lambda: win32.client_rect(player.video_window()) == screen, 1), "the video does not fill the screen")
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
    with env.playing(CLIP) as player:
        player.press("F")
        player.wait("fullscreen", on=1)
        _, _, width, height = win32.client_rect(player.main)
        for step in range(8):
            player.move(width / 2 + step * 10, height / 2)
        bar = player.wait_window()
        _, _, bar_width, _ = win32.window_rect(bar)
        check(bar_width < width, "the floating bar is as wide as the screen")
        gone = wait_until(lambda: bar not in player.other_windows() or player.screenshot(bar).brightness() < 2, 5, interval=0.1)
        check(gone, "the floating bar is still there after 5 s")
        player.press(VK_ESCAPE)
