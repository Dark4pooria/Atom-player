"""Files that cannot be played are marked and skipped. Never a hang, never an endless loop."""
from pathlib import Path

import win32
from support import Env, check
from win32 import VK_SPACE

GOOD = "oracle/360p 60s.mp4"
BAD = ["broken/zero bytes.mp4", "broken/text.avi", "broken/noise.mkv", "broken/cut without index.mp4"]


def broken_files_are_skipped(env: Env):
    with env.player(*BAD, GOOD) as player:
        player.wait("play-index", timeout=15, since=0, index=len(BAD))
        player.wait("restart", timeout=10, since=0)
        failed = [event.fields["file"] for event in player.logged("failed", since=0)]
        check(failed == [Path(name).name for name in BAD], f"reported as broken: {failed}")


def only_broken_files_with_repeat_all_end_quietly(env: Env):
    with env.player(*BAD) as player:
        win32.wait_until(lambda: len(player.logged("failed", since=0)) >= len(BAD), 15)
        player.press("R")
        player.press("R")
        player.wait("repeat", mode="all")
        player.press(VK_SPACE)
        player.never("exit", 2.0)
        tries = len(player.logged("load", since=0))
        check(tries <= 2 * len(BAD), f"{tries} attempts to open {len(BAD)} broken files")
        usage = player.usage(2)
        check(usage.core_percent < 2, f"{usage.core_percent:.1f} % of a core after giving up")


def a_cut_file_plays_as_far_as_it_goes(env: Env):
    with env.playing("broken/cut with index.mp4", GOOD) as player:
        player.wait("play-index", timeout=15, since=0, index=1)


def missing_and_locked_files_are_skipped(env: Env):
    locked = env.path("names/plain copy.mp4")
    with win32.locked(locked), env.player(env.media / "not there.mp4", locked, GOOD) as player:
        player.wait("play-index", timeout=15, since=0, index=2)
        player.wait("restart", timeout=10, since=0)


def unusual_names_open(env: Env):
    names = [name for name, facts in env.facts.items() if facts["group"] == "names"]
    with env.playing(*names) as player:
        for index, name in enumerate(names):
            player.wait("loaded", timeout=10, since=0, file=Path(name).name)
            player.wait("restart", timeout=10, since=0 if index == 0 else None)
            if index + 1 < len(names):
                player.press("N")
        check(not player.logged("failed", since=0), "a file with an unusual name failed")
        env.note(f"{len(names)} names, longest path {max(len(str(env.path(n))) for n in names)} characters")
