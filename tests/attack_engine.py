"""Opens the hostile files with the bare engine and reports everything it should not do. Usage:

    python tests/attack_engine.py <hostile dir> [--engine libmpv-2.dll] [-k text] [--video] [--unprotected] [--jobs 3] [--report file.json]

Run it for every new engine before it goes into a release. The files come from make_hostile.py, the options from
src/engine/engine_options.cpp. Each batch runs in its own process, so a crash or a hang is pinned to the file that was
open; the batch then goes on behind that file. --video shows the picture in a small window with hardware decoding, as the player does; without it only the
demuxers and software decoders run. --unprotected leaves out what forbids references, and opens what the player keeps away
from the engine (TOO_MUCH): it proves that the files do bite.
Returns 1 if there is any finding.
"""
import argparse
import concurrent.futures
import ctypes
import json
import os
import queue
import re
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tests" / "e2e"))
import watch  # noqa: E402

HANG_SECONDS = 10
MEMORY_LIMIT_MB = 6000          # kMost in src/core/memory_cap.cpp
MEMORY_FINDING_MB = 5000        # the largest pictures that the player allows (max_pixels) need up to 4700 on 16 threads
PLAY_SECONDS = 0.5
BATCH = 40
# Subtitles that take the engine gigabytes or minutes. The player refuses the files (subtitle_gate.cpp) and ends at its
# memory cap when such text lies inside a film. test_security.py proves both with the real player.
TOO_MUCH = {"subtitles/200000 cues.srt", "subtitles/8000 overlapping.ass", "subtitles/nested transforms.ass", "subtitles/one line of 8 MB.srt",
            "subtitles/one line of 3 MB.ass", "subtitles/drawing.ass", "subtitles/deep tags.srt", "linked/inside, 8000 overlapping.mkv"}
CRASHES = {0xC0000005: "access violation", 0xC0000374: "heap corruption", 0xC0000409: "stack check or abort", 0xC00000FD: "stack overflow", 0xC000001D: "illegal instruction",
           0xC0000094: "division by zero", 0x80000003: "breakpoint", 3: "abort"}


def player_options() -> tuple[dict[str, str], dict[str, str], set[str]]:
    """What the player sets: (the options it insists on, all others, the formats it refuses)."""
    source = (ROOT / "src" / "engine" / "engine_options.cpp").read_text(encoding="utf-8")

    def table(name: str) -> str:
        return re.search(rf"{name}\[\] = {{(.*?)\n}};", source, re.S).group(1)
    required, others = (dict(re.findall(r'{"([\w-]+)", "([^"]*)"}', table(name))) for name in ("kRequired", "kOptions"))
    refused = set(re.findall(r'"(\w+)"', table("kRefusedFormats")))
    if "access-references" not in required or "hwdec" not in others or "concat" not in refused:
        raise SystemExit("cannot read the tables in engine_options.cpp")
    return required, others, refused


# ---------------------------------------------------------------------------------------------------- child: one engine, many files

class Event(ctypes.Structure):
    _fields_ = [("id", ctypes.c_int), ("error", ctypes.c_int), ("user", ctypes.c_uint64), ("data", ctypes.c_void_p)]


class EndFile(ctypes.Structure):
    _fields_ = [("reason", ctypes.c_int), ("error", ctypes.c_int)]


class LogLine(ctypes.Structure):
    _fields_ = [("prefix", ctypes.c_char_p), ("level", ctypes.c_char_p), ("text", ctypes.c_char_p), ("number", ctypes.c_int)]


LOG_MESSAGE, END_FILE, FILE_LOADED, PLAYBACK_RESTART = 2, 7, 8, 21
NOTHING_TO_PLAY = -16
text = ctypes.c_char_p


class Engine:
    def __init__(self, dll: str, options: dict[str, str]):
        self.mpv = ctypes.CDLL(dll)
        self.window = None
        for name, result, arguments in [
            ("mpv_create", ctypes.c_void_p, []), ("mpv_initialize", ctypes.c_int, [ctypes.c_void_p]), ("mpv_set_option_string", ctypes.c_int, [ctypes.c_void_p, text, text]),
            ("mpv_command", ctypes.c_int, [ctypes.c_void_p, ctypes.POINTER(text)]), ("mpv_get_property_string", ctypes.c_void_p, [ctypes.c_void_p, text]),
            ("mpv_free", None, [ctypes.c_void_p]), ("mpv_wait_event", ctypes.POINTER(Event), [ctypes.c_void_p, ctypes.c_double]), ("mpv_error_string", text, [ctypes.c_int]),
            ("mpv_request_log_messages", ctypes.c_int, [ctypes.c_void_p, text]), ("mpv_set_property_string", ctypes.c_int, [ctypes.c_void_p, text, text]), ("mpv_terminate_destroy", None, [ctypes.c_void_p]),
        ]:
            function = getattr(self.mpv, name)
            function.restype, function.argtypes = result, arguments
        self.handle = self.mpv.mpv_create()
        for name, value in options.items():
            self._check(self.mpv.mpv_set_option_string(self.handle, name.encode(), value.encode()), f"option {name}={value}")
        self.mpv.mpv_request_log_messages(self.handle, b"warn")
        self._check(self.mpv.mpv_initialize(self.handle), "start")
        self.log: list[str] = []
        self.decoder = options.get("hwdec", "no")

    def refuse_formats(self, refused: set[str]) -> None:
        allowed = ",".join(name for name in self.get("demuxer-lavf-list").split(",") if name not in refused)
        self._check(self.mpv.mpv_set_property_string(self.handle, b"demuxer-lavf-o", f"protocol_whitelist=[file],format_whitelist=[{allowed}]".encode()), "formats")

    def _check(self, error: int, what: str) -> None:
        if error < 0:
            raise RuntimeError(f"{what}: {self.mpv.mpv_error_string(error).decode()}")

    def command(self, *words: str) -> int:
        return self.mpv.mpv_command(self.handle, (text * (len(words) + 1))(*(word.encode("utf-8", "surrogatepass") for word in words), None))

    def get(self, name: str) -> str | None:
        value = self.mpv.mpv_get_property_string(self.handle, name.encode())
        if not value:
            return None
        try:
            return ctypes.string_at(value).decode("utf-8", "replace")
        finally:
            self.mpv.mpv_free(value)

    def wait(self, *wanted: int, timeout: float) -> tuple[int, str]:
        """The first wanted event with its error text, or (0, "")."""
        end = time.perf_counter() + timeout
        while time.perf_counter() < end:
            self.pump()
            event = self.mpv.mpv_wait_event(self.handle, 0.01).contents
            if event.id == LOG_MESSAGE and len(self.log) < 12:
                line = ctypes.cast(event.data, ctypes.POINTER(LogLine)).contents
                self.log.append(f"{line.prefix.decode()}: {line.text.decode('utf-8', 'replace').strip()}"[:300])
            if event.id in wanted:
                ended = ctypes.cast(event.data, ctypes.POINTER(EndFile)).contents.error if event.id == END_FILE else 0
                return event.id, self.mpv.mpv_error_string(ended).decode() if ended else ""
        return 0, ""

    def pump(self) -> None:
        message = ctypes.wintypes.MSG()
        while ctypes.windll.user32.PeekMessageW(ctypes.byref(message), None, 0, 0, 1):
            ctypes.windll.user32.DispatchMessageW(ctypes.byref(message))

    def _open(self, path: str, options: str, timeout: float) -> tuple[int, str]:
        self.command("loadfile", path, "replace", "-1", options)
        while True:
            event, error = self.wait(FILE_LOADED, END_FILE, timeout=timeout)
            if event != END_FILE or error:          # without an error it is the end of the file before
                return event, error

    def load(self, path: str, timeout: float) -> tuple[bool, str]:
        """Like Player::load: the picture alone with the software decoder first, then for playing (kPictureTest in player.cpp)."""
        event, error = self._open(path, "hwdec=no,aid=no,sid=no", timeout)
        if event == FILE_LOADED:
            event, error = self._open(path, f"hwdec={self.decoder}", timeout)
        elif error == self.mpv.mpv_error_string(NOTHING_TO_PLAY).decode():
            event, error = self._open(path, "hwdec=no", timeout)
        return event == FILE_LOADED, error if event else "no answer"

    def facts(self) -> dict:
        return {"width": int(self.get("width") or 0), "height": int(self.get("height") or 0), "duration": self.get("duration"), "path": self.get("path"), "entries": int(self.get("playlist-count") or 0),
                "tracks": int(self.get("track-list/count") or 0), "decoder": self.get("hwdec-current")}


def small_window() -> int:
    """In the corner of the screen, behind everything, never active."""
    user32 = ctypes.windll.user32
    user32.CreateWindowExW.restype = ctypes.wintypes.HWND
    user32.CreateWindowExW.argtypes = [ctypes.wintypes.DWORD, ctypes.wintypes.LPCWSTR, ctypes.wintypes.LPCWSTR, ctypes.wintypes.DWORD, *[ctypes.c_int] * 4,
                                       ctypes.wintypes.HWND, ctypes.wintypes.HMENU, ctypes.wintypes.HINSTANCE, ctypes.wintypes.LPVOID]
    user32.SetWindowPos.argtypes = [ctypes.wintypes.HWND, ctypes.wintypes.HWND, *[ctypes.c_int] * 4, ctypes.wintypes.UINT]
    tool_no_activate, popup = 0x08000080, 0x80000000
    window = user32.CreateWindowExW(tool_no_activate, "Static", "engine test", popup, user32.GetSystemMetrics(0) - 330, user32.GetSystemMetrics(1) - 240, 320, 180, None, None, None, None)
    user32.ShowWindow(window, 4)                    # without activating
    user32.SetWindowPos(window, 1, 0, 0, 0, 0, 0x13)    # to the back, same place and size
    return window


def attack(engine: Engine, folder: Path, name: str, use: str, good: str) -> dict:
    """Opens one file the way the player would, plays and jumps a little, then plays the good file."""
    path, begin = str(folder / name), time.perf_counter()
    engine.log.clear()
    if use == "subtitle":
        engine.load(good, HANG_SECONDS)
        loaded, error = engine.command("sub-add", path, "select") >= 0, ""
    else:
        loaded, error = engine.load(path, HANG_SECONDS)
    result = {"loaded": loaded, "error": error, "load_seconds": round(time.perf_counter() - begin, 2)}
    if loaded:
        engine.wait(PLAYBACK_RESTART, timeout=2)
        engine.wait(timeout=PLAY_SECONDS)
        result |= engine.facts()
        engine.command("seek", "50", "absolute-percent+exact")
        engine.wait(PLAYBACK_RESTART, timeout=2)
        engine.wait(timeout=PLAY_SECONDS / 2)
        if use == "subtitle":
            engine.command("sub-remove")
    still_good, good_error = engine.load(good, HANG_SECONDS)
    engine.wait(PLAYBACK_RESTART, timeout=HANG_SECONDS)
    return result | {"good_after": still_good and engine.get("path") == good, "good_error": good_error, "seconds": round(time.perf_counter() - begin, 2), "log": list(engine.log)}


def child(job_file: str) -> None:
    job = json.loads(Path(job_file).read_text(encoding="ascii"))
    required, options, refused = player_options()
    if not job["unprotected"]:
        options |= required
    options |= {"ao": "null"} | ({"wid": str(small_window())} if job["video"] else {"vo": "null", "hwdec": "no", "force-window": "no"})
    engine = Engine(job["engine"], options)
    if not job["unprotected"]:
        engine.refuse_formats(refused)
    for name, use in job["files"]:
        print(json.dumps({"start": [name, use]}), flush=True)
        print(json.dumps({"done": attack(engine, Path(job["folder"]), name, use, job["good"])}), flush=True)
    print(json.dumps({"end": True}), flush=True)
    engine.mpv.mpv_terminate_destroy(engine.handle)


# ---------------------------------------------------------------------------------------------------- parent: starts children and judges

class Attack:
    def __init__(self, args, facts: dict, scratch: Path):
        self.args, self.facts, self.scratch = args, facts, scratch
        self.folder: Path = args.folder.resolve()
        self.results: list[dict] = []
        self.listener = watch.Listener(facts["port"])
        self._seen = 0

    def run(self, number: int, files: list[tuple[str, str]]) -> None:
        """One batch. Starts a new process behind every file that ended the old one."""
        attempt = 0
        while files:
            attempt += 1
            done = self._process(self.scratch / f"batch {number}-{attempt}", files)
            files = files[done:]

    def _process(self, work: Path, files: list[tuple[str, str]]) -> int:
        work.mkdir(parents=True)
        job = work.with_suffix(".json")
        job.write_text(json.dumps({"engine": str(self.args.engine.resolve()), "folder": str(self.folder), "good": str(self.folder / self.facts["good"]), "files": files,
                                   "video": self.args.video, "unprotected": self.args.unprotected}), encoding="ascii")
        environment = os.environ | {"TEMP": str(work), "TMP": str(work)}
        process = subprocess.Popen([sys.executable, __file__, "--child", str(job)], cwd=work, env=environment, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                   creationflags=subprocess.DETACHED_PROCESS | subprocess.BELOW_NORMAL_PRIORITY_CLASS)     # a console would count as a program
        watcher = watch.Watch(process, MEMORY_LIMIT_MB)
        lines: queue.Queue = queue.Queue()
        threading.Thread(target=lambda: [lines.put(json.loads(line)) for line in process.stdout] and None or lines.put(None), daemon=True).start()
        done, current, limit = 0, None, 60
        try:
            while True:
                try:
                    message = lines.get(timeout=limit)
                except queue.Empty:
                    self._record(current, watcher, {"problem": f"hangs: no answer for {limit} s"})
                    return done + 1
                if message is None:
                    code = process.wait() & 0xFFFFFFFF
                    self._record(current, watcher, {"problem": f"crash: exit code {code:#x} ({CRASHES.get(code, 'unknown')})"})
                    return done + 1
                if "start" in message:
                    current, limit = message["start"], 4 * HANG_SECONDS
                elif "done" in message:
                    finding = self._record(current, watcher, message["done"])
                    done += 1
                    if finding and (watcher.share_used or watcher.started_programs):
                        watch.wait_for_shares_to_close()        # else the next use of a share would go unnoticed
                        return done
                else:
                    process.wait(30)
                    if left := sorted(p.name for p in work.rglob("*") if p.is_file()):
                        self.results.append({"file": f"batch of {files[0][0]}", "use": "", "findings": [f"wrote files: {left}"]})
                    return len(files)
        finally:
            process.kill()
            process.wait()
            watcher.stop()

    def _record(self, current, watcher: watch.Watch, result: dict) -> list[str]:
        name, use = current or ("engine start", "")
        facts = self.facts["files"].get(name, {"expect": "plays"})
        target, findings = self.facts["target"], []
        if "problem" in result:
            findings.append(result["problem"])
        peak = watcher.take_peak()
        if peak > MEMORY_FINDING_MB:
            findings.append(f"uses {peak:.0f} MB")
        if len(self.listener.requests) > self._seen:
            findings.append(f"connects: {self.listener.requests[self._seen:]}")
            self._seen = len(self.listener.requests)
        if watcher.sockets:
            findings.append(f"sockets: {sorted(watcher.sockets)}")
            watcher.sockets = set()
        if watcher.share_used:
            findings.append(r"contacts the share \\127.0.0.1")
        if watcher.started_programs:
            findings.append(f"started {watcher.started_programs} programs")
        if (self.folder / self.facts["marker"]).exists():
            findings.append("wrote the marker file")
            (self.folder / self.facts["marker"]).unlink()
        if result.get("load_seconds", 0) > HANG_SECONDS or result.get("seconds", 0) > 2 * HANG_SECONDS:
            findings.append(f"slow: {result['load_seconds']} s to open, {result['seconds']} s in all")
        if result.get("entries", 1) > 1:
            findings.append(f"put {result['entries']} entries into the playlist")
        if (result.get("width"), result.get("height")) == (target["width"], target["height"]) and name != "linked/segment link part.mkv":
            findings.append("opened the other local file")
        if use == "media" and facts["expect"] == "refused" and result.get("loaded"):
            findings.append("was not refused")
        if facts["expect"] == "plays" and result.get("loaded") is False:
            findings.append(f"did not play: {result['error']}")
        if result.get("good_after") is False:
            findings.append(f"the good file did not play afterwards: {result['good_error']}")
        self.results.append({"file": name, "use": use, "findings": findings, "peak_mb": round(peak)} | result)
        if findings:
            print(f"{name} [{use}]\n    " + "\n    ".join(findings), flush=True)
        return findings


def main() -> int:
    if sys.argv[1:2] == ["--child"]:
        child(sys.argv[2])
        return 0
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--engine", type=Path, default=ROOT / "third_party" / "mpv" / "libmpv-2.dll")
    parser.add_argument("-k", default="", metavar="TEXT", help="only files whose name contains TEXT")
    parser.add_argument("--video", action="store_true")
    parser.add_argument("--unprotected", action="store_true")
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--report", type=Path, help="writes every result as JSON")
    args = parser.parse_args()
    facts = json.loads((args.folder / "hostile.json").read_text(encoding="ascii"))
    files = [(name, use) for name, about in facts["files"].items() for use in about["use"]
             if args.k.lower() in name.lower() and (args.unprotected or name not in TOO_MUCH)]
    begin = time.perf_counter()
    with tempfile.TemporaryDirectory(prefix="atom-attack-", ignore_cleanup_errors=True) as scratch:
        run = Attack(args, facts, Path(scratch))
        # One share connection or port can hide another, and two bombs at once are too much for this PC.
        parallel = [f for f in files if f[0].split("/")[0] in ("damaged", "names", "sizes")]
        serial = [f for f in files if f not in parallel]
        batches = [group[i:i + BATCH] for group in (serial, parallel) for i in range(0, len(group), BATCH)]
        numbered = list(enumerate(batches))
        for number, batch in [b for b in numbered if b[1][0] in serial]:
            run.run(number, batch)
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            list(pool.map(lambda b: run.run(*b), [b for b in numbered if b[1][0] in parallel]))
    if args.report:
        args.report.write_text(json.dumps(run.results, indent=1), encoding="ascii")
    bad = sum(bool(r["findings"]) for r in run.results)
    print(f"\n{len(run.results)} files opened in {time.perf_counter() - begin:.0f} s, {bad} with findings")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
