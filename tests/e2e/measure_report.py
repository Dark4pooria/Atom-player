"""Turns the runs that measure.py has written down into the tables of docs/performance.md."""
import json
import statistics
from dataclasses import dataclass
from pathlib import Path
from typing import Callable

OLD, NEW = "1.0.0", "2.0"


def slower(old: float) -> float:
    return old + max(5, old * 0.05)


def plus(more: float) -> Callable[[float], float]:
    return lambda old: old + more


@dataclass(frozen=True)
class Row:
    """limit: what the player must keep by itself. allowed: what 1.0.0's median makes of it. base: the state of 1.0.0 to compare with."""
    title: str
    part: str
    state: str
    measure: str
    unit: str = " ms"
    limit: float | None = None
    allowed: Callable[[float], float] | None = slower
    base: str = ""
    digits: int = 0
    total: bool = False         # all rounds together count, not the one in the middle


ROWS = (
    Row("Window on screen", "start", "empty", "window", limit=250, allowed=plus(10)),
    Row("First picture, 1080p", "start", "1080p", "picture"),
    Row("First picture, 4K60 HEVC 10-bit", "start", "4K60", "picture"),
    Row("Key to position, 1080p, paused", "skips", "1080p", "position", limit=50),
    Row("Key to position, 1080p, playing", "skips", "1080p playing", "position", limit=50),
    Row("Key to position, 4K60, paused", "skips", "4K60", "position", limit=50),
    Row("Key to position, 4K60, playing", "skips", "4K60 playing", "position", limit=50),
    Row("10 s skip, 1080p, paused, exact picture", "skips", "1080p", "exact", limit=350),
    Row("10 s skip, 1080p, playing, exact picture", "skips", "1080p playing", "exact", limit=350),
    Row("The same, first half of 31 in a row", "clock", "1080p", "exact", limit=350),
    Row("The same, second half", "clock", "1080p", "exact late", limit=350),
    Row("Without controls and sign, first half", "clock", "1080p, bare", "exact", base="1080p", allowed=None),
    Row("Without controls and sign, second half", "clock", "1080p, bare", "exact late", base="1080p", allowed=None),
    Row("10 s skip, 4K60, paused, nearby picture", "skips", "4K60", "first", limit=150),
    Row("10 s skip, 4K60, playing, nearby picture", "skips", "4K60 playing", "first", limit=150),
    Row("10 s skip, 4K60, paused, exact picture", "skips", "4K60", "exact", allowed=plus(15)),
    Row("10 s skip, 4K60, playing, exact picture", "skips", "4K60 playing", "exact", allowed=plus(15)),
    Row("Closing, empty", "start", "empty", "closed", limit=900),
    Row("Closing, 1080p playing", "start", "1080p", "closed", limit=900),
    Row("Closing, 4K60 playing", "start", "4K60", "closed", limit=900),
    Row("Empty window, one core", "load", "empty", "core", " %", 0.1, None, digits=2),
    Row("1080p paused, one core", "load", "1080p paused", "core", " %", 0.2, None, digits=2),
    Row("4K60 paused, one core", "load", "4K60 paused", "core", " %", 0.2, None, digits=2),
    Row("1080p playing, whole processor", "load", "1080p playing", "cpu", " %", 2, None, digits=2),
    Row("The same with the controls on show", "load", "1080p playing, controls", "cpu", " %", 2, None, "1080p playing", 2),
    Row("Memory, empty window", "load", "empty", "memory", " MB", allowed=plus(25)),
    Row("Memory, 1080p playing", "load", "1080p playing", "memory", " MB", allowed=plus(25)),
    Row("Memory, 1080p with the controls on show", "load", "1080p playing, controls", "memory", " MB", allowed=plus(25), base="1080p playing"),
    Row("Memory, 4K60 playing", "load", "4K60 playing", "memory", " MB", allowed=plus(25)),
    Row("Memory, 4K60 with the controls on show", "load", "4K60 playing, controls", "memory", " MB", allowed=plus(25), base="4K60 playing"),
    Row("4K60, full screen, a minute per round: pictures lost", "film", "4K60", "lost", "", allowed=plus(0), total=True),
    Row("Pictures late", "film", "4K60", "late", "", allowed=None, total=True),
    Row("The same with the controls on show: lost", "film", "4K60, controls", "lost", "", allowed=plus(0), total=True),
    Row("Pictures late", "film", "4K60, controls", "late", "", allowed=None, total=True),
)
LOAD = (("CPU of the PC", "cpu", "{:.2f} %"), ("GPU 3D", "3d", "{:.1f} %"), ("GPU decoder", "decoder", "{:.1f} %"), ("Memory", "memory", "{:.0f} MB"),
        ("GPU memory", "card memory", "{:.0f} MB"), ("Wake-ups per second", "wakes", "{:.0f}"), ("Threads", "threads", "{:.0f}"),
        ("Desktop: one core", "desktop core", "{:.1f} %"), ("Desktop: GPU 3D", "desktop 3d", "{:.1f} %"))
GROWTH = (("Memory", "memory", " MB"), ("GPU memory", "card memory", " MB"), ("Handles", "handles", ""), ("Threads", "threads", ""), ("GDI + USER objects", "objects", ""))


def read(file: Path) -> list[dict]:
    """The last try of every run. A line that a crash has cut off is left out."""
    runs = {}
    for line in file.read_text(encoding="utf-8").splitlines() if file.exists() else ():
        try:
            run = json.loads(line)
        except ValueError:
            continue
        runs[run["part"], run["state"], run["who"], run["round"], run["program"]] = run
    return [*runs.values()]


def samples(runs: list[dict], part: str, state: str, who: str, measure: str) -> list[float]:
    found = []
    for run in runs:
        if (run["part"], run["state"], run["who"]) == (part, state, who) and measure in run["values"]:
            value = run["values"][measure]
            found += value if isinstance(value, list) else [value]
    return found


def judged_value(row: Row, values: list[float]) -> float:
    return sum(values) if row.total else statistics.median(values)


def cell(row: Row, values: list[float]) -> str:
    if not values:
        return "-"
    value, worst = f"{judged_value(row, values):.{row.digits}f}", f"{max(values):.{row.digits}f}"
    return f"{value}{row.unit}" + (f", worst {worst}" if worst != value and not row.total else "")


def verdict(row: Row, old: list[float], new: list[float]) -> tuple[str, str]:
    """The highest median that is all right, and whether 2.0 keeps it."""
    bounds = [b for b in (row.limit, row.allowed(judged_value(row, old)) if old and row.allowed else None) if b is not None]
    if not bounds or not new:
        return "-", "-"
    return f"{min(bounds):.{row.digits}f}{row.unit}", "met" if judged_value(row, new) <= min(bounds) else "NOT MET"


def judged(runs: list[dict]) -> str:
    lines = [f"| | {OLD} | {NEW} | Allowed | |", "|---|---|---|---|---|"]
    for row in ROWS:
        old, new = samples(runs, row.part, row.base or row.state, OLD, row.measure), samples(runs, row.part, row.state, NEW, row.measure)
        if new:
            lines.append(f"| {row.title} | {cell(row, old)} | {cell(row, new)} | {' | '.join(verdict(row, old, new))} |")
    return "\n".join(lines) if len(lines) > 2 else ""


def states(runs: list[dict], part: str) -> list[tuple[str, str]]:
    return [*dict.fromkeys((run["state"], who) for run in runs if run["part"] == part for who in (OLD, NEW)
                           if any((r["part"], r["state"], r["who"]) == (part, run["state"], who) for r in runs))]


def load(runs: list[dict]) -> str:
    lines = ["| State | Version | " + " | ".join(title for title, _, _ in LOAD) + " |", "|---" * (len(LOAD) + 2) + "|"]
    for state, who in states(runs, "load"):
        values = (samples(runs, "load", state, who, measure) for _, measure, _ in LOAD)
        lines.append(f"| {state} | {who} | " + " | ".join(form.format(statistics.median(v)) for (_, _, form), v in zip(LOAD, values)) + " |")
    wakes = {f"- {run['state']}, {run['who']}": run["values"]["note"] for run in runs if run["part"] == "load"}
    return "\n".join([*lines, "", "Who wakes up (per second, last run):", "", *(f"{who}: {names}" for who, names in wakes.items())]) if wakes else ""


def growth(runs: list[dict]) -> str:
    lines = ["| | Version | " + " | ".join(title for title, _, _ in GROWTH) + " |", "|---" * (len(GROWTH) + 2) + "|"]
    for state, who in states(runs, "growth"):
        cells = []
        for _, measure, unit in GROWTH:
            before, after = (samples(runs, "growth", state, who, f"{measure} {when}")[-1] for when in ("before", "after"))
            cells.append(f"{before:.0f} to {after:.0f}{unit}")
        lines.append(f"| {'200 file changes' if state == 'files' else '1000 skips'} | {who} | " + " | ".join(cells) + " |")
    return "\n".join(lines) if len(lines) > 2 else ""


def film(runs: list[dict]) -> str:
    lines = []
    for run in runs:
        if run["part"] == "film":
            v = run["values"]
            lines.append(f"- {run['state']}, {run['who']}, round {run['round']}: {v['frames']} pictures, {v['lost']} lost, {v['late']} late, "
                         f"longest {v['longest']:.1f} ms, {v['unreadable']} unreadable")
    return "\n".join(["Every film run:", "", *lines]) if lines else ""


def tables(runs: list[dict]) -> str:
    busy = [f"{run['part']} {run['state']}, {run['who']}, round {run['round']}" for run in runs if not run["quiet"]]
    warning = f"THE PC WAS NOT QUIET in {len(busy)} of {len(runs)} runs, call the script again with the same file: " + "; ".join(busy) if busy else ""
    return "\n\n".join(filter(None, (warning, judged(runs), load(runs), growth(runs), film(runs)))) + "\n"
