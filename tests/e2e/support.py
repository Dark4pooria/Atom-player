"""What every test gets: the player under test, the clips and a place for measurements."""
import json
import math
from contextlib import contextmanager
from pathlib import Path

from harness import Player

FPS = 30        # of every oracle clip used for exact positions


class Skip(Exception):
    """The test cannot run here; the text says why."""


def check(condition, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def near(value: float, wanted: float, tolerance: float, what: str) -> None:
    check(math.isfinite(value) and abs(value - wanted) <= tolerance, f"{what} is {value:g}, wanted {wanted:g} (within {tolerance:g})")


class Env:
    def __init__(self, exe: Path, media: Path, work: Path):
        self.exe, self.media, self.work = exe, media, work
        self.facts = json.loads((media / "media.json").read_text(encoding="utf-8"))["clips"]
        self.notes: list[str] = []
        self.last_player: Player | None = None

    def note(self, text: str) -> None:
        """Shown in the result table."""
        self.notes.append(text)

    def path(self, name: str) -> Path:
        path = self.media / name
        if name in self.facts and not Path("\\\\?\\" + str(path)).exists():
            raise Skip(f"no clip {name}: run make_media.py")
        return path

    def player(self, *files, folder: str = "player", **options) -> Player:
        """Files are names from media.json or whole paths. The same folder means the same settings."""
        self.last_player = Player(self.exe, [f if isinstance(f, Path) else self.path(f) for f in files], self.work / folder, **options)
        return self.last_player

    @contextmanager
    def playing(self, *files, **options):
        """A player whose first file is on screen."""
        with self.player(*files, **options) as player:
            player.wait("restart", timeout=15, since=0)
            yield player

    @contextmanager
    def paused(self, *files, **options):
        """A player paused early in an oracle clip. Yields it with the number of the frame on screen."""
        with self.playing(*files, **options) as player:
            yield player, player.pause()

