"""What Windows and the graphics card tell about a running program. For measure.py."""
import ctypes
import struct
import subprocess
import time
from ctypes import wintypes as w

import win32
from win32 import kernel32

THREAD_QUERY_LIMITED_INFORMATION = 0x0800
QUIET_CPU, QUIET_AFTER = 10, 60         # percent of the PC; seconds to wait for a quiet PC
HANDS_OFF_MS = 5000                     # so long nobody has touched mouse or keyboard

pdh = ctypes.WinDLL("pdh")
ntdll = ctypes.WinDLL("ntdll")
kernel32.OpenThread.restype = w.HANDLE
kernel32.GetThreadDescription.argtypes = [w.HANDLE, ctypes.POINTER(ctypes.c_void_p)]
kernel32.LocalFree.argtypes = [ctypes.c_void_p]
kernel32.GetProcessHandleCount.argtypes = [w.HANDLE, ctypes.POINTER(w.DWORD)]
kernel32.GetSystemTimes.argtypes = [ctypes.POINTER(w.FILETIME)] * 3
win32.user32.GetGuiResources.argtypes = [w.HANDLE, w.DWORD]
win32.user32.GetShellWindow.restype = w.HWND


def _processes():
    """Every process: its number, name, processor cycles and threads (number: how often it has been given the processor)."""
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
        cycles, = struct.unpack_from("<Q", buffer, at + 0x18)
        length, name = struct.unpack_from("<H6xQ", buffer, at + 0x38)
        found = (at + 0x100 + i * 0x50 for i in range(count))
        yield (struct.unpack_from("<Q", buffer, at + 0x50)[0], ctypes.wstring_at(name, length // 2) if name else "", cycles,
               {struct.unpack_from("<Q", buffer, thread + 48)[0]: struct.unpack_from("<I", buffer, thread + 64)[0] for thread in found})
        if not following:
            return
        at += following


def threads(pid: int) -> dict[int, int]:
    """Thread id: how often it has been given the processor."""
    for number, _, _, found in _processes():
        if number == pid:
            return found
    raise OSError(f"no process {pid}")


def desktop() -> tuple[int, int]:
    """Process number and used cycles of the program that puts all windows together on the screen. The blur of glass is its work."""
    return max(((number, cycles) for number, name, cycles, _ in _processes() if name.lower() == "dwm.exe"), key=lambda found: found[1])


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


def holdings(handle: int, pid: int) -> dict[str, float]:
    """What must not grow."""
    count = w.DWORD()
    kernel32.GetProcessHandleCount(handle, ctypes.byref(count))
    return {"memory": win32.private_bytes(handle) / 1e6, "card memory": GraphicsCard(pid).since_last()[2], "handles": count.value,
            "threads": len(threads(pid)), "objects": sum(win32.user32.GetGuiResources(handle, kind) for kind in (0, 1))}


def pc_load(seconds: float = 0.5) -> float:
    """Percent of the whole processor that all programs together use."""
    def times():
        idle, kernel, user = w.FILETIME(), w.FILETIME(), w.FILETIME()
        kernel32.GetSystemTimes(ctypes.byref(idle), ctypes.byref(kernel), ctypes.byref(user))
        return [t.dwHighDateTime << 32 | t.dwLowDateTime for t in (idle, kernel, user)]
    before = times()
    time.sleep(seconds)
    idle, kernel, user = (b - a for a, b in zip(before, times()))
    return 100 * (1 - idle / max(1, kernel + user))         # the time of the kernel includes the idle time


def decoder_load() -> float:
    """Percent of the video decoder that is in use, 0 where there is no NVIDIA card to ask."""
    try:
        answer = subprocess.run(["nvidia-smi", "--query-gpu=utilization.decoder", "--format=csv,noheader,nounits"], capture_output=True, text=True, timeout=10,
                                creationflags=subprocess.CREATE_NO_WINDOW)
        return max(float(line) for line in answer.stdout.split())
    except (OSError, ValueError, subprocess.TimeoutExpired):
        return 0


class LastInput(ctypes.Structure):
    _fields_ = [("size", w.UINT), ("ticks", w.DWORD)]


def last_input() -> int:
    """When somebody last touched the mouse or the keyboard, on the clock of GetTickCount. Posted messages do not count."""
    found = LastInput(ctypes.sizeof(LastInput))
    win32.user32.GetLastInputInfo(ctypes.byref(found))
    return found.ticks


def hands_off() -> bool:
    return (kernel32.GetTickCount() - last_input()) & 0xFFFFFFFF >= HANDS_OFF_MS


def wait_quiet_pc() -> bool:
    """Whether nobody is at the PC and nothing else uses the processor or the video decoder. Waits a while for that."""
    end = time.perf_counter() + QUIET_AFTER
    while not hands_off() or decoder_load() > 0 or pc_load() > QUIET_CPU:
        if time.perf_counter() > end:
            return False
        time.sleep(1)
    return True
