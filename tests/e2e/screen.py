"""Watches the screen itself, as a person does: which frame of a test clip is on it, and since when. Uses Windows' desktop duplication,
so it works for every player alike. The watched window must lie on top. For measure.py; the tests need none of it."""
import ctypes
import time
from ctypes import wintypes as w
from dataclasses import dataclass

import oracle
import win32

S_OK, WAIT_TIMEOUT = 0, 0x887A0027
STAGING, CPU_READ, BGRA8 = 3, 0x20000, 87
PICTURE = 16 / 9


class Guid(ctypes.Structure):
    _fields_ = [("a", w.DWORD), ("b", w.WORD), ("c", w.WORD), ("d", ctypes.c_ubyte * 8)]


class OutputDesc(ctypes.Structure):
    _fields_ = [("name", w.WCHAR * 32), ("area", w.RECT), ("attached", w.BOOL), ("rotation", ctypes.c_int), ("monitor", w.HMONITOR)]


class TextureDesc(ctypes.Structure):
    _fields_ = [(name, w.UINT) for name in ("width", "height", "mips", "slices", "format", "samples", "quality", "usage", "bind", "cpu", "misc")]


class FrameInfo(ctypes.Structure):
    _fields_ = [("presented", ctypes.c_int64), ("mouse", ctypes.c_int64), ("composed", w.UINT), ("coalesced", w.BOOL), ("masked", w.BOOL),
                ("pointer", ctypes.c_long * 3), ("metadata", w.UINT), ("shape", w.UINT)]


class Box(ctypes.Structure):
    _fields_ = [(name, w.UINT) for name in ("left", "top", "front", "right", "bottom", "back")]


class Mapped(ctypes.Structure):
    _fields_ = [("data", ctypes.c_void_p), ("row", w.UINT), ("depth", w.UINT)]


def guid(text: str) -> Guid:
    a, b, c, d, e = text.split("-")
    return Guid(int(a, 16), int(b, 16), int(c, 16), (ctypes.c_ubyte * 8)(*bytes.fromhex(d + e)))


class Com:
    """A COM object whose methods are called by their place in its table (dxgi.h, dxgi1_2.h, d3d11.h)."""

    def __init__(self, pointer: ctypes.c_void_p):
        self.pointer = pointer

    def call(self, index: int, *arguments) -> int:
        """Pointers, integers and addresses of structures. Returns the HRESULT without judging it."""
        table = ctypes.cast(ctypes.cast(self.pointer, ctypes.POINTER(ctypes.c_void_p))[0], ctypes.POINTER(ctypes.c_void_p))
        kinds = [ctypes.c_void_p if isinstance(a, (ctypes.c_void_p, type(None))) or hasattr(a, "_obj") else w.UINT for a in arguments]
        return ctypes.WINFUNCTYPE(ctypes.c_long, ctypes.c_void_p, *kinds)(table[index])(self.pointer, *arguments) & 0xFFFFFFFF

    def get(self, index: int, *arguments) -> "Com | None":
        """For methods whose last parameter is the object that they make."""
        made = ctypes.c_void_p()
        return Com(made) if self.call(index, *arguments, ctypes.byref(made)) == S_OK else None

    def ask(self, interface: str) -> "Com":
        return self.get(0, ctypes.byref(guid(interface)))

    def release(self) -> None:
        self.call(2)


FACTORY1, OUTPUT1, TEXTURE = "770aae78-f26f-4dba-a829-253c83d1b387", "00cddea8-939b-4b83-a340-a685226666cc", "6f15aaf2-d208-4e89-9ab4-489535d34f9c"


@dataclass(frozen=True)
class Seen:
    ms: float           # on the clock of time.perf_counter, when it came on the screen
    frame: int | None   # None: something lies over the number
    composed: int       # pictures of the screen since the last look; more than 1: this program was too slow


class Eye:
    def __init__(self, window: int):
        self.window = window
        self.monitor = win32.user32.MonitorFromWindow(window, win32.MONITOR_DEFAULTTONEAREST)
        adapter, output, self.area = self._output()
        device, context = ctypes.c_void_p(), ctypes.c_void_p()
        error = ctypes.windll.d3d11.D3D11CreateDevice(adapter.pointer, 0, None, 0, None, 0, 7, ctypes.byref(device), None, ctypes.byref(context))
        if error:
            raise ctypes.WinError(error)
        self.device, self.context = Com(device), Com(context)
        self.copy = output.ask(OUTPUT1).get(22, device)                     # DuplicateOutput
        if not self.copy:
            raise OSError("Windows does not let this program watch the screen")
        self.width = self.area.right - self.area.left
        frequency = ctypes.c_int64()
        ctypes.windll.kernel32.QueryPerformanceFrequency(ctypes.byref(frequency))
        self.frequency = frequency.value
        self.line = self.device.get(5, ctypes.byref(TextureDesc(self.width, 1, 1, 1, BGRA8, 1, 0, STAGING, 0, CPU_READ, 0)), None)

    def __enter__(self) -> "Eye":
        return self

    def __exit__(self, *_) -> None:
        """Windows gives each program one such look at a screen, so the next one needs this one to end."""
        for part in (self.line, self.copy, self.context, self.device):
            part.release()

    def _output(self) -> tuple[Com, Com, w.RECT]:
        made = ctypes.c_void_p()
        ctypes.windll.dxgi.CreateDXGIFactory1(ctypes.byref(guid(FACTORY1)), ctypes.byref(made))
        a = 0
        while adapter := Com(made).get(12, a):                              # EnumAdapters1
            o = 0
            while output := adapter.get(7, o):                              # EnumOutputs
                facts = OutputDesc()
                output.call(7, ctypes.byref(facts))
                if facts.monitor == self.monitor:
                    return adapter, output, facts.area
                o += 1
            a += 1
        raise OSError("no graphics card shows the monitor of this window")

    def watch(self, seconds: float, until=lambda frame: False) -> list[Seen]:
        """Every new picture of the screen in this time, or until one shows a frame that is accepted."""
        seen, end = [], time.perf_counter() + seconds
        while time.perf_counter() < end and not (seen and seen[-1].frame is not None and until(seen[-1].frame)):
            info, resource = FrameInfo(), ctypes.c_void_p()
            result = self.copy.call(8, 100, ctypes.byref(info), ctypes.byref(resource))       # AcquireNextFrame
            if result == WAIT_TIMEOUT:
                continue
            if result != S_OK:
                raise OSError(f"the screen can no longer be watched: {result:#x}")
            if info.presented:
                seen.append(Seen(info.presented * 1000 / self.frequency, self._number(Com(resource)), info.composed))
            Com(resource).release()
            self.copy.call(14)                                              # ReleaseFrame
        return seen

    def _number(self, resource: Com) -> int | None:
        """Reads one line of pixels through the row with the frame number, where a 16:9 film lies in the window."""
        x, y, width, height = win32.client_rect(self.window)
        w_, h_ = min(width, round(height * PICTURE)), min(height, round(width / PICTURE))
        left, top = x - self.area.left + (width - w_) // 2, y - self.area.top + (height - h_) // 2 + int(h_ * (oracle.STRIP_TOP + oracle.STRIP_HEIGHT / 2))
        if left < 0 or left + w_ > self.width:
            return None
        screen = resource.ask(TEXTURE)
        self.context.call(46, self.line.pointer, 0, 0, 0, 0, screen.pointer, 0, ctypes.byref(Box(left, top, 0, left + w_, top + 1, 1)))
        screen.release()
        mapped = Mapped()
        if self.context.call(14, self.line.pointer, 0, 1, 0, ctypes.byref(mapped)) != S_OK:
            return None
        pixels = ctypes.string_at(mapped.data, w_ * 4)
        self.context.call(15, self.line.pointer, 0)
        return oracle.number([pixels[int((cell + 0.5) / oracle.CELLS * w_) * 4 + 1] for cell in range(oracle.CELLS)])
