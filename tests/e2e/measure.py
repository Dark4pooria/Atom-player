"""Measures how fast and how light the player is, alone or beside 1.0.0.

    python tests/e2e/measure.py <AtomPlayer.exe> <media dir> [--against <AtomPlayer.exe of 1.0.0>] [--out file] [--part name ...]
    python tests/e2e/measure.py --report <file>

Parts: start, skips, clock, load, film, growth; without any, all of them (about 35 minutes with 1.0.0 beside it, 20 alone).
Both programs run in turn, so whatever else the PC does meets them alike. Each run is written to the file at once; called again with
the same file, it goes on where it stopped and repeats the runs in which the PC was not quiet. The end prints the tables of docs/performance.md. Nearly all windows lie on top,
on the second screen if there is one: do not cover them, and leave the PC alone meanwhile.
"""
import argparse
import hashlib
import json
import os
import sys
import tempfile
import threading
import time
from collections import Counter
from contextlib import contextmanager, nullcontext
from dataclasses import dataclass
from functools import partial
from pathlib import Path
from typing import Callable

sys.dont_write_bytecode = True
import measure_report  # noqa: E402
import probes  # noqa: E402
import screen  # noqa: E402
import win32  # noqa: E402
from harness import Player  # noqa: E402
from measure_report import NEW, OLD  # noqa: E402
from old_player import OldPlayer  # noqa: E402
from support import BARE, FPS, Env, check  # noqa: E402
from test_arrow_keys import CLIP, UHD  # noqa: E402
from win32 import VK_LEFT, VK_RIGHT, VK_SPACE  # noqa: E402

SOUND = "audio/flac.flac"
MIXED = ("h264_aac.mp4", "hevc-10bit_eac3.mkv", "audio/mp3 with cover.mp3", "odd/chapters and many tracks.mkv", "h264_ac3.ts")
WINDOW = 1280, 760          # DIPs, for the load: as large as people have it
LATE_MS = 25                # one and a half frames of a film with 60 in a second
Values = dict[str, float | list[float] | str]


@dataclass
class Lengths:
    settle: float = 4       # longer than the controls stay
    load: float = 6
    film: float = 60
    files: int = 200
    skips: int = 1000
    taps: int = 9
    clock: tuple[int, ...] = (11, 10, 10)       # taps right, left, right: the clip is only two minutes long


LONG, SHORT = Lengths(), Lengths(load=1, film=4, files=5, skips=20, taps=3, clock=(2, 2, 2))
lengths = LONG


# ---------------------------------------------------------------------------------------------------- parts

def first_picture(env: Env, clip: str = "") -> Values:
    """And how long the program takes to end when its window is closed at once."""
    with env.player(*([clip] if clip else [])) as player:
        shown = {"window": player.wait("window-shown", since=0).ms}
        if clip:
            shown["picture"] = player.wait("restart", timeout=15, since=0).ms
        else:
            player.wait("engine-ready", since=0)
        begin = time.perf_counter()
        check(player.close() == 0, "the player did not end well")
        return shown | {"closed": (time.perf_counter() - begin) * 1000}


def skips(env: Env, clip: str, fps: int) -> Values:
    with env.paused(clip) as (player, frame):
        first, exact = timed_skips(player, frame, [(VK_RIGHT, 10 * fps)] * lengths.taps, rest=0.5)
    with env.paused(clip) as (player, _):
        return {"first": first, "exact": exact, "position": [time_to_position(player) for _ in range(lengths.taps)]}


def timed_skips(player: Player, aim: int, taps: list[tuple[int, int]], every: float = 0, rest: float = 0) -> tuple[list[float], list[float]]:
    """Milliseconds from each key until any new picture and until the exact one are on the screen.
    taps: key and how many frames it skips. every, rest: seconds from key to key, and from the exact picture to the next key."""
    first, exact = [], []
    on_top(player)
    time.sleep(0.5)
    with screen.Eye(player.film_window()) as eye:
        for key, frames in taps:
            before, aim, begin = aim, aim + frames, time.perf_counter()
            player.press(key)
            seen = eye.watch(3, until=lambda frame: abs(frame - aim) <= 1)
            new = [s for s in seen if s.frame is not None and abs(s.frame - before) > 1]
            check(new and abs(new[-1].frame - aim) <= 1, f"frame {aim} did not come, only {[s.frame for s in seen]}")
            first.append(new[0].ms - begin * 1000)
            exact.append(new[-1].ms - begin * 1000)
            time.sleep(max(0, max(begin + every, new[-1].ms / 1000 + rest) - time.perf_counter()))
    return first, exact


def skips_while_playing(env: Env, clip: str, fps: int) -> Values:
    """The controls have left before each key. Every key comes at the same place of the film for every program, because the way from the
    last key frame to the exact picture takes as long as it is."""
    rest, first, exact = 3 * fps, [], []
    with env.playing(clip) as player:
        on_top(player)
        with screen.Eye(player.film_window()) as eye:
            place = rest
            for _ in range(lengths.taps):
                last = next(reversed(eye.watch(20, until=lambda frame: place <= frame < place + fps)), None)
                check(last and last.frame is not None and last.frame >= place, f"the film did not come to frame {place}")
                begin = time.perf_counter()
                player.press(VK_RIGHT)
                seen = [s for s in eye.watch(1.2) if s.frame is not None and s.ms > last.ms]
                target = player.wait("skip", delta=10).number("target") * fps
                near = [s for s in seen if abs(s.frame - last.frame - (s.ms - last.ms) * fps / 1000) > fps / 2]
                there = [s for s in near if s.frame >= target - 1]
                check(there and there[0].frame < target + fps / 2, f"frame {target:.0f} did not come, only {[s.frame for s in seen]}")
                first.append(near[0].ms - begin * 1000)
                exact.append(there[0].ms - begin * 1000)
                place = round(target) + rest
    with env.playing(clip) as player, controls_kept(player):
        time.sleep(0.5)
        return {"first": first, "exact": exact, "position": [time_to_position(player, running=True) for _ in range(lengths.taps)]}


def time_to_position(player: Player, running=False) -> float:
    """running: the clock moves by itself once a second, so the key comes right after that."""
    if running:
        now = player.time_shown()
        check(win32.wait_until(lambda: player.time_shown().other_words(now), 3, interval=0), "the film does not run")
    before, begin = player.time_shown(), time.perf_counter()
    player.press(VK_RIGHT)
    check(win32.wait_until(lambda: player.time_shown().other_words(before), 1, interval=0), "the position does not change")
    taken = (time.perf_counter() - begin) * 1000
    time.sleep(0.4)
    return taken


def skips_in_a_row(env: Env, switches: tuple[str, ...] = ()) -> Values:
    """0.7 s apart: the graphics card slows its decoder down only after about 11 s in which nothing but the film changes."""
    right, left, again = lengths.clock
    taps = [(VK_RIGHT, 10 * FPS)] * right + [(VK_LEFT, -10 * FPS)] * left + [(VK_RIGHT, 10 * FPS)] * again
    with env.paused(CLIP, switches=switches) as (player, frame):
        _, exact = timed_skips(player, frame, taps, every=0.7)
    half = len(exact) // 2 + 1
    return {"exact": exact[:half], "exact late": exact[half:]}


def on_top(player: Player, size: tuple[int, int] = WINDOW) -> None:
    """In sight, so that Windows really puts it together with the desktop, but without the keyboard."""
    factor = win32.scale(player.main)
    screens = win32.monitors()
    x, y, _, _ = next((s for s in screens if s[:2] != (0, 0)), screens[0])
    win32.show_on_top(player.main, x + 40, y + 40, round(size[0] * factor), round(size[1] * factor))
    win32.let_finish(player.main)


@contextmanager
def controls_kept(player: Player):
    """A hand on the mouse: the pointer moves by a pixel now and then."""
    done = threading.Event()

    def move():
        step = 0
        while not done.wait(0.8):
            _, _, width, height = win32.client_rect(player.main)
            win32.post(player.main, win32.WM_MOUSEMOVE, 0, win32.point(width // 2 + step % 2, height // 3))
            step += 1
    hand = threading.Thread(target=move)
    hand.start()
    try:
        yield
    finally:
        done.set()
        hand.join()


def load(env: Env, clip: str = "", paused=False, controls=False) -> Values:
    with env.player(*([clip] if clip else [])) as player:
        if clip:
            player.wait("restart", timeout=15, since=0)
        if paused:
            player.press(VK_SPACE)
        on_top(player)
        with controls_kept(player) if controls else nullcontext():
            time.sleep(lengths.settle)
            return one_load(player, lengths.load)


def one_load(player: Player, seconds: float) -> Values:
    pid = player.process.pid
    desktop, cycles = probes.desktop()
    card, desktop_card, before, begin = probes.GraphicsCard(pid), probes.GraphicsCard(desktop), probes.threads(pid), time.perf_counter()
    usage = player.usage(seconds)
    after, passed = probes.threads(pid), time.perf_counter() - begin
    desktop_core = (probes.desktop()[1] - cycles) / win32.cycles_per_second() / passed * 100
    wakes = {thread: (count - before.get(thread, 0)) / passed for thread, count in after.items()}
    by_name = Counter()
    for thread, rate in wakes.items():
        by_name[probes.thread_name(thread)] += rate
    three_d, decoder, card_mb = card.since_last()
    return {"cpu": usage.cpu_percent, "core": usage.core_percent, "3d": three_d, "decoder": decoder, "memory": usage.private_mb, "card memory": card_mb,
            "wakes": sum(wakes.values()), "threads": len(after), "desktop core": desktop_core, "desktop 3d": desktop_card.since_last()[0],
            "note": ", ".join(f"{name} {rate:.1f}" for name, rate in by_name.most_common(8) if rate >= 0.1)}


def film(env: Env, controls=False) -> Values:
    """Full screen. A frame that never came on the screen is lost, one that stood too long is late."""
    with env.playing(UHD) as player:
        on_top(player)
        player.press("F")
        player.wait("fullscreen", on=1)
        with controls_kept(player) if controls else nullcontext(), screen.Eye(player.film_window()) as eye:
            time.sleep(lengths.settle)
            seen = eye.watch(lengths.film)
    came = [s for before, s in zip([None, *seen], seen) if s.frame is not None and (before is None or before.frame != s.frame)]
    check(len(came) > 1, "the film cannot be read from the screen: something lies over it")
    stood = [b.ms - a.ms for a, b in zip(came, came[1:])]
    return {"frames": len(came), "lost": sum(max(0, b.frame - a.frame - 1) for a, b in zip(came, came[1:])), "late": sum(ms > LATE_MS for ms in stood),
            "longest": max(stood), "unreadable": sum(s.frame is None for s in seen)}


def file_changes(env: Env) -> Values:
    def change(times: int) -> None:
        for _ in range(times):
            player.press("N")
            player.wait("restart", timeout=10)
    with env.playing(*MIXED) as player:
        for mode in ("one", "all"):
            player.press("R")
            player.wait("repeat", mode=mode)
        change(25)
        before = holdings(player)
        change(lengths.files)
        return grown(before, holdings(player))


def many_skips(env: Env) -> Values:
    def skip(times: int) -> None:
        for i in range(times):
            player.press(VK_RIGHT if i // 10 % 2 == 0 else VK_LEFT)
            time.sleep(0.05)
        player.wait_quiet("restart")
    with env.paused(CLIP) as (player, _):
        skip(50)
        before = holdings(player)
        skip(lengths.skips)
        return grown(before, holdings(player))


def holdings(player: Player) -> dict[str, float]:
    time.sleep(2)
    return probes.holdings(int(player.process._handle), player.process.pid)


def grown(before: dict[str, float], after: dict[str, float]) -> Values:
    return {f"{name} {when}": value for when, all_values in (("before", before), ("after", after)) for name, value in all_values.items()}


# ---------------------------------------------------------------------------------------------------- runs

@dataclass(frozen=True)
class Task:
    part: str
    state: str
    run: Callable[[Env], Values]
    old_too: bool = True        # False: a state that 1.0.0 does not have
    once: bool = False


TASKS = (
    Task("start", "empty", first_picture),
    Task("start", "1080p", partial(first_picture, clip=CLIP)),
    Task("start", "4K60", partial(first_picture, clip=UHD)),
    Task("skips", "1080p", partial(skips, clip=CLIP, fps=FPS)),
    Task("skips", "4K60", partial(skips, clip=UHD, fps=60)),
    Task("skips", "1080p playing", partial(skips_while_playing, clip=CLIP, fps=FPS)),
    Task("skips", "4K60 playing", partial(skips_while_playing, clip=UHD, fps=60)),
    Task("clock", "1080p", skips_in_a_row),
    Task("clock", "1080p, bare", partial(skips_in_a_row, switches=BARE), old_too=False),
    Task("load", "empty", load),
    Task("load", "1080p paused", partial(load, clip=CLIP, paused=True)),
    Task("load", "1080p playing", partial(load, clip=CLIP)),
    Task("load", "1080p playing, controls", partial(load, clip=CLIP, controls=True), old_too=False),
    Task("load", "4K60 paused", partial(load, clip=UHD, paused=True)),
    Task("load", "4K60 playing", partial(load, clip=UHD)),
    Task("load", "4K60 playing, controls", partial(load, clip=UHD, controls=True), old_too=False),
    Task("load", "sound", partial(load, clip=SOUND)),
    Task("film", "4K60", film),
    Task("film", "4K60, controls", partial(film, controls=True)),
    Task("growth", "files", file_changes, once=True),
    Task("growth", "skips", many_skips, once=True),
)


class MeasuringEnv(Env):
    """Remembers its players, to see afterwards whether somebody at the PC has got in between."""

    def __init__(self, *arguments, **options):
        super().__init__(*arguments, **options)
        self.players: list[Player] = []

    def player(self, *files, **options) -> Player:
        self.players.append(super().player(*files, **options))
        return self.players[-1]


def one_run(task: Task, exe: Path, kind: type[Player], media: Path) -> Values:
    """Somebody who types in another window, or covers this one, spoils a run. Then it is done again."""
    for _ in range(3):
        with tempfile.TemporaryDirectory(prefix="atom-measure-", ignore_cleanup_errors=True) as work:
            env = MeasuringEnv(exe, media, Path(work), kind=kind)
            try:
                values = task.run(env)
                key = next(filter(None, (player.foreign_modifier() for player in env.players)), None)
                if not key:
                    return values
                trouble = f"somebody held a key on this PC ({key})"
            except AssertionError as error:
                trouble = str(error)
        print(f"     again, {task.part} {task.state}: {trouble}", flush=True)
    sys.exit(f"{task.part} {task.state} failed three times with {exe}. The runs so far are kept.")


def fingerprint(exe: Path) -> str:
    return hashlib.sha256(exe.read_bytes()).hexdigest()[:12]


def run_all(programs: dict[str, tuple[Path, type[Player]]], media: Path, parts: list[str], rounds: int, out: Path) -> None:
    """Round by round, and in every other round the second program first."""
    marks = {who: fingerprint(exe) for who, (exe, _) in programs.items()}
    done = {(r["part"], r["state"], r["who"], r["round"]) for r in measure_report.read(out) if r["program"] == marks.get(r["who"]) and r["quiet"]}
    plan = [(task, who, turn) for turn in range(1, rounds + 1) for task in TASKS for who in (programs if turn % 2 else [*programs][::-1])
            if (not parts or task.part in parts) and (task.old_too or who == NEW) and (turn == 1 or not task.once)]
    plan = [(task, who, turn) for task, who, turn in plan if (task.part, task.state, who, turn) not in done]
    begin = time.perf_counter()
    for number, (task, who, turn) in enumerate(plan, 1):
        quiet, hands = probes.wait_quiet_pc(), probes.last_input()
        values = one_run(task, *programs[who], media)
        quiet = quiet and probes.last_input() == hands          # nobody has touched mouse or keyboard meanwhile
        with open(out, "a", encoding="utf-8") as file:
            file.write(json.dumps({"part": task.part, "state": task.state, "who": who, "round": turn, "program": marks[who], "quiet": quiet, "values": values}) + "\n")
            file.flush()
            os.fsync(file.fileno())         # this must outlive a crash of the PC
        print(f"{number:3} of {len(plan)}, {(time.perf_counter() - begin) / 60:4.1f} min: {task.part} {task.state}, {who}{'' if quiet else ', PC NOT QUIET'}", flush=True)


def main() -> int:
    global lengths
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("exe", type=Path, nargs="?")
    parser.add_argument("media", type=Path, nargs="?")
    parser.add_argument("--against", type=Path, metavar="EXE", help="AtomPlayer.exe of 1.0.0")
    parser.add_argument("--part", action="append", default=[], choices=dict.fromkeys(task.part for task in TASKS), help="only this part; may be given several times")
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--out", type=Path, help="where the runs are kept; default: a new file in the temporary folder")
    parser.add_argument("--short", action="store_true", help="a trial of the script itself: everything once and very short. Its numbers mean nothing")
    parser.add_argument("--report", type=Path, metavar="FILE", help="only print the tables of an earlier run")
    args = parser.parse_args()
    if args.report:
        print(measure_report.tables(measure_report.read(args.report)))
        return 0
    if not args.exe or not args.media:
        parser.error("which program, and where are the films?")
    programs = ({OLD: (args.against.resolve(), OldPlayer)} if args.against else {}) | {NEW: (args.exe.resolve(), Player)}
    for exe, _ in programs.values():
        if not exe.exists():
            parser.error(f"no program {exe}")
    out = args.out or Path(tempfile.mkdtemp(prefix="atom-measure-")) / "runs.jsonl"
    out.parent.mkdir(parents=True, exist_ok=True)
    if args.short:
        lengths = SHORT
    run_all(programs, args.media.resolve(), args.part, 1 if args.short else args.rounds, out)
    marks = {fingerprint(exe) for exe, _ in programs.values()}
    print("\n" + measure_report.tables([r for r in measure_report.read(out) if r["program"] in marks]) + f"\nRuns: {out}")
    return 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
