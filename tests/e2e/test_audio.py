"""Volume, boost and mute. Silent: the player runs with the null audio output."""
from support import Env, check
from win32 import VK_DOWN, VK_UP, client_rect

CLIP = "oracle/360p 60s.mp4"


def up_and_down_change_the_volume_by_5(env: Env):
    with env.playing(CLIP) as player:
        player.press(VK_DOWN)
        player.wait("volume", value=95)
        player.press(VK_UP)
        player.wait("volume", value=100)


def boost_goes_to_200_and_does_not_interrupt(env: Env):
    with env.playing(CLIP) as player:
        player.taps(VK_UP, 25, gap=0.03)
        player.wait("volume", value=200)
        player.never("volume", 0.3, value=205)
        check(not player.logged("restart") and not player.logged("failed"), "the boost restarted the file")
        frame = player.frame()
        player.wait_frame(lambda now: now > frame + 20)
        player.taps(VK_DOWN, 45, gap=0.02)
        player.wait("volume", value=0)
        player.never("volume", 0.3, value=-5)


def the_wheel_over_the_volume_slider_changes_the_volume(env: Env):
    with env.playing(CLIP) as player:
        _, _, width, height = client_rect(player.main)
        player.wheel(width - player.dips(110), height - player.dips(18), -1)
        lower = player.wait("volume").number("value")
        check(80 <= lower < 100, f"one notch down gave {lower:g} %")
        player.wheel(width - player.dips(110), height - player.dips(18), 1)
        player.wait("volume", value=100)


def mute_keeps_the_volume(env: Env):
    with env.playing(CLIP) as player:
        player.press(VK_DOWN)
        player.wait("volume", value=95, muted=0)
        player.press("M")
        player.wait("volume", value=95, muted=1)
        player.press("M")
        player.wait("volume", value=95, muted=0)


def a_boosted_volume_starts_at_100_next_time(env: Env):
    with env.playing(CLIP) as player:
        player.taps(VK_UP, 10, gap=0.03)
        player.wait("volume", value=150)
        check(player.close() == 0, "the player did not exit cleanly")
    with env.playing(CLIP) as player:
        player.press(VK_UP)
        player.wait("volume", value=105)
