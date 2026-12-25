"""What every test gets: the player under test, the clips and a place for measurements."""
import json
import math
from contextlib import contextmanager
from pathlib import Path

from harness import Player

FPS = 30        # of every oracle clip used for exact positions
BARE = ("bare",)            # for tests that judge the picture itself: nothing lies over it


class Skip(Exception):
    """The test cannot run here; the text says why."""


def check(condition, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def near(value: float, wanted: float, tolerance: float, what: str) -> None:
    check(math.isfinite(value) and abs(value - wanted) <= tolerance, f"{what} is {value:g}, wanted {wanted:g} (within {tolerance:g})")


class Env:
    """way: words for ATOM_TEST that every player gets. old: the program of 1.0.0, if there is one. kind: what drives the player."""

    def __init__(self, exe: Path, media: Path, work: Path, way: tuple[str, ...] = (), old: Path | None = None, kind: type[Player] = Player):
        self.exe, self.media, self.work, self.way, self.old, self.kind = exe, media, work, way, old, kind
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

    def player(self, *files, folder: str = "player", switches: tuple[str, ...] = (), **options) -> Player:
        """Files are names from media.json or whole paths. The same folder means the same settings."""
        words = dict.fromkeys((*self.way, *switches))
        self.last_player = self.kind(self.exe, [f if isinstance(f, Path) else self.path(f) for f in files], self.work / folder, switches=words, **options)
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

