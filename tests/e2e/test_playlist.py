"""Order, next and previous, the end of the list, dropping files, and that nothing about the files is ever stored."""
import win32
from harness import Player
from support import BARE, Env, Skip, check
from win32 import VK_SPACE

RED, GREEN, BLUE = "playlist/clip 1.mp4", "playlist/clip 2.mp4", "playlist/clip 10.mp4"     # 3 s each
LONG = "oracle/360p 60s.mp4"
COLOURS = {"red": (255, 0, 0), "green": (0, 128, 0), "blue": (0, 0, 255)}


def shows_colour(player: Player, colour: str) -> None:
    def seen():
        return all(abs(a - b) < 40 for a, b in zip(player.uncovered().average(), COLOURS[colour]))
    check(win32.wait_until(seen, 2), f"the picture is not {colour} but {player.uncovered().average()}")


def plays_in_order_then_stops_and_starts_again(env: Env):
    with env.playing(RED, GREEN, BLUE, switches=BARE) as player:
        player.wait("playlist", since=0, count=3)
        for index, colour in enumerate(COLOURS):
            player.wait("play-index", timeout=6, since=0, index=index)
            shows_colour(player, colour)
        player.set_mark()
        player.wait("view", timeout=6, library=1)
        player.never("play-index", 1.0, index=0)
        player.press(VK_SPACE)
        player.wait("play-index", index=0)


def a_folder_opens_in_explorer_order(env: Env):
    wanted = ["clip 1.mp4", "clip 2.mp4", "clip 10.mp4", "clip 3.mp4"]      # the last one is in a subfolder; notes.txt is ignored
    with env.playing(env.path("playlist")) as player:
        player.wait("playlist", since=0, count=len(wanted))
        for index in range(1, len(wanted)):
            player.press("N")
            player.wait("play-index", index=index)
            player.wait("restart")
        order = [event.fields["file"] for event in player.logged("load", since=0)]
        check(order == wanted, f"played in the order {order}")


def next_and_previous(env: Env):
    with env.playing(RED, LONG, GREEN) as player:
        player.press("N")
        player.wait("play-index", index=1)
        player.wait("restart")
        player.press("P")
        player.wait("play-index", index=0)
        player.wait("restart")
        player.press("N")
        player.wait("restart")
        player.press(win32.VK_RIGHT)                # more than 3 s in: previous restarts the file
        player.wait("restart")
        player.press("P")
        player.never("play-index", 0.7, index=0)
        check(player.frame() < 60, "previous did not go back to the start of the file")


def stop_shows_the_library(env: Env):
    with env.playing(LONG) as player:
        player.press("S")
        player.wait("view", library=1)
        player.never("restart", 0.5)
        player.press(VK_SPACE)
        player.wait("restart")


def dropped_files_join_and_play(env: Env):
    with env.playing(LONG, switches=BARE) as player:
        player.drop([env.path(GREEN), env.path(RED)], 300, 200)
        if not win32.wait_until(lambda: player.logged("playlist", count=3), 2) and win32.user32.GetPropW(player.main, "OleDropTargetInterface"):
            raise Skip("the window is an OLE drop target, which needs a real mouse: check by hand")
        player.wait("playlist", count=3)
        player.wait("play-index", index=1)
        shows_colour(player, "green")


def nothing_about_the_files_is_stored(env: Env):
    with env.playing(RED, GREEN, folder="private") as player:
        player.press("N")
        player.wait("restart")
        check(player.close() == 0, "the player did not exit cleanly")
        stored = [file for file in (player.folder / "data").rglob("*") if file.is_file()]
    for file in stored:
        content = file.read_bytes()
        for secret in ("clip 1", "clip 2", "playlist"):
            check(secret.encode() not in content and secret.encode("utf-16-le") not in content, f"{file.name} contains '{secret}'")
    with env.player(folder="private") as player:
        player.press(VK_SPACE)
        player.never("load", 1.0)
        check(not player.logged("play-index", since=0), "the old playlist is still there")
