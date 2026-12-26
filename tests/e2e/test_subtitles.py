"""Loading, encodings, styles, tracks and timing. The video is black and nothing lies over it, so every lit pixel is a subtitle,
also in the black bars, where the lowest line may stand.
Cues last from 10 to 15 s and from 28 to 33 s."""
import time

from harness import Player
from image import Image
from support import BARE, Env, check
from win32 import VK_LEFT, VK_RIGHT, VK_SPACE, wait_until

PLAIN, MATCHED, MANY = "subtitles/no match.mkv", "subtitles/same name.mkv", "subtitles/many tracks.mkv"


def lit_pixels(picture: Image) -> int:
    return picture.count(lambda r, g, b: max(r, g, b) > 120, step=2)


def at_10_seconds(player: Player) -> Image:
    """Pauses, goes to exactly 0 and from there to exactly 10 s."""
    player.press(VK_SPACE)
    player.press(VK_LEFT)
    player.wait("skip", hit="start")
    time.sleep(0.4)
    player.press(VK_RIGHT)
    return after_restart(player)


def after_restart(player: Player) -> Image:
    player.wait_quiet("restart", quiet=0.3)
    return player.video_area()


def subtitle_shown(player: Player, wanted: bool) -> None:
    seen = wait_until(lambda: (lit_pixels(player.video_area()) > 40) == wanted, 2)
    check(seen, "no subtitle on screen" if wanted else "a subtitle is on screen although none is due")


def a_file_with_the_same_name_loads_by_itself(env: Env):
    with env.playing(MATCHED, switches=BARE) as player:
        at_10_seconds(player)
        subtitle_shown(player, True)
        player.press(VK_RIGHT)
        after_restart(player)
        subtitle_shown(player, False)               # 20 s
        player.press(VK_RIGHT)
        after_restart(player)
        subtitle_shown(player, True)                # 30 s


def without_a_match_there_is_none(env: Env):
    with env.playing(PLAIN, switches=BARE) as player:
        at_10_seconds(player)
        subtitle_shown(player, False)


def opened_files_attach_in_every_format(env: Env):
    for name in ("utf8.srt", "utf16.srt", "captions.vtt", "styled red.ass"):
        with env.playing(PLAIN, env.path(f"subtitles/{name}"), switches=BARE) as player:
            picture = at_10_seconds(player)
            check(lit_pixels(picture) > 40, f"{name} does not show")
            if name.endswith(".ass"):
                middle = picture.crop(0, picture.height // 3, picture.width, picture.height // 3)
                red = middle.count(lambda r, g, b: r > 120 and g < 80 and b < 80, step=2)
                check(red > 40, "the style of the ASS file is lost: no big red text in the middle")


def windows_1256_text_is_recognised(env: Env):
    pictures = []
    for name in ("persian utf8.srt", "persian windows-1256.srt"):
        with env.playing(PLAIN, env.path(f"subtitles/{name}"), switches=BARE) as player:
            pictures.append(at_10_seconds(player))
    check(lit_pixels(pictures[0]) > 40, "the UTF-8 file does not show")
    check(pictures[0].difference(pictures[1]) < 0.001, "the Windows-1256 file shows other letters than the same text in UTF-8")


def v_goes_through_the_tracks(env: Env):
    """While playing: paused, mpv may not draw a newly chosen track before the next frame."""
    with env.playing(MANY, switches=BARE) as player:
        at_10_seconds(player)
        player.press(VK_SPACE)
        seen = {}
        for _ in range(4):                          # three tracks and off, all within the 5 s of the first cue
            player.press("V")
            track = player.wait("subtitle").number("id")
            time.sleep(0.5)
            seen[track] = lit_pixels(player.video_area())
        check(sorted(seen) == [0, 1, 2, 3], f"tracks offered: {sorted(seen)}")
        check(seen[0] <= 40 and all(seen[t] > 40 for t in (1, 2, 3)), f"lit pixels per track: {seen}")


def g_and_h_shift_the_timing(env: Env):
    with env.playing(MATCHED, switches=BARE) as player:
        at_10_seconds(player)                       # exactly where the first cue begins
        subtitle_shown(player, True)
        player.press("H")
        player.wait("subtitle", delay=0.05)
        subtitle_shown(player, False)
        player.press("G")
        player.wait("subtitle", delay=0)
        subtitle_shown(player, True)
