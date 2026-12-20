"""Measures how fast and how light the player is. Usage: python tests/e2e/measure.py <AtomPlayer.exe> <media dir> [part ...]

Parts: start, skips, load, growth; without any, all of them. Prints the tables of docs/performance.md: medians of three runs.
Other programs that use the processor or the graphics card spoil the numbers. Nothing is judged here; the tests do that.
"""
import argparse
import ctypes
import statistics
import struct
import sys
import tempfile
import time
from collections import Counter
from ctypes import wintypes as w
from pathlib import Path

sys.dont_write_bytecode = True
import win32  # noqa: E402
from harness import Player  # noqa: E402
from support import FPS, Env  # noqa: E402
from test_arrow_keys import CLIP, UHD, timed_jumps  # noqa: E402
from win32 import VK_LEFT, VK_RIGHT, VK_SPACE, kernel32  # noqa: E402

RUNS = 3
SOUND = "audio/flac.flac"
THREAD_QUERY_LIMITED_INFORMATION = 0x0800

pdh = ctypes.WinDLL("pdh")
ntdll = ctypes.WinDLL("ntdll")
kernel32.OpenThread.restype = w.HANDLE
kernel32.GetThreadDescription.argtypes = [w.HANDLE, ctypes.POINTER(ctypes.c_void_p)]
kernel32.LocalFree.argtypes = [ctypes.c_void_p]
kernel32.GetProcessHandleCount.argtypes = [w.HANDLE, ctypes.POINTER(w.DWORD)]
win32.user32.GetGuiResources.argtypes = [w.HANDLE, w.DWORD]


def median(values) -> float:
    return statistics.median(values)


# ---------------------------------------------------------------------------------------------------- processes

def threads(pid: int) -> dict[int, int]:
    """Thread id: how often it has been given the processor."""
    size = 1 << 20
    while True:
        buffer = ctypes.create_string_buffer(size)
        status = ntdll.NtQuerySystemInformation(5, buffer, size, None) & 0xFFFFFFFF
        if status == 0:
            break
        if status != 0xC0000004:        # STATUS_INFO_LENGTH_MISMATCH
            raise OSError(f"NtQuerySystemInformation: {status:#x}")
        size *= 2
    at = 0
    while True:
        following, count = struct.unpack_from("<II", buffer, at)
        if struct.unpack_from("<Q", buffer, at + 0x50)[0] == pid:
            found = (at + 0x100 + i * 0x50 for i in range(count))
            return {struct.unpack_from("<Q", buffer, thread + 48)[0]: struct.unpack_from("<I", buffer, thread + 64)[0] for thread in found}
        if not following:
            raise OSError(f"no process {pid}")
        at += following


def thread_name(thread: int) -> str:
    handle = kernel32.OpenThread(THREAD_QUERY_LIMITED_INFORMATION, False, thread)
    text = ctypes.c_void_p()
    if not handle or kernel32.GetThreadDescription(handle, ctypes.byref(text)) < 0:
        return "?"
    name = ctypes.wstring_at(text) if text else ""
    kernel32.LocalFree(text)
    kernel32.CloseHandle(handle)
    return name or "unnamed"


class CounterValue(ctypes.Structure):
    _fields_ = [("name", w.LPWSTR), ("status", w.DWORD), ("value", ctypes.c_double)]


class GraphicsCard:
    """What one process uses of it, from the counters that Task Manager shows."""

    def __init__(self, pid: int):
        self.query = w.HANDLE()
        pdh.PdhOpenQueryW(None, None, ctypes.byref(self.query))
        self.engines, self.memory = (self._add(path.format(pid)) for path in
                                     (r"\GPU Engine(pid_{}_*)\Utilization Percentage", r"\GPU Process Memory(pid_{}_*)\Dedicated Usage"))
        self.collect()

    def _add(self, path: str) -> w.HANDLE:
        counter = w.HANDLE()
        pdh.PdhAddEnglishCounterW(self.query, path, None, ctypes.byref(counter))
        return counter

    def collect(self) -> None:
        pdh.PdhCollectQueryData(self.query)

    @staticmethod
    def _values(counter: w.HANDLE) -> list[tuple[str, float]]:
        size, count = w.DWORD(), w.DWORD()
        pdh.PdhGetFormattedCounterArrayW(counter, 0x200, ctypes.byref(size), ctypes.byref(count), None)
        if not size.value:
            return []
        buffer = ctypes.create_string_buffer(size.value)
        if pdh.PdhGetFormattedCounterArrayW(counter, 0x200, ctypes.byref(size), ctypes.byref(count), buffer):
            return []
        return [(v.name, v.value) for v in (CounterValue * count.value).from_buffer(buffer)]

    def since_last(self) -> tuple[float, float, float]:
        """Percent of 3D, percent of the video decoder, megabytes."""
        self.collect()
        engines = self._values(self.engines)
        return (*(sum(value for name, value in engines if name.endswith(kind)) for kind in ("engtype_3D", "engtype_VideoDecode")),
                sum(value for _, value in self._values(self.memory)) / 1e6)


# ---------------------------------------------------------------------------------------------------- parts

def start(env: Env) -> None:
    print("\n| Start | ms |\n|---|---|")
    window, picture = [], []
    for _ in range(RUNS):
        with env.player() as player:
            window.append(player.wait("window-shown", since=0).ms)
    print(f"| Window on screen | {median(window):.0f} |")
    for title, clip in (("1080p", CLIP), ("4K60 HEVC 10-bit", UHD)):
        picture.clear()
        for _ in range(RUNS):
            with env.playing(clip) as player:
                picture.append(player.wait("restart", since=0).ms)
        print(f"| First picture, {title} | {median(picture):.0f} |", flush=True)


def skips(env: Env) -> None:
    print("\n| 10 s skip | key to position | key to any new picture | key to the exact picture |\n|---|---|---|---|")
    for title, clip, fps in (("1080p", CLIP, FPS), ("4K60 HEVC 10-bit", UHD, 60)):
        shown, first, exact = [], [], []
        for _ in range(RUNS):
            with env.paused(clip) as (player, frame):
                pictures = timed_jumps(player, frame, fps)
                first += pictures[0]
                exact += pictures[1]
            with env.paused(clip) as (player, _):
                shown += [time_to_position(player) for _ in range(8)]
        print(f"| {title} |" + "|".join(f" {median(times):.0f} ms, worst {max(times):.0f} " for times in (shown, first, exact)) + "|", flush=True)


def time_to_position(player: Player) -> float:
    before, begin = player.control_bar(), time.perf_counter()
    player.press(VK_RIGHT)
    win32.wait_until(lambda: player.control_bar().data != before.data, 1, interval=0)
    taken = (time.perf_counter() - begin) * 1000
    time.sleep(0.4)
    return taken


def load(env: Env) -> None:
    print("\n| State | CPU of the PC | GPU 3D | GPU decoder | Memory | GPU memory | Wake-ups per second | Threads |\n" + "|---" * 8 + "|")
    who = {}
    for title, clip, paused in (("Empty window", None, False), ("1080p paused", CLIP, True), ("1080p playing", CLIP, False), ("4K60 HEVC 10-bit paused", UHD, True),
                                ("4K60 HEVC 10-bit playing", UHD, False), ("Sound only", SOUND, False)):
        rows = []
        for _ in range(RUNS):
            with env.player(*([clip] if clip else [])) as player:
                if clip:
                    player.wait("restart", timeout=15, since=0)
                if paused:
                    player.press(VK_SPACE)
                time.sleep(4)
                row, who[title] = one_load(player)
                rows.append(row)
        values = [median(column) for column in zip(*rows)]
        print("| {} | {:.2f} % | {:.1f} % | {:.1f} % | {:.0f} MB | {:.0f} MB | {:.0f} | {:.0f} |".format(title, *values), flush=True)
    print("\nWho wakes up (per second, last run):")
    for title, names in who.items():
        print(f"- {title}: " + ", ".join(f"{name} {rate:.1f}" for name, rate in names if rate >= 0.1))


def one_load(player: Player, seconds: float = 6) -> tuple[tuple, list[tuple[str, float]]]:
    card, before, begin = GraphicsCard(player.process.pid), threads(player.process.pid), time.perf_counter()
    usage = player.usage(seconds)
    after, passed = threads(player.process.pid), time.perf_counter() - begin
    wakes = {thread: (count - before.get(thread, 0)) / passed for thread, count in after.items()}
    by_name = Counter()
    for thread, rate in wakes.items():
        by_name[thread_name(thread)] += rate
    three_d, decoder, card_mb = card.since_last()
    return (usage.cpu_percent, three_d, decoder, usage.private_mb, card_mb, sum(wakes.values()), len(after)), by_name.most_common(8)


def growth(env: Env) -> None:
    print("\n| | Memory | GPU memory | Handles | Threads | GDI + USER objects |\n" + "|---" * 6 + "|")
    files = ["h264_aac.mp4", "hevc-10bit_eac3.mkv", "audio/mp3 with cover.mp3", "odd/chapters and many tracks.mkv", "h264_ac3.ts"]
    with env.playing(*files) as player:
        player.press("R")
        player.wait("repeat", mode="one")
        player.press("R")
        player.wait("repeat", mode="all")
        change_files(player, 25)
        print_holdings(player, "After 25 file changes")
        change_files(player, 200)
        print_holdings(player, "200 file changes later")
    with env.paused(CLIP) as (player, _):
        skip_around(player, 50)
        print_holdings(player, "After 50 skips")
        skip_around(player, 1000)
        print_holdings(player, "1000 skips later")


def change_files(player: Player, times: int) -> None:
    for _ in range(times):
        player.press("N")
        player.wait("restart", timeout=10)


def skip_around(player: Player, times: int) -> None:
    for i in range(times):
        player.press(VK_RIGHT if i // 10 % 2 == 0 else VK_LEFT)
        time.sleep(0.05)
    player.wait_quiet("restart")


def print_holdings(player: Player, title: str) -> None:
    time.sleep(2)
    handle, count = int(player.process._handle), w.DWORD()
    kernel32.GetProcessHandleCount(handle, ctypes.byref(count))
    objects = sum(win32.user32.GetGuiResources(handle, kind) for kind in (0, 1))
    print(f"| {title} | {win32.private_bytes(handle) / 1e6:.0f} MB | {GraphicsCard(player.process.pid).since_last()[2]:.0f} MB | {count.value} | "
          f"{len(threads(player.process.pid))} | {objects} |", flush=True)


PARTS = {"start": start, "skips": skips, "load": load, "growth": growth}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("exe", type=Path)
    parser.add_argument("media", type=Path)
    parser.add_argument("parts", nargs="*", metavar="part")
    args = parser.parse_args()
    if unknown := set(args.parts) - set(PARTS):
        parser.error(f"no such part: {', '.join(unknown)}")
    with tempfile.TemporaryDirectory(prefix="atom-measure-") as work:
        env = Env(args.exe.resolve(), args.media.resolve(), Path(work))
        for part in args.parts or PARTS:
            PARTS[part](env)


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    main()
