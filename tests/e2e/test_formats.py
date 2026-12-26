"""One test per clip: it opens, has the right length and size, shows the right picture, skips exactly 10 seconds, goes on playing
and has the right sound."""
import array
import struct
import time
from dataclasses import dataclass
from pathlib import Path

import win32
from harness import Player
from support import BARE, Env, check, near

TONE = 440          # Hz, in every clip with sound
SKIP = 10


def tests(env: Env):
    """run.py calls this to get (name, test) pairs."""
    for name, facts in env.facts.items():
        if facts["playable"] and facts["group"] in ("matrix", "audio", "odd", "cut"):
            yield name, lambda env, name=name, facts=facts: plays(env, name, facts)


def plays(env: Env, name: str, facts: dict) -> None:
    with env.player(name, switches=BARE) as player:
        loaded = player.wait_any("loaded", "failed", timeout=15, since=0)
        check(loaded.tag == "loaded", f"refused: {loaded}")
        player.wait("restart", timeout=10, since=0)
        if facts["duration"]:
            near(loaded.number("duration"), facts["duration"], facts.get("tolerance", 0.5), "duration")
        if facts["video"]:
            shows_the_right_picture(player, facts)
        else:
            time_passes(player)
        if facts.get("skips", True):
            skips_exactly(player, facts)
    if facts["audio"]:
        has_the_right_sound(env, name)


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
        check(facts["duration"] and facts["duration"] < 1 or moves(player, aspect, first.frame), "the picture stands still")
    elif min(facts["width"], facts["height"]) >= 16:
        check(player.picture(aspect).brightness() > 20, "the picture is black")


def moves(player: Player, aspect: float, frame: int) -> bool:
    return bool(win32.wait_until(lambda: (now := player.reading(aspect)) and now.frame > frame, 2, interval=0.05))


def skips_exactly(player: Player, facts: dict) -> None:
    """Forward as often as the clip has room, back again and to the start, all while paused. Then it goes on."""
    aspect = facts["width"] / facts["height"] if facts["code"] else 0
    player.press(win32.VK_SPACE)
    time.sleep(0.2)
    first = player.frame(aspect) if aspect else None
    room = max(0, int(((facts["duration"] or facts.get("plays", 0)) - 3) // SKIP))
    forward = [win32.VK_RIGHT] * room
    back = [win32.VK_LEFT] * (room + 1)
    one_picture = 1 / facts["fps"] if aspect else 0
    paused_at = position = None
    for key in forward + back:
        delta = SKIP if key == win32.VK_RIGHT else -SKIP
        player.press(key)
        target = player.wait("skip").number("target")
        if position is None:
            paused_at = position = max(0, target - delta)
        near(target, max(0, position + delta), one_picture + 0.002, "target of a skip")
        position = target
        check(win32.wait_until(lambda: arrived(player, target), 8), f"the position after a skip is not {target}: {player.logged('restart')[-1:]}")
        if aspect:
            wanted = max(0, first + round((target - paused_at) * facts["fps"]))
            shown = win32.wait_until(lambda: (now := player.reading(aspect)) and wanted - facts.get("gap", 1) <= now.frame <= wanted + 1, 2)
            check(shown, f"after a skip to {target:.3f} s the screen shows frame {player.frame(aspect)} instead of {wanted}")
    frame = player.frame(aspect) if aspect else None
    player.press(win32.VK_SPACE)
    begin = player.mark
    check(win32.wait_until(lambda: any(e.number("pos") > position + 0.5 for e in player.logged("position", since=begin)), 4), "it does not go on after the skips")
    check(not aspect or moves(player, aspect, frame), "the picture stands still after the skips")


def arrived(player: Player, target: float) -> bool:
    """A nearby picture may come first."""
    exact = player.logged("seek", exact=1)
    return bool(exact) and any(e.ms >= exact[-1].ms and abs(e.number("pos") - target) < 0.06 for e in player.logged("restart"))


def has_the_right_sound(env: Env, name: str) -> None:
    """Plays a second time into a file, which needs no sound card and goes as fast as the player can."""
    with env.player(name, folder="sound", sound="pcm") as player:
        file = player.folder / "audiodump.wav"
        sound = win32.wait_until(lambda: Sound.read(file, seconds=2), 15, interval=0.05)
        check(sound, "no sound")
    file.unlink(missing_ok=True)
    loudest = max(map(abs, sound.samples))
    check(loudest > 0.02, f"the sound is silent: {loudest:.4f}")
    near(sound.pitch(loudest / 4), TONE, TONE * 0.02, "pitch")


@dataclass
class Sound:
    """The first channel of a WAV file."""
    rate: int
    samples: list[float]

    @classmethod
    def read(cls, file: Path, seconds: float) -> "Sound | None":
        """The last of these seconds; None while the player has not written as much. It only enters the sizes when it closes the file."""
        wav, at = file.read_bytes() if file.exists() else b"", 12
        while wav[at:at + 4] not in (b"data", b""):
            if wav[at:at + 4] == b"fmt ":
                kind, channels, rate, _, _, bits = struct.unpack_from("<HHIIHH", wav, at + 8)
                if kind == 0xFFFE:
                    kind, = struct.unpack_from("<H", wav, at + 32)
            at += 8 + struct.unpack_from("<I", wav, at + 4)[0]
        wanted = int(seconds * rate) * channels * bits // 8 if wav[at:] else 0
        data = wav[at + 8:][:wanted][-wanted // 2:]
        if not wanted or len(wav) < at + 8 + wanted:
            return None
        values = array.array("f" if kind == 3 else {8: "B", 16: "h", 32: "i"}[bits], data)[::channels]
        return cls(rate, [v if kind == 3 else v / 128 - 1 if bits == 8 else v / (1 << bits - 1) for v in values])

    def pitch(self, threshold: float) -> float:
        """How often a second it rises from below the threshold to above."""
        rises, low = 0, False
        for value in self.samples:
            rises += low and value > threshold
            low = value < -threshold or low and value <= threshold
        return rises * self.rate / len(self.samples)
