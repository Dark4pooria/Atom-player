"""One test per clip: it opens, has the right length and size, shows the right picture and keeps going."""
import win32
from harness import Player
from support import Env, check, near


def tests(env: Env):
    """run.py calls this to get (name, test) pairs."""
    for name, facts in env.facts.items():
        if facts["playable"] and facts["group"] in ("matrix", "audio", "odd"):
            yield name, lambda env, name=name, facts=facts: plays(env, name, facts)


def plays(env: Env, name: str, facts: dict) -> None:
    with env.player(name) as player:
        loaded = player.wait_any("loaded", "failed", timeout=15, since=0)
        check(loaded.tag == "loaded", f"refused: {loaded}")
        player.wait("restart", timeout=10, since=0)
        if facts["duration"]:
            near(loaded.number("duration"), facts["duration"], facts.get("tolerance", 0.5), "duration")
        if facts["video"]:
            shows_the_right_picture(player, facts)
        else:
            time_passes(player)


def time_passes(player: Player) -> None:
    def far_enough():
        return any(event.number("pos") >= 1 for event in player.logged("position", since=0))
    check(win32.wait_until(far_enough, 5), "the position stands still")


def shows_the_right_picture(player: Player, facts: dict) -> None:
    """The frame number is only readable where the picture has the right shape, so this checks the aspect ratio too."""
    aspect = facts["width"] / facts["height"]
    if facts["code"]:
        first = win32.wait_until(lambda: player.reading(aspect), 2)
        check(first, "the picture is garbled: its frame number cannot be read")
        turned = first.rotation, first.mirrored
        check(turned == (facts.get("rotation", 0), False), f"the picture is turned: {turned}")
        if facts["duration"] and facts["duration"] < 1:
            return
        moves = win32.wait_until(lambda: (now := player.reading(aspect)) and now.frame > first.frame, 2, interval=0.05)
        check(moves, "the picture stands still")
        if facts["video_codec"] != "dirac":     # known fault: the engine's decoder delivers no pictures after a jump back
            starts_over(player, aspect)
    elif min(facts["width"], facts["height"]) >= 16:
        check(player.picture(aspect).brightness() > 20, "the picture is black")


def starts_over(player: Player, aspect: float) -> None:
    """The left arrow key goes back to the first frame, from wherever the film is paused."""
    player.press(win32.VK_SPACE)
    player.press(win32.VK_LEFT)
    player.wait("restart")
    reached = win32.wait_until(lambda: (now := player.reading(aspect)) and now.frame <= 2, 1)
    check(reached, f"the left arrow key went to frame {player.frame(aspect)} instead of the first")
