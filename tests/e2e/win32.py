"""The few Windows functions the harness needs, through ctypes. Coordinates are physical pixels."""
import ctypes
import functools
import time
from contextlib import contextmanager
from ctypes import wintypes as w

from image import Image

user32 = ctypes.WinDLL("user32", use_last_error=True)
gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
psapi = ctypes.WinDLL("psapi", use_last_error=True)

WM_NULL, WM_CLOSE, WM_DROPFILES = 0x0000, 0x0010, 0x0233
WM_KEYDOWN, WM_KEYUP, WM_SYSKEYDOWN, WM_SYSKEYUP = 0x0100, 0x0101, 0x0104, 0x0105
WM_MOUSEMOVE, WM_MOUSEWHEEL = 0x0200, 0x020A
BUTTON_MESSAGES = {"left": (0x0201, 0x0202, 0x0203, 1), "right": (0x0204, 0x0205, 0x0206, 2)}   # down, up, double click, held flag

VK_RETURN, VK_SHIFT, VK_CONTROL, VK_MENU, VK_ESCAPE, VK_SPACE = 0x0D, 0x10, 0x11, 0x12, 0x1B, 0x20
VK_LEFT, VK_UP, VK_RIGHT, VK_DOWN, VK_F11 = 0x25, 0x26, 0x27, 0x28, 0x7A
EXTENDED_KEYS = {VK_LEFT, VK_UP, VK_RIGHT, VK_DOWN, 0x21, 0x22, 0x23, 0x24, 0x2D, 0x2E}

SWP_NOACTIVATE, SWP_ASYNCWINDOWPOS, HWND_BOTTOM, HWND_TOPMOST = 0x0010, 0x4000, 1, -1
PW_RENDERFULLCONTENT = 2
SRCCOPY = 0x00CC0020
CWP_SKIPINVISIBLE, CWP_SKIPDISABLED, CWP_SKIPTRANSPARENT = 1, 2, 4
MONITOR_DEFAULTTONEAREST = 2
SMTO_ABORTIFHUNG = 2


class BitmapInfo(ctypes.Structure):
    _fields_ = [("size", w.DWORD), ("width", w.LONG), ("height", w.LONG), ("planes", w.WORD), ("bits", w.WORD), ("compression", w.DWORD),
                ("image_size", w.DWORD), ("x_per_meter", w.LONG), ("y_per_meter", w.LONG), ("used", w.DWORD), ("important", w.DWORD)]


class MemoryCounters(ctypes.Structure):
    _fields_ = [("cb", w.DWORD), ("page_faults", w.DWORD)] + [(name, ctypes.c_size_t) for name in (
        "peak_working_set", "working_set", "peak_paged_pool", "paged_pool", "peak_nonpaged_pool", "nonpaged_pool", "pagefile", "peak_pagefile", "private")]


class MonitorInfo(ctypes.Structure):
    _fields_ = [("cb", w.DWORD), ("monitor", w.RECT), ("work", w.RECT), ("flags", w.DWORD)]


class JobLimits(ctypes.Structure):
    _fields_ = [("process_time", ctypes.c_int64), ("job_time", ctypes.c_int64), ("flags", w.DWORD), ("min_set", ctypes.c_size_t), ("max_set", ctypes.c_size_t),
                ("active", w.DWORD), ("affinity", ctypes.c_size_t), ("priority", w.DWORD), ("scheduling", w.DWORD), ("io", ctypes.c_uint64 * 6),
                ("memory", ctypes.c_size_t * 4)]


def _declare(library, name, result, *arguments):
    function = getattr(library, name)
    function.restype, function.argtypes = result, arguments


EnumProc = ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
MonitorProc = ctypes.WINFUNCTYPE(w.BOOL, w.HMONITOR, w.HDC, ctypes.POINTER(w.RECT), w.LPARAM)
for declaration in [
    (user32, "EnumWindows", w.BOOL, EnumProc, w.LPARAM), (user32, "EnumChildWindows", w.BOOL, w.HWND, EnumProc, w.LPARAM),
    (user32, "GetWindowThreadProcessId", w.DWORD, w.HWND, ctypes.POINTER(w.DWORD)), (user32, "IsWindowVisible", w.BOOL, w.HWND),
    (user32, "IsWindow", w.BOOL, w.HWND), (user32, "GetClassNameW", ctypes.c_int, w.HWND, w.LPWSTR, ctypes.c_int),
    (user32, "GetWindowTextW", ctypes.c_int, w.HWND, w.LPWSTR, ctypes.c_int), (user32, "GetPropW", w.HANDLE, w.HWND, w.LPCWSTR),
    (user32, "GetWindowRect", w.BOOL, w.HWND, ctypes.POINTER(w.RECT)), (user32, "GetClientRect", w.BOOL, w.HWND, ctypes.POINTER(w.RECT)),
    (user32, "ClientToScreen", w.BOOL, w.HWND, ctypes.POINTER(w.POINT)), (user32, "GetDpiForWindow", w.UINT, w.HWND),
    (user32, "ChildWindowFromPointEx", w.HWND, w.HWND, w.POINT, w.UINT),
    (user32, "SendMessageTimeoutW", ctypes.c_ssize_t, w.HWND, w.UINT, w.WPARAM, ctypes.c_void_p, w.UINT, w.UINT, ctypes.POINTER(ctypes.c_size_t)),
    (user32, "PostMessageW", w.BOOL, w.HWND, w.UINT, w.WPARAM, w.LPARAM), (user32, "MapVirtualKeyW", w.UINT, w.UINT, w.UINT),
    (user32, "SetWindowPos", w.BOOL, w.HWND, w.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, w.UINT),
    (user32, "PrintWindow", w.BOOL, w.HWND, w.HDC, w.UINT), (user32, "GetDC", w.HDC, w.HWND), (user32, "ReleaseDC", ctypes.c_int, w.HWND, w.HDC),
    (user32, "AttachThreadInput", w.BOOL, w.DWORD, w.DWORD, w.BOOL), (user32, "SetKeyboardState", w.BOOL, ctypes.c_char_p),
    (user32, "MonitorFromWindow", w.HMONITOR, w.HWND, w.DWORD), (user32, "GetMonitorInfoW", w.BOOL, w.HMONITOR, ctypes.POINTER(MonitorInfo)),
    (user32, "EnumDisplayMonitors", w.BOOL, w.HDC, ctypes.POINTER(w.RECT), MonitorProc, w.LPARAM),
    (user32, "SetProcessDpiAwarenessContext", w.BOOL, ctypes.c_void_p),
    (gdi32, "CreateCompatibleDC", w.HDC, w.HDC), (gdi32, "SelectObject", w.HGDIOBJ, w.HDC, w.HGDIOBJ), (gdi32, "DeleteObject", w.BOOL, w.HGDIOBJ),
    (gdi32, "DeleteDC", w.BOOL, w.HDC),
    (gdi32, "BitBlt", w.BOOL, w.HDC, *[ctypes.c_int] * 4, w.HDC, ctypes.c_int, ctypes.c_int, w.DWORD),
    (gdi32, "CreateDIBSection", w.HBITMAP, w.HDC, ctypes.POINTER(BitmapInfo), w.UINT, ctypes.POINTER(ctypes.c_void_p), w.HANDLE, w.DWORD),
    (kernel32, "GlobalAlloc", w.HGLOBAL, w.UINT, ctypes.c_size_t), (kernel32, "GlobalLock", ctypes.c_void_p, w.HGLOBAL), (kernel32, "GlobalUnlock", w.BOOL, w.HGLOBAL),
    (kernel32, "GetProcessTimes", w.BOOL, w.HANDLE, *[ctypes.POINTER(w.FILETIME)] * 4), (kernel32, "GetCurrentThreadId", w.DWORD),
    (kernel32, "CreateFileW", w.HANDLE, w.LPCWSTR, w.DWORD, w.DWORD, ctypes.c_void_p, w.DWORD, w.DWORD, w.HANDLE), (kernel32, "CloseHandle", w.BOOL, w.HANDLE),
    (kernel32, "CreateJobObjectW", w.HANDLE, ctypes.c_void_p, w.LPCWSTR), (kernel32, "AssignProcessToJobObject", w.BOOL, w.HANDLE, w.HANDLE),
    (kernel32, "SetInformationJobObject", w.BOOL, w.HANDLE, ctypes.c_int, ctypes.c_void_p, w.DWORD),
    (kernel32, "QueryProcessCycleTime", w.BOOL, w.HANDLE, ctypes.POINTER(ctypes.c_uint64)), (kernel32, "GetCurrentThread", w.HANDLE),
    (kernel32, "QueryThreadCycleTime", w.BOOL, w.HANDLE, ctypes.POINTER(ctypes.c_uint64)),
    (kernel32, "GetSystemTimePreciseAsFileTime", None, ctypes.POINTER(w.FILETIME)),
    (psapi, "GetProcessMemoryInfo", w.BOOL, w.HANDLE, ctypes.POINTER(MemoryCounters), w.DWORD),
]:
    _declare(*declaration)

user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))      # per monitor v2: the same pixels the player sees


# ---------------------------------------------------------------------------------------------------- windows

def process_windows(pid: int) -> list[int]:
    """Visible top-level windows of one process, front to back."""
    found = []

    def visit(hwnd, _):
        owner = w.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(hwnd):
            found.append(hwnd)
        return True
    user32.EnumWindows(EnumProc(visit), 0)
    return found


def windows_with_property(name: str) -> list[int]:
    """Top-level windows of any process that carry a window property. Reads nothing else about them."""
    found = []
    user32.EnumWindows(EnumProc(lambda hwnd, _: found.append(hwnd) or True if user32.GetPropW(hwnd, name) else True), 0)
    return found


def child_windows(hwnd: int) -> list[int]:
    found = []
    user32.EnumChildWindows(hwnd, EnumProc(lambda child, _: found.append(child) or True), 0)
    return found


def window_at(hwnd: int, x: int, y: int) -> tuple[int, int, int]:
    """The window that gets a click at a client point of hwnd: enabled children win. Returns it with its own client point."""
    while True:
        child = user32.ChildWindowFromPointEx(hwnd, w.POINT(x, y), CWP_SKIPINVISIBLE | CWP_SKIPDISABLED | CWP_SKIPTRANSPARENT)
        if not child or child == hwnd:
            return hwnd, x, y
        left, top, _, _ = client_rect(hwnd)
        child_left, child_top, _, _ = client_rect(child)
        hwnd, x, y = child, x + left - child_left, y + top - child_top


def class_name(hwnd: int) -> str:
    text = ctypes.create_unicode_buffer(256)
    user32.GetClassNameW(hwnd, text, 256)
    return text.value


def title(hwnd: int) -> str:
    text = ctypes.create_unicode_buffer(1024)
    user32.GetWindowTextW(hwnd, text, 1024)
    return text.value


def window_rect(hwnd: int) -> tuple[int, int, int, int]:
    r = w.RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(r))
    return r.left, r.top, r.right - r.left, r.bottom - r.top


def client_rect(hwnd: int) -> tuple[int, int, int, int]:
    """The client area in screen pixels: x, y, width, height."""
    r, origin = w.RECT(), w.POINT()
    user32.GetClientRect(hwnd, ctypes.byref(r))
    user32.ClientToScreen(hwnd, ctypes.byref(origin))
    return origin.x, origin.y, r.right, r.bottom


def monitor_rect(hwnd: int) -> tuple[int, int, int, int]:
    info = MonitorInfo(cb=ctypes.sizeof(MonitorInfo))
    user32.GetMonitorInfoW(user32.MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), ctypes.byref(info))
    m = info.monitor
    return m.left, m.top, m.right - m.left, m.bottom - m.top


def monitors() -> list[tuple[int, int, int, int]]:
    """Every screen: x, y, width, height. The main one begins at 0, 0."""
    found = []

    def visit(_monitor, _dc, area, _):
        r = area.contents
        found.append((r.left, r.top, r.right - r.left, r.bottom - r.top))
        return True
    user32.EnumDisplayMonitors(None, None, MonitorProc(visit), 0)
    return found


def scale(hwnd: int) -> float:
    return user32.GetDpiForWindow(hwnd) / 96


def place(hwnd: int, x: int, y: int, width: int, height: int) -> None:
    """Moves a window behind all others without activating it. Returns at once, even if its owner hangs."""
    user32.SetWindowPos(hwnd, HWND_BOTTOM, x, y, width, height, SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS)


def show_on_top(hwnd: int, x: int, y: int, width: int, height: int) -> None:
    """Moves a window in front of all others without giving it the keyboard."""
    user32.SetWindowPos(hwnd, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE)


def let_finish(hwnd: int, timeout: float = 2) -> None:
    """Returns when the window has done what it was at. Keys and clicks that still wait in its queue are not looked at."""
    user32.SendMessageTimeoutW(hwnd, WM_NULL, 0, None, SMTO_ABORTIFHUNG, round(timeout * 1000), ctypes.byref(ctypes.c_size_t()))


# ---------------------------------------------------------------------------------------------------- pictures

def capture(hwnd: int) -> Image:
    """The client area of a window, even when others cover it."""
    left, top, width, height = window_rect(hwnd)
    whole = _drawn(width, height, lambda dc, _: user32.PrintWindow(hwnd, dc, PW_RENDERFULLCONTENT))
    x, y, client_width, client_height = client_rect(hwnd)
    if (client_width, client_height) == (width, height):
        return whole
    return whole.crop(x - left, y - top, client_width, client_height)


def capture_screen(x: int, y: int, width: int, height: int) -> Image:
    """What a person sees there, whoever it belongs to."""
    return _drawn(width, height, lambda dc, screen: gdi32.BitBlt(dc, 0, 0, width, height, screen, x, y, SRCCOPY))


def _drawn(width: int, height: int, draw) -> Image:
    screen = user32.GetDC(None)
    dc = gdi32.CreateCompatibleDC(screen)
    header = BitmapInfo(size=ctypes.sizeof(BitmapInfo), width=width, height=-height, planes=1, bits=32)
    bits = ctypes.c_void_p()
    bitmap = gdi32.CreateDIBSection(dc, ctypes.byref(header), 0, ctypes.byref(bits), None, 0)
    try:
        if not bitmap:
            raise OSError(f"cannot capture a window of {width} x {height}")
        previous = gdi32.SelectObject(dc, bitmap)
        if not draw(dc, screen):
            raise ctypes.WinError(ctypes.get_last_error())
        picture = Image(width, height, ctypes.string_at(bits, width * height * 4))
        gdi32.SelectObject(dc, previous)
        return picture
    finally:
        gdi32.DeleteObject(bitmap)
        gdi32.DeleteDC(dc)
        user32.ReleaseDC(None, screen)


# ---------------------------------------------------------------------------------------------------- input

def post(hwnd: int, message: int, wparam: int, lparam: int) -> None:
    if not user32.PostMessageW(hwnd, message, wparam, lparam):
        raise ctypes.WinError(ctypes.get_last_error())


def point(x: int, y: int) -> int:
    return (y & 0xFFFF) << 16 | (x & 0xFFFF)


def post_key(hwnd: int, vk: int, down: bool, repeat: bool = False, alt: bool = False) -> None:
    """One key message exactly as the keyboard driver would fill it in."""
    flags = 1 | user32.MapVirtualKeyW(vk, 0) << 16 | (vk in EXTENDED_KEYS) << 24 | alt << 29 | (repeat or not down) << 30 | (not down) << 31
    message = (WM_SYSKEYDOWN if down else WM_SYSKEYUP) if alt else (WM_KEYDOWN if down else WM_KEYUP)
    post(hwnd, message, vk, flags if flags < 1 << 31 else flags - (1 << 32))


@contextmanager
def modifiers_held(hwnd: int, *keys: int):
    """Makes GetKeyState in the window's thread report these keys as down. Posted messages alone do not do that."""
    if not keys:
        yield
        return
    me, target = kernel32.GetCurrentThreadId(), user32.GetWindowThreadProcessId(hwnd, None)
    if not user32.AttachThreadInput(me, target, True):
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        state = bytearray(256)
        for vk in keys:
            state[vk] = 0x80
        user32.SetKeyboardState(bytes(state))
        yield
        user32.SetKeyboardState(bytes(256))
    finally:
        user32.AttachThreadInput(me, target, False)


def post_drop(hwnd: int, paths: list[str], x: int, y: int) -> None:
    """Drops files the way Explorer does for windows that accept WM_DROPFILES. Windows copies the block to the other process."""
    names = ("\0".join(paths) + "\0\0").encode("utf-16-le")
    header = (20).to_bytes(4, "little") + x.to_bytes(4, "little") + y.to_bytes(4, "little") + bytes(4) + (1).to_bytes(4, "little")
    block = header + names
    memory = kernel32.GlobalAlloc(0x0042, len(block))      # movable, zeroed; the receiver frees it
    ctypes.memmove(kernel32.GlobalLock(memory), block, len(block))
    kernel32.GlobalUnlock(memory)
    post(hwnd, WM_DROPFILES, memory, 0)


# ---------------------------------------------------------------------------------------------------- processes

def _seconds(filetime: w.FILETIME) -> float:
    return (filetime.dwHighDateTime << 32 | filetime.dwLowDateTime) / 1e7


def system_time() -> float:
    """Seconds on the clock that stamps process starts. time.time() only moves every 15 ms."""
    now = w.FILETIME()
    kernel32.GetSystemTimePreciseAsFileTime(ctypes.byref(now))
    return _seconds(now)


def start_time(handle: int) -> float:
    """When a process started, on the clock of system_time."""
    times = [w.FILETIME() for _ in range(4)]
    if not kernel32.GetProcessTimes(handle, *map(ctypes.byref, times)):
        raise ctypes.WinError(ctypes.get_last_error())
    return _seconds(times[0])


def cycles(handle: int) -> int:
    """Processor cycles a process has used. GetProcessTimes only counts whole ticks and misses short bursts of work."""
    count = ctypes.c_uint64()
    if not kernel32.QueryProcessCycleTime(handle, ctypes.byref(count)):
        raise ctypes.WinError(ctypes.get_last_error())
    return count.value


@functools.cache
def cycles_per_second() -> float:
    """What one fully busy core counts, measured on this thread."""
    def now():
        count = ctypes.c_uint64()
        kernel32.QueryThreadCycleTime(kernel32.GetCurrentThread(), ctypes.byref(count))
        return count.value, time.perf_counter()
    first, begin = now()
    while (last := now())[1] - begin < 0.1:
        pass
    return (last[0] - first) / (last[1] - begin)


def private_bytes(handle: int) -> int:
    counters = MemoryCounters(cb=ctypes.sizeof(MemoryCounters))
    if not psapi.GetProcessMemoryInfo(handle, ctypes.byref(counters), counters.cb):
        raise ctypes.WinError(ctypes.get_last_error())
    return counters.private


def kill_with_me(handle: int) -> int:
    """Ties a process to this one: if the tests die, Windows ends the player too. Keep the returned job handle."""
    job = kernel32.CreateJobObjectW(None, None)
    limits = JobLimits(flags=0x2000)        # kill on job close
    if not kernel32.SetInformationJobObject(job, 9, ctypes.byref(limits), ctypes.sizeof(limits)) or not kernel32.AssignProcessToJobObject(job, handle):
        raise ctypes.WinError(ctypes.get_last_error())
    return job


def wait_until(condition, timeout: float, interval: float = 0.01):
    """Returns the first true value of condition(), or the last value when time is up."""
    end = time.perf_counter() + timeout
    while not (value := condition()) and time.perf_counter() < end:
        time.sleep(interval)
    return value


@contextmanager
def locked(path):
    """Keeps a file open so that nobody else can read it."""
    handle = kernel32.CreateFileW(str(path), 0x80000000, 0, None, 3, 0, None)      # read, no sharing, must exist
    if handle == w.HANDLE(-1).value:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        yield
    finally:
        kernel32.CloseHandle(handle)
