"""Runs the end-to-end tests. Usage: python tests/e2e/run.py <AtomPlayer.exe> <media dir> [-k filter] [--way engine-window] [--old exe] [--out folder]

The media folder comes from tests/make_media.py. Logs and failure pictures go to the output folder. A release passes twice: as the
player draws by itself, and with --way engine-window, the way out for PCs where the engine cannot draw into the player's own window.
Returns 1 if anything failed.
"""
import argparse
import importlib
import inspect
import re
import sys
import tempfile
import time
from pathlib import Path

sys.dont_write_bytecode = True
from support import Env, Skip  # noqa: E402

HERE = Path(__file__).resolve().parent
WAYS = ("engine-window", "solid")
RUNS_AGAIN = 3


def collect(env: Env, wanted: str):
    """(title, function) for every test. Modules in alphabetical order, which puts the arrow keys first."""
    for file in sorted(HERE.glob("test_*.py")):
        module = importlib.import_module(file.stem)
        group = file.stem.removeprefix("test_")
        tests = module.tests(env) if hasattr(module, "tests") else (
            (name, f) for name, f in vars(module).items()
            if inspect.isfunction(f) and f.__module__ == file.stem and list(inspect.signature(f).parameters) == ["env"])
        titles = ((f"{group}: {name if group == 'formats' else name.replace('_', ' ')}", f) for name, f in tests)
        yield from ((title, f) for title, f in titles if wanted.lower() in title.lower())


def run(test, env: Env) -> tuple[str, str]:
    """Returns the result word and the reason if it is not a pass."""
    try:
        test(env)
        return "pass", ""
    except Skip as reason:
        return "skip", str(reason)
    except Exception as error:      # a broken test must not stop the others
        return "FAIL", str(error) if isinstance(error, AssertionError) else f"{type(error).__name__}: {error}"


def run_undisturbed(test, title: str, env_for) -> tuple[str, str, Env]:
    """A test that failed while somebody was using the keyboard of this PC proves nothing, so it is run again."""
    disturbed = []
    while True:
        env = env_for(" ".join([title, *["again"] * len(disturbed)]))
        result, reason = run(test, env)
        key = env.last_player.foreign_modifier() if result == "FAIL" and env.last_player else None
        if not key or len(disturbed) == RUNS_AGAIN:
            break
        disturbed.append(str(key))
    if disturbed:
        env.note(f"run {len(disturbed) + 1}: before that somebody held a key on this PC ({', '.join(disturbed)})")
    return result, reason, env


def describe(failure: tuple[str, str, Env]) -> str:
    name, reason, env = failure
    lines = [f"\n{name}\n  {reason}\n  files: {env.work}"]
    if env.last_player:
        lines += [f"    {event}" for event in env.last_player.read_log()[-12:]]
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("exe", type=Path)
    parser.add_argument("media", type=Path)
    parser.add_argument("-k", metavar="TEXT", default="", help="only tests whose name contains TEXT")
    parser.add_argument("--way", choices=WAYS, help="how the player draws; default: as it chooses by itself")
    parser.add_argument("--old", type=Path, metavar="EXE", help="AtomPlayer.exe 1.0.0, for the test that its settings are kept")
    parser.add_argument("--out", type=Path, help="an empty folder; default: a new one in the temp folder")
    args = parser.parse_args()
    for program in filter(None, (args.exe, args.old)):
        if not program.exists():
            parser.error(f"no program {program}")
    if not (args.media / "media.json").exists():
        parser.error(f"no media.json in {args.media}: run tests/make_media.py first")
    if args.out and args.out.exists() and any(args.out.iterdir()):
        parser.error(f"{args.out} is not empty")
    out = args.out or Path(tempfile.mkdtemp(prefix="atom-e2e-"))

    def env_for(name: str) -> Env:
        return Env(args.exe.resolve(), args.media.resolve(), out.resolve() / re.sub(r"[^\w.-]+", "_", name),
                   way=(args.way,) if args.way else (), old=args.old and args.old.resolve())

    counts, failures = {"pass": 0, "FAIL": 0, "skip": 0}, []
    for title, test in collect(env_for(""), args.k):
        begin = time.perf_counter()
        result, reason, env = run_undisturbed(test, title, env_for)
        counts[result] += 1
        if result == "FAIL":
            failures.append((title, reason, env))
        remark = "; ".join([*env.notes, *([reason.splitlines()[0]] if reason else [])])
        print(f"{result}  {time.perf_counter() - begin:5.1f} s  {title:<64} {remark}", flush=True)

    print(*map(describe, failures), sep="\n")
    print(f"\n{counts['pass']} passed, {counts['FAIL']} failed, {counts['skip']} skipped{f' with {args.way}' if args.way else ''}. Files: {out}")
    return 1 if counts["FAIL"] or not counts["pass"] else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
