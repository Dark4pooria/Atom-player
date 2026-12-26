"""Drives a real AtomPlayer.exe from outside: starts it, reads its log, sends input, looks at its windows.

The player is never brought to the front. Keys and mouse go in as posted window messages, pictures come out through
PrintWindow, so the person at the PC can keep working. Sound is off (ATOM_AO=null). The process always ends with the test.

Log lines the tests rely on (times in seconds, switches 0 or 1; values with spaces are fine, the next " name=" ends them):

    window-shown                                first-paint                     engine-ready
    play-index index=0                          load file=a.mp4                 loaded duration=8.000 file=a.mp4
    failed file=a.mp4 reason=...                key vk=39                       skip delta=10 target=52.500 [hit=start|end]
    seek target=52.500 exact=1                  restart pos=52.500              position pos=53.500
    end                                         playlist count=3                volume value=105 muted=0
    repeat mode=off|one|all                     loop stage=off|a|active a=1.000 b=3.000
    rotate degrees=90                           mirror h=1 v=0                  subtitle id=1 | file=a.srt | delay=0.050
    fullscreen on=1                             view library=1                  exit code=0
    places view=video scale=1.50 play=x,y,w,h ...                               where everything on show lies, in client pixels
    bars shown=1                                sign text=+30 s                 drawing way=window why=...
"""
import os
import re
import subprocess
import sys
import time
from contextlib import suppress
from dataclasses import dataclass
from pathlib import Path

import oracle
import win32
from image import Image

WINDOW_PROPERTY = "AtomPlayer.Main"
NO_UPDATES = "--update-feed=http://127.0.0.1:9/latest"     # nobody answers there. Without it the player asks GitHub after 20 s.
FIELD = re.compile(r'([\w-]+)=("[^"]*"|.*?)(?=\s+[\w-]+=|\s*$)')


class PlayerGone(AssertionError):
    """The player ended when it should have been running."""


@dataclass(frozen=True)
class Event:
    ms: float           # since the process started
    tag: str
    fields: dict[str, str]

    @classmethod
    def parse(cls, line: str) -> "Event | None":
        parts = line.strip().split(" ", 2)
        try:
            ms = float(parts[0])
        except ValueError:
            return None
        if len(parts) < 2:
            return None
        return cls(ms, parts[1], {name: value.strip('"') for name, value in FIELD.findall(parts[2] if len(parts) > 2 else "")})

    def number(self, name: str) -> float:
        if name not in self.fields:
            raise AssertionError(f"log line '{self}' has no field '{name}'")
        return float(self.fields[name])

    def matches(self, tag: str, wanted: dict) -> bool:
        return self.tag == tag and all(name in self.fields and self._same(self.fields[name], value) for name, value in wanted.items())

    @staticmethod
    def _same(text: str, value) -> bool:
        if isinstance(value, str):
            return text == value
        try:
            return abs(float(text) - value) < 0.0015
        except ValueError:
            return False

    def __str__(self) -> str:
        return " ".join([f"{self.ms:.0f}", self.tag, *(f"{name}={value}" for name, value in self.fields.items())])


Place = tuple[int, int, int, int]       # x, y, width, height


@dataclass(frozen=True)
class Usage:
    cpu_percent: float          # of the whole processor, as Task Manager shows it
    core_percent: float         # of one core
    private_mb: float


class Player:
    """with Player(exe, [files], folder) as player: ...

    Waiting looks at log lines written since the last input (mark). Inputs set the mark themselves.
    aside: gets a small place behind all other windows; otherwise it stays where it opens.
    switches: words for ATOM_TEST, "bare" (no bars and signs over the picture), "solid" (no blur), "engine-window" (the engine's own window).
    """

    def __init__(self, exe: Path, files=(), folder: Path = Path("."), arguments=(), new_window=True, size=(800, 520), sound="null", switches=(), aside=True):
        folder.mkdir(parents=True, exist_ok=True)
        self.folder, self.size, self.aside = folder, size, aside
        self.log_file = folder / "player.log"
        self.log_file.unlink(missing_ok=True)
        self.events: list[Event] = []
        self.mark = 0
        self._read_to = 0
        self._places: dict[str, Place] = {}
        self._main = 0
        self._modifiers: set[str] = set()       # that the test has pressed
        self.command = [sys.executable, str(exe)] if exe.suffix == ".py" else [str(exe)]
        self.environment = os.environ | {"ATOM_AO": sound, "ATOM_TEST": ",".join(switches)}
        self._work = folder if sound == "pcm" else None         # the engine writes audiodump.wav into the current folder
        self.process = self._start([*map(str, files), NO_UPDATES, *arguments, *(["--new-window"] if new_window else [])])
        self._job = win32.kill_with_me(int(self.process._handle))
        self._started = win32.start_time(int(self.process._handle))

    def _start(self, arguments: list[str]) -> subprocess.Popen:
        show = subprocess.STARTUPINFO(dwFlags=subprocess.STARTF_USESHOWWINDOW, wShowWindow=4)     # show without activating
        return subprocess.Popen([*self.command, *arguments, f"--log={self.log_file}", f"--data-dir={self.folder / 'data'}"],
                                startupinfo=show, env=self.environment, cwd=self._work)

    def __enter__(self) -> "Player":
        try:
            self.wait("window-shown", timeout=10, since=0)
            if self.aside:
                self._move_aside()
        except BaseException:
            self.kill()
            raise
        return self

    def __exit__(self, error, *_) -> None:
        if error and self.running and self._main:
            with suppress(OSError):
                self.screenshot().save(self.folder / "failure.png")
        self.kill()

    def _move_aside(self) -> None:
        """Small and behind every other window."""
        factor = win32.scale(self.main)
        want = round(self.size[0] * factor), round(self.size[1] * factor)
        win32.place(self.main, 40, 40, *want)
        win32.wait_until(lambda: win32.window_rect(self.main)[2:] == want, 2)
        win32.let_finish(self.main)

    # ------------------------------------------------------------------------------------------------ life and log

    @property
    def running(self) -> bool:
        return self.process.poll() is None

    def kill(self) -> None:
        if self.running:
            self.process.kill()
            self.process.wait(10)

    def close(self, timeout=5) -> int:
        """Closes the window like the user does. Returns the exit code."""
        self.set_mark()
        win32.post(self.main, win32.WM_CLOSE, 0, 0)
        try:
            return self.process.wait(timeout)
        except subprocess.TimeoutExpired:
            raise AssertionError(f"the player was still running {timeout} s after its window was closed") from None

    def now(self) -> float:
        """Milliseconds on the clock of the log."""
        return (win32.system_time() - self._started) * 1000

    def read_log(self) -> list[Event]:
        if self.log_file.exists():
            with open(self.log_file, "rb") as file:
                file.seek(self._read_to)
                complete = file.read().rpartition(b"\n")[0]
            if complete:
                self._read_to += len(complete) + 1
                new = [*filter(None, map(Event.parse, complete.decode("utf-8", "replace").splitlines()))]
                self.events += new
                if shown := [event for event in new if event.tag == "places"]:
                    self._places = {name: tuple(map(int, at.split(","))) for name, at in shown[-1].fields.items() if at.count(",") == 3}
        return self.events

    def set_mark(self) -> int:
        self.mark = len(self.read_log())
        return self.mark

    def logged(self, tag: str, since: int | None = None, **fields) -> list[Event]:
        return [e for e in self.read_log()[self.mark if since is None else since:] if e.matches(tag, fields)]

    def wait(self, tag: str, timeout: float = 5, since: int | None = None, **fields) -> Event:
        """The first such event since the mark, waiting for it if needed."""
        self._wait_for(lambda: self.logged(tag, since, **fields), timeout, f"'{tag}' {fields or ''}")
        return self.logged(tag, since, **fields)[0]

    def wait_any(self, *tags: str, timeout: float = 5, since: int | None = None) -> Event:
        def found():
            return [e for e in self.read_log()[self.mark if since is None else since:] if e.tag in tags]
        self._wait_for(found, timeout, " or ".join(tags))
        return found()[0]

    def wait_quiet(self, tag: str, quiet: float = 0.6, timeout: float = 8) -> Event:
        """The last such event, once no further one has come for a while."""
        self.wait(tag, timeout)
        last = len(self.logged(tag))
        changed = time.perf_counter()
        while time.perf_counter() - changed < quiet:
            self._still_running()
            time.sleep(0.02)
            if len(self.logged(tag)) != last:
                last, changed = len(self.logged(tag)), time.perf_counter()
        return self.logged(tag)[-1]

    def never(self, tag: str, seconds: float, **fields) -> None:
        """Fails if such an event is logged between the mark and the end of the given time."""
        end = time.perf_counter() + seconds
        while time.perf_counter() < end:
            self._still_running()
            time.sleep(0.05)
        if seen := self.logged(tag, **fields):
            raise AssertionError(f"unexpected log line: {seen[0]}")

    def _wait_for(self, condition, timeout: float, what: str):
        value = win32.wait_until(lambda: condition() or not self.running, timeout)
        if condition():
            return
        self._still_running()
        raise AssertionError(f"waited {timeout} s for {what}" if not value else f"{what} never came")

    def _still_running(self) -> None:
        if not self.running:
            raise PlayerGone(f"the player ended by itself with exit code {self.process.returncode:#x}")

    # ------------------------------------------------------------------------------------------------ windows

    @property
    def main(self) -> int:
        if not self._main:
            windows = win32.wait_until(lambda: win32.process_windows(self.process.pid), 5)
            if not windows:
                raise AssertionError("the player shows no window")
            marked = [h for h in windows if win32.user32.GetPropW(h, WINDOW_PROPERTY)]
            self._main = (marked or windows)[0]
        return self._main

    def other_windows(self) -> list[int]:
        """Panels and menus: everything but the main window, front to back."""
        return [h for h in win32.process_windows(self.process.pid) if h != self.main]

    def wait_window(self, timeout=2) -> int:
        """The front-most panel or menu."""
        if not win32.wait_until(self.other_windows, timeout):
            raise AssertionError("no panel or menu opened")
        return self.other_windows()[0]

    def places(self) -> dict[str, Place]:
        """What is on show and where, by the names of src/app/places.h, once the player has finished what it is at."""
        win32.let_finish(self.main)
        self.read_log()
        return self._places

    def place(self, name: str, timeout: float = 2) -> Place:
        if not win32.wait_until(lambda: name in self.places(), timeout):
            raise AssertionError(f"'{name}' is not on show, only {', '.join(self._places) or 'nothing'}")
        return self._places[name]

    def point_in(self, name: str, across: float = 0.5, down: float = 0.5) -> tuple[float, float]:
        x, y, width, height = self.place(name)
        return x + width * across, y + height * down

    def show_bars(self) -> None:
        """Moves the mouse a little over the middle of the picture, as a person does who looks for the controls."""
        _, _, width, height = win32.client_rect(self.main)
        for step in range(2):
            self.move(width / 2 + 10 * step, height / 2)
        self.place("play")

    def dips(self, length: float) -> int:
        return round(length * win32.scale(self.main))

    # ------------------------------------------------------------------------------------------------ input

    def press(self, vk: int | str, ctrl=False, shift=False, alt=False, window: int | None = None) -> None:
        """One tap on a key."""
        self.set_mark()
        self._tap(vk, ctrl, shift, alt, window)

    def taps(self, vk: int | str, times: int, gap: float = 0.1) -> None:
        self.set_mark()
        for i in range(times):
            if i:
                time.sleep(gap)
            self._tap(vk)

    def hold(self, vk: int, seconds: float, interval: float = 0.033) -> int:
        """Keeps a key down as the keyboard does: one press, then repeats. Returns how many presses that made."""
        self.set_mark()
        win32.post_key(self.main, vk, down=True)
        count, begin = 1, time.perf_counter()
        while time.perf_counter() - begin < seconds:
            time.sleep(max(0, begin + count * interval - time.perf_counter()))
            win32.post_key(self.main, vk, down=True, repeat=True)
            count += 1
        win32.post_key(self.main, vk, down=False)
        return count

    def type(self, text: str) -> None:
        for letter in text.upper():
            self.press(letter)

    def menu(self, keys: str, button: str = "") -> None:
        """Opens the whole menu, with the right mouse button or with a button of the player, and walks it by first letters.
        A new line is Enter: "V\nM\n" = Video, Mirror horizontally."""
        if button:
            self.click_on(button)
        else:
            _, _, width, height = win32.client_rect(self.main)
            self.click(width / 2, height / 2, button="right")
        self.wait_window()
        for key in keys:
            time.sleep(0.05)
            self._tap(win32.VK_RETURN if key == "\n" else key)

    def _tap(self, vk: int | str, ctrl=False, shift=False, alt=False, window: int | None = None) -> None:
        code = ord(vk.upper()) if isinstance(vk, str) else vk
        target = window or self.main
        held = [k for k, on in ((win32.VK_CONTROL, ctrl), (win32.VK_SHIFT, shift), (win32.VK_MENU, alt)) if on]
        self._modifiers |= {name for name, on in (("ctrl", ctrl), ("shift", shift), ("alt", alt)) if on}
        with win32.modifiers_held(target, *held):
            win32.post_key(target, code, down=True, alt=alt)
            win32.post_key(target, code, down=False, alt=alt)
            if held:        # the modifiers must stay down until the player has seen the key
                win32.wait_until(lambda: self.logged("key"), 0.5)

    def foreign_modifier(self) -> Event | None:
        """A key that came with Ctrl, Shift or Alt though the test never pressed that one. Windows tells the player about the real
        keyboard too, so somebody typing in another window can turn Right into Shift+Right."""
        return next((event for event in self.logged("key", since=0) if {"ctrl", "shift", "alt"} & event.fields.keys() - self._modifiers), None)

    def move(self, x: float, y: float) -> None:
        """Moves the mouse pointer, as far as the player can tell. The real pointer stays where it is."""
        self.set_mark()
        target, x, y = win32.window_at(self.main, round(x), round(y))
        win32.post(target, win32.WM_MOUSEMOVE, 0, win32.point(x, y))

    def click(self, x: float, y: float, window: int | None = None, button="left", double=False) -> None:
        """Clicks a point given in client pixels, as in a screenshot. Goes to the child window that is there, like a real click."""
        self.set_mark()
        target, x, y = win32.window_at(window or self.main, round(x), round(y))
        at = win32.point(x, y)
        down, up, again, held = win32.BUTTON_MESSAGES[button]
        if button != "right":                                # after a move Windows says that the mouse is not there, and an open menu closes
            win32.post(target, win32.WM_MOUSEMOVE, 0, at)
        win32.post(target, down, held, at)
        win32.post(target, up, 0, at)
        if double:
            win32.post(target, again, held, at)
            win32.post(target, up, 0, at)

    def click_on(self, name: str, across: float = 0.5, down: float = 0.5) -> None:
        self.click(*self.point_in(name, across, down))

    def drag(self, start: tuple[float, float], end: tuple[float, float], steps=12, pause=0.02, window: int | None = None) -> None:
        self.set_mark()
        target = window or self.main
        win32.post(target, win32.BUTTON_MESSAGES["left"][0], 1, win32.point(*map(round, start)))
        for i in range(1, steps + 1):
            time.sleep(pause)
            at = (round(a + (b - a) * i / steps) for a, b in zip(start, end))
            win32.post(target, win32.WM_MOUSEMOVE, 1, win32.point(*at))
        win32.post(target, win32.BUTTON_MESSAGES["left"][1], 0, win32.point(*map(round, end)))

    def wheel(self, x: float, y: float, notches: int) -> None:
        self.set_mark()
        left, top, _, _ = win32.client_rect(self.main)
        win32.post(self.main, win32.WM_MOUSEWHEEL, (notches * 120 & 0xFFFF) << 16, win32.point(left + round(x), top + round(y)))

    def drop(self, paths: list[Path], x: float, y: float) -> None:
        self.set_mark()
        win32.post_drop(self.main, [str(p) for p in paths], round(x), round(y))

    # ------------------------------------------------------------------------------------------------ pictures

    def screenshot(self, window: int | None = None) -> Image:
        return win32.capture(window or self.main)

    def picture_of(self, name: str) -> Image:
        return self.screenshot().crop(*self.place(name))

    def time_shown(self) -> Image:
        """The position in the control bar. Quick: for its place it asks the player only once."""
        return self.screenshot().crop(*(self._places.get("time") or self.place("time")))

    def film_window(self) -> int:
        """The one that the video fills."""
        return self.main

    def video_area(self) -> Image:
        """The video with its black bars, and with whatever lies over it."""
        self.read_log()                 # without waiting for the player, for this is asked all the time
        if "picture" not in self._places:
            raise AssertionError("no picture on show")
        return self.screenshot().crop(*self._places["picture"])

    def uncovered(self) -> Image:
        """The part of the video between the title and the control bar, or all of it while they are away."""
        area, places = self.video_area(), self._places
        x, y, width, height = places["picture"]
        top = max([y, *(places[name][1] + places[name][3] + self.dips(12) for name in ("title", "menu0") if name in places)])
        bottom = min([y + height, *(places[name][1] - self.dips(12) for name in ("time", "play") if name in places)])
        return area.crop(0, top - y, width, bottom - top)

    def picture(self, aspect: float = 16 / 9) -> Image:
        """The video without the black bars, for a picture of the given shape on screen."""
        area = self.video_area()
        width = min(area.width, round(area.height * aspect))
        height = min(area.height, round(area.width / aspect))
        return area.crop((area.width - width) // 2, (area.height - height) // 2, width, height)

    def reading(self, aspect: float = 16 / 9) -> oracle.Reading | None:
        """Frame number and orientation of the picture on screen, for upright and for turned pictures."""
        return oracle.read(self.picture(aspect)) or oracle.read(self.picture(1 / aspect))

    def frame(self, aspect: float = 16 / 9) -> int:
        reading = win32.wait_until(lambda: self.reading(aspect), 2)
        if not reading:
            raise AssertionError("no frame number can be read from the picture")
        return reading.frame

    def wait_frame(self, accept, timeout: float = 3) -> int:
        """Waits until the number of the frame on screen satisfies accept(number)."""
        seen = win32.wait_until(lambda: (r := self.reading()) and accept(r.frame) and r, timeout)
        if not seen:
            raise AssertionError(f"the picture stayed at frame {self.frame()}")
        return seen.frame

    def pause(self) -> int:
        """Presses Space and returns the number of the frame that stays on screen."""
        self.press(win32.VK_SPACE)
        return self.still_frame()

    def still_frame(self, timeout: float = 3) -> int:
        previous, end = None, time.perf_counter() + timeout
        while time.perf_counter() < end:
            current = self.frame()
            if current == previous:
                return current
            previous = current
            time.sleep(0.15)
        raise AssertionError("the picture keeps moving")

    # ------------------------------------------------------------------------------------------------ load

    def usage(self, seconds: float) -> Usage:
        handle = int(self.process._handle)
        full = win32.cycles_per_second()
        before = win32.cycles(handle)
        begin = time.perf_counter()
        time.sleep(seconds)
        self._still_running()
        core = (win32.cycles(handle) - before) / full / (time.perf_counter() - begin) * 100
        return Usage(core / os.cpu_count(), core, win32.private_bytes(handle) / 1e6)
