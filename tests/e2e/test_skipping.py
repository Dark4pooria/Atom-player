"""Tries to throw the arrow keys off: other speeds, a turned and mirrored picture, the end of the film, files that are still opening,
files without an index, sound files, and keys at random. The picture must always be the one that belongs to the last target."""
import random
import time

import win32
from harness import Player
from support import BARE, Env, check, near
from win32 import VK_LEFT, VK_RIGHT, VK_SPACE

FILM, UHD = "oracle/h264 1080p 2min.mp4", "oracle/hevc10 4k60 2min.mkv"
SHORT, SHORT_SECONDS = "oracle/360p 60s.mp4", 60
SLOWER, FASTER = 0xDB, 0xDD         # [ and ]
TO_THE_LIMIT = 35                   # taps from normal speed to 0.25x or 4x


def tap(player: Player, keys, gap: float = 0.08) -> None:
    """Several keys; the mark stays before the first."""
    begin = player.set_mark()
    for vk in keys:
        player.press(vk)
        time.sleep(gap)
    player.mark = begin


def picture_belongs_to_the_target(player: Player, facts: dict, extra: int = 1, late: int = 0) -> None:
    """The film is paused. `extra`: frames that it may have played after the last skip. `late`: frames between the first sound and the first picture."""
    target = player.wait_quiet("skip", quiet=0.5).number("target")
    last = round(facts["duration"] * facts["fps"]) - 1 if facts["duration"] else 1 << 30
    wanted, aspect = min(last, round(target * facts["fps"]) - late), facts["width"] / facts["height"]
    seen = win32.wait_until(lambda: (now := player.reading(aspect)) and wanted - 1 <= now.frame <= wanted + extra, 4)
    time.sleep(0.3)
    check(seen and wanted - 1 <= player.frame(aspect) <= wanted + extra, f"after a skip to {target:.3f} s the screen shows frame {player.frame(aspect)} instead of {wanted}")


def is_still(player: Player, aspect: float) -> bool:
    before = player.frame(aspect)
    time.sleep(0.4)
    return player.frame(aspect) == before


def at_the_slowest_and_the_fastest_speed(env: Env):
    for key, speed in ((SLOWER, 0.25), (FASTER, 4)):
        with env.playing(FILM) as player:
            tap(player, [key] * TO_THE_LIMIT, gap=0.01)
            for keys in ([VK_RIGHT] * 3, [VK_LEFT], [VK_RIGHT, VK_LEFT, VK_RIGHT]):
                tap(player, [*keys, VK_SPACE], gap=0.03)
                picture_belongs_to_the_target(player, env.facts[FILM], extra=round(1 + speed * 5))
                player.press(VK_SPACE)
                time.sleep(0.5)


def in_a_turned_and_mirrored_picture(env: Env):
    with env.paused(FILM, switches=BARE) as (player, _):
        player.press("R", ctrl=True)
        player.menu("V\nM\n")
        player.wait("mirror", h=1)
        tap(player, [VK_RIGHT, VK_RIGHT, VK_LEFT, VK_RIGHT])
        picture_belongs_to_the_target(player, env.facts[FILM])
        check(player.reading().mirrored, "the picture is no longer mirrored")


def around_the_end(env: Env):
    """The last picture stays, also at four times the speed. Left leaves the end again."""
    for speed_taps in (0, TO_THE_LIMIT):
        with env.playing(SHORT, FILM) as player:
            tap(player, [FASTER] * speed_taps, gap=0.01)
            for _ in range(3):
                tap(player, [VK_RIGHT] * 8, gap=0.03)
                player.wait("skip", hit="end")
                near(player.still_frame(), SHORT_SECONDS * 30 - 1, 1, "frame at the end")
                tap(player, [VK_LEFT, VK_SPACE], gap=0.03)
                picture_belongs_to_the_target(player, env.facts[SHORT], extra=21)
                player.press(VK_SPACE)
            check(not player.logged("play-index", since=0, index=1), "a skip opened the next file")


def while_the_file_opens(env: Env):
    """Every tap counts, also those before the first picture."""
    for name in (FILM, UHD, "h264_ac3.ts"):
        with env.player(name) as player:
            tap(player, [VK_SPACE] + [VK_RIGHT] * 2, gap=0.03)
            near(player.wait_quiet("skip").number("target"), 20, 0.5, f"{name}: target")
            picture_belongs_to_the_target(player, env.facts[name])


def keys_at_random(env: Env):
    """Skips, pauses and speeds in any order and rhythm, in a film that starts again after its end. Then a last skip."""
    for name, late in {FILM: 0, UHD: 0, "h264_ac3.ts": 0, "mpeg2_ac3.mpg": 0, "cut/h264_mp3.avi": 0, "odd/in fragments.mp4": 2, "odd/clock starts again.ts": 0}.items():
        facts, dice = env.facts[name], random.Random(name)
        with env.playing(name) as player:
            player.press("R")
            player.wait("repeat", mode="one")
            for _ in range(80):
                player.press(dice.choices((VK_RIGHT, VK_LEFT, VK_SPACE, FASTER, SLOWER), weights=(8, 7, 2, 1, 1))[0])
                time.sleep(dice.choice((0.01, 0.03, 0.1, 0.3)))
            time.sleep(0.5)
            tap(player, [VK_LEFT] * 4)
            time.sleep(1.5)                             # the exact picture follows a nearby one
            if not is_still(player, facts["width"] / facts["height"]):
                player.press(VK_SPACE)
            tap(player, [VK_RIGHT])
            picture_belongs_to_the_target(player, facts, late=late)


def in_a_sound_file(env: Env):
    """The position is all there is to see."""
    for speed_key, speed in ((None, 1), (SLOWER, 0.25), (FASTER, 4)):
        with env.playing("audio/flac.flac") as player:
            tap(player, [speed_key] * TO_THE_LIMIT if speed_key else [], gap=0.01)
            tap(player, [VK_SPACE, VK_RIGHT, VK_RIGHT, VK_LEFT, VK_RIGHT, VK_LEFT])
            target = player.wait_quiet("skip", quiet=0.5).number("target")
            near(player.logged("restart")[-1].number("pos"), target, 0.06, "position")
            player.press(VK_SPACE)
            going_on = player.wait("position").number("pos")        # the log has one position per second
            check(target <= going_on <= target + 1.2 * speed, f"after a skip to {target:.3f} s it goes on at {going_on:.3f} s")
