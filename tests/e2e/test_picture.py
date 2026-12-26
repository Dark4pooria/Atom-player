"""Rotation and mirroring, judged by the pixels on screen. Without bars: they would lie over the frame number of a turned picture."""
from harness import Player
from oracle import Reading
from support import BARE, Env, check
from win32 import wait_until

CLIP = "oracle/360p 60s.mp4"


def shows(player: Player, frame: int, rotation: int, mirrored: bool) -> None:
    wanted = Reading(frame, rotation, mirrored)
    check(wait_until(lambda: player.reading() == wanted, 2), f"the picture is {player.reading()}, wanted {wanted}")


def rotates_in_quarter_turns(env: Env):
    with env.paused(CLIP, switches=BARE) as (player, frame):
        for degrees in (90, 180, 270, 0):
            player.press("R", ctrl=True)
            player.wait("rotate", degrees=degrees)
            shows(player, frame, degrees, False)
        check(not player.logged("load", since=player.mark), "rotating reloaded the file")


def mirrors_both_ways_also_when_turned(env: Env):
    """Through the context menu: Video, then the two Mirror items, horizontal first."""
    with env.paused(CLIP, switches=BARE) as (player, frame):
        player.menu("V\nM\n")
        player.wait("mirror", h=1, v=0)
        shows(player, frame, 0, True)
        player.menu("V\nMM\n")
        player.wait("mirror", h=1, v=1)
        shows(player, frame, 180, False)            # both flips together are half a turn
        player.menu("V\nM\n")
        player.wait("mirror", h=0, v=1)
        player.press("R", ctrl=True)
        shows(player, frame, 270, True)             # a quarter turn, then upside down


def effects_do_not_carry_over_to_the_next_file(env: Env):
    with env.paused(CLIP, "oracle/h264 1080p 2min.mp4", switches=BARE) as (player, _):
        player.press("R", ctrl=True)
        player.wait("rotate", degrees=90)
        player.press("N")
        player.wait("restart")
        upright = wait_until(lambda: (now := player.reading()) and (now.rotation, now.mirrored) == (0, False), 2)
        check(upright, f"the next file is shown as {player.reading()}")
