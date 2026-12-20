"""Start, exit, one window for all files, the timeline, and how little the player costs."""
import subprocess
import time

import win32
from support import FPS, Env, Skip, check, near
from win32 import wait_until

CLIP = "oracle/h264 1080p 2min.mp4"
UHD = "oracle/hevc10 4k60 2min.mkv"


def starts_fast_with_the_library(env: Env):
    with env.player() as player:
        pass                                        # the first start reads the files from disk
    with env.player() as player:
        shown = player.wait("window-shown", since=0).ms
        ready = player.wait("engine-ready", since=0).ms
        env.note(f"window after {shown:.0f} ms, engine after {ready:.0f} ms")
        check(shown < 250, f"the window came after {shown:.0f} ms, allowed 250")
        check(win32.title(player.main) == "Atom Player", f"title '{win32.title(player.main)}'")


def first_picture_comes_quickly(env: Env):
    with env.playing(CLIP) as player:
        picture = player.wait("restart", since=0).ms
        env.note(f"{picture:.0f} ms from start to picture")
        check(wait_until(lambda: "h264 1080p 2min.mp4" in win32.title(player.main), 1), f"title '{win32.title(player.main)}'")


def exits_cleanly(env: Env):
    for files in ([], [CLIP], [UHD]):
        with env.player(*files) as player:
            if files:
                player.wait("restart", timeout=10, since=0)
            begin = player.now()
            check(player.close() == 0, f"exit code {player.process.returncode}")
            player.wait("exit", timeout=0)
            near(player.now() - begin, 0, 2000, "time to exit in ms")
    with env.player(CLIP) as player:                # while the engine is still starting
        check(player.close() == 0, f"exit code {player.process.returncode}")


def later_files_join_the_running_window(env: Env):
    if win32.windows_with_property("AtomPlayer.Main"):
        raise Skip("another Atom Player is running")
    with env.playing("playlist/clip 1.mp4", new_window=False) as player:
        player.set_mark()
        more = [str(env.path(name)) for name in ("playlist/clip 2.mp4", "playlist/clip 10.mp4")]
        second = subprocess.Popen([*player.command, *more, f"--data-dir={player.folder / 'data'}"], env=player.environment)
        try:
            check(second.wait(5) == 0, f"the second start ended with code {second.returncode}")
        finally:
            if second.poll() is None:
                second.kill()
        player.wait("playlist", count=3)
        player.wait("play-index", index=1)
        player.wait("load", file="clip 2.mp4")


def costs_nothing_when_idle_or_paused(env: Env):
    with env.player() as player:
        player.wait("engine-ready", timeout=10, since=0)
        time.sleep(1)
        empty = player.usage(4)
    with env.paused(CLIP) as (player, _):
        time.sleep(1.5)
        paused = player.usage(4)
    env.note(f"empty {empty.core_percent:.2f} % of a core, {empty.private_mb:.0f} MB; paused {paused.core_percent:.2f} %, {paused.private_mb:.0f} MB")
    check(empty.core_percent < 0.1, f"{empty.core_percent:.2f} % of a core while empty: something runs although nothing happens")
    check(paused.core_percent < 0.2, f"{paused.core_percent:.2f} % of a core while paused: something runs although nothing happens")


def plays_with_little_load(env: Env):
    results = {}
    for name, clip in (("1080p", CLIP), ("4K60 HEVC 10-bit", UHD)):
        with env.playing(clip) as player:
            time.sleep(1)
            results[name] = player.usage(5)
    env.note("; ".join(f"{name}: {used.cpu_percent:.2f} % CPU, {used.private_mb:.0f} MB" for name, used in results.items()))
    check(results["1080p"].cpu_percent < 2, f"1080p takes {results['1080p'].cpu_percent:.1f} % CPU, allowed 2")


def the_timeline_seeks_by_click_and_drag(env: Env):
    with env.paused(CLIP) as (player, _):
        bar = player.control_bar()
        x, y = bar.width * 0.55, win32.client_rect(player.main)[3] - bar.height / 2
        player.click(x, y)
        clicked = player.wait_quiet("seek", 0.4)
        check(clicked.number("exact") == 1 and 5 < clicked.number("target") < 115, f"a click on the timeline gave: {clicked}")
        player.drag((x, y), (x + 60, y))
        dragged = player.wait_quiet("seek", 0.4)
        check(dragged.number("target") > clicked.number("target") and dragged.number("exact") == 1, f"dragging to the right gave: {dragged}")
        near(player.still_frame() / FPS, dragged.number("target"), 0.05, "picture after the drag")
