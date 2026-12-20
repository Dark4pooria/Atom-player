"""Hostile files, planted DLLs, a changed engine and odd messages: the player must stay alive and do nothing but play.

The files come from tests/make_hostile.py and lie in a folder "hostile" beside the media folder. They name a server on
127.0.0.1, which is a listener in this process, a share of this PC and another file on it.
"""
import ctypes
import json
import os
import shutil
import subprocess
import time
from collections import deque
from contextlib import contextmanager
from ctypes import wintypes as w
from dataclasses import dataclass
from pathlib import Path

import watch
import win32
from harness import Player
from support import Env, Skip, check
from win32 import VK_DOWN, VK_LEFT, VK_RIGHT

ANSWER_SECONDS = 10                 # in which a file has to open or be refused
MEMORY_STOP_MB = 8000               # protects this PC if the player's own cap (memory-cap in its log) does not hold
SUBTITLES_MB = 2000                 # 3000 fonts take 1450, some of the files that the player refuses 3000 to 6000
ABSURD_INSIDE = "linked/inside, 8000 overlapping.mkv"       # has a test of its own
SUBTITLES = {".ass", ".idx", ".smi", ".srt", ".sub", ".sup", ".vtt"}
ENGINE = Path("engine") / "libmpv-2.dll"
ENGINE_REFUSED = "The video engine file was changed or is damaged. Please reinstall Atom Player."

WM_NULL, WM_COPYDATA, SMTO_ABORTIFHUNG = 0x0000, 0x004A, 0x0002
OPEN_FILES = 0x41544F4D             # MainWindow::kOpenFilesCopyData

# First what Windows programs are usually tricked with, then what the engine looks for by itself.
PLANTED = ["version", "dwmapi", "winhttp", "d3d11", "dxgi", "propsys", "uxtheme", "dcomp", "d2d1", "dwrite", "bcrypt", "comctl32", "shcore", "winmm", "cryptbase", "profapi",
           "textshaping", "wtsapi32", "userenv", "secur32", "iphlpapi", "dbghelp", "avrt", "hid", "dxva2", "d3d9", "d3d12", "opengl32", "d3dcompiler_47", "xinput1_4", "coremessaging",
           "dxgidebug", "vulkan-1", "libegl", "libglesv2", "egl", "glesv2", "nvcuda", "nvcuvid", "amfrt64", "libmfx64-gen", "libmfxhw64", "libvpl", "vsscript", "libbluray", "lua51", "microsoft.internal.warppal"]
SETUP_PROGRAMS = ["AtomPlayerSetup.exe", "Uninstall.exe"]           # tested if they lie beside the player


class CopyData(ctypes.Structure):
    _fields_ = [("kind", ctypes.c_size_t), ("size", w.DWORD), ("data", ctypes.c_void_p)]


win32.user32.SendMessageTimeoutW.restype = ctypes.c_ssize_t
win32.user32.SendMessageTimeoutW.argtypes = [w.HWND, w.UINT, w.WPARAM, ctypes.c_void_p, w.UINT, w.UINT, ctypes.POINTER(ctypes.c_size_t)]


# ---------------------------------------------------------------------------------------------------- the hostile files

@dataclass
class Hostile:
    folder: Path
    port: int
    followed: float                 # seconds that the file plays to which the references lead
    good: Path
    marker: str                     # file that a script or a command inside a media file would write
    files: dict[str, dict]

    @classmethod
    def beside(cls, media: Path) -> "Hostile":
        folder = media.parent / "hostile"
        if not (folder / "hostile.json").exists():
            raise Skip(f"no hostile files: run tests/make_hostile.py \"{folder}\" --port 47613")
        facts = json.loads((folder / "hostile.json").read_text(encoding="utf-8"))
        return cls(folder, facts["port"], facts["target"]["duration"], folder / facts["good"], facts["marker"], facts["files"])

    def names(self, *groups: str, subtitles=False) -> list[str]:
        return [name for name, facts in self.files.items() if facts["group"] in groups and (Path(name).suffix in SUBTITLES) == subtitles]

    def path(self, name: str) -> Path:
        return self.folder / name


# ---------------------------------------------------------------------------------------------------- a player under watch

@contextmanager
def watched(env: Env, hostile: Hostile, problems: list[str], *files: Path, arguments=()):
    """Yields (player, watch). At the end adds to problems whatever the player did besides playing."""
    around = env.work / "current folder"
    around.mkdir(parents=True, exist_ok=True)
    watch.wait_for_shares_to_close()
    untouched = (hostile.folder, env.exe.parent, around)
    before = [watch.files_below(folder) for folder in untouched]
    with watch.Listener(hostile.port) as server, watch.Listener(0) as updates, watch.surroundings(around):
        player = env.player(*files, arguments=[*arguments, f"--update-feed=http://127.0.0.1:{updates.port}/latest"])
        guard = watch.Watch(player.process, MEMORY_STOP_MB, frozenset({updates.port}))
        try:
            with player:
                yield player, guard
        finally:
            guard.stop()
            changed = [path for folder, old in zip(untouched, before) for path in watch.changed_files(old, watch.files_below(folder))]
            foreign = [path for path in guard.modules if any(path.is_relative_to(folder) for folder in untouched) and path not in (env.exe, env.exe.parent / ENGINE)]
            for what, found in [("connected to the server", server.requests), ("opened sockets", guard.sockets), ("or another program on this PC used a share", guard.share_used),
                                ("started other programs", guard.started_programs), ("wrote files", changed), ("loaded DLLs", foreign),
                                ("ran a script", list(env.work.rglob(hostile.marker)))]:
                if found:
                    problems.append(f"the player {what}: {found}")


def send(player: Player, data: bytes, kind: int = OPEN_FILES) -> None:
    """What a second start of the player does. Fails if the window does not answer."""
    buffer, result = ctypes.create_string_buffer(data, max(1, len(data))), ctypes.c_size_t()
    message = CopyData(kind, len(data), ctypes.addressof(buffer) if data else None)
    answered = win32.user32.SendMessageTimeoutW(player.main, WM_COPYDATA, 0, ctypes.byref(message), SMTO_ABORTIFHUNG, ANSWER_SECONDS * 1000, ctypes.byref(result))
    check(answered, f"the window did not answer within {ANSWER_SECONDS} s")


def wide(*paths) -> bytes:
    return "\0".join(map(str, paths)).encode("utf-16-le", "surrogatepass")


def open_now(player: Player, path: Path, **logged) -> str:
    """Drops a file on the running player, which plays it at once. Returns "loaded" or "failed"."""
    player.drop([path], 100, 100)
    begin = player.wait("load", timeout=ANSWER_SECONDS, **logged)
    player.mark = player.read_log().index(begin)        # what comes before belongs to the last file
    return player.wait_any("loaded", "failed", timeout=ANSWER_SECONDS).tag


def play_good_file(player: Player, hostile: Hostile) -> None:
    check(open_now(player, hostile.good, file=hostile.good.name) == "loaded", "the good file was refused")
    player.wait("restart", timeout=ANSWER_SECONDS)
    check(win32.wait_until(lambda: any(e.number("pos") > 0.5 for e in player.logged("position")), 4), "the good file does not go on")


def check_memory(player: Player, guard: watch.Watch, most_mb: float = MEMORY_STOP_MB) -> None:
    caps = player.logged("memory-cap", since=0)
    check(caps and caps[0].number("mb") > 0, "the player has not capped its memory")
    limit = min(caps[0].number("mb") * (1 << 20) / 1e6 + 1, most_mb)
    check((peak := guard.take_peak()) <= limit, f"uses {peak:.0f} MB, more than {limit:.0f} MB")


def exit_code(player: Player) -> str:
    time.sleep(0.3)                     # the window goes before the process
    return "" if player.running else f"; the player has ended with {player.process.returncode & 0xFFFFFFFF:#x}"


def open_all(env: Env, hostile: Hostile, names: list[str], step, most_mb: float = MEMORY_STOP_MB) -> None:
    """Calls step(player, name) for every file in one running player, and ends with the good file. After a bad one a new
    player goes on with the next file, so that each is reported, and only for what it did itself."""
    waiting, problems = deque(names), []
    while waiting:
        with watched(env, hostile, problems) as (player, guard):
            player.wait("engine-ready", timeout=15, since=0)
            opened, name = 0, "a new player"
            while waiting:
                previous, name, opened = name, waiting.popleft(), opened + 1
                try:
                    step(player, name)
                    count = player.logged("playlist", since=0)[-1].number("count")
                    check(count == opened, f"the playlist has {count:g} entries instead of {opened}")
                    check_memory(player, guard, most_mb)
                except (AssertionError, OSError) as error:          # OSError: the window has gone
                    problems.append(f"{name} (after {previous}): {error}{exit_code(player)}")
                    break
            else:
                try:
                    play_good_file(player, hostile)
                except (AssertionError, OSError) as error:
                    problems.append(f"the good file after {name}: {error}{exit_code(player)}")
    env.note(f"{len(names)} files")
    report(problems)


def report(problems: list[str]) -> None:
    check(not problems, "\n  ".join([f"{len(problems)} problems", *problems]))


# ---------------------------------------------------------------------------------------------------- hostile files

def open_as_media(hostile: Hostile, play_seconds: float = 0):
    def step(player: Player, name: str) -> None:
        wanted = hostile.files[name]["expect"]
        result = open_now(player, hostile.path(name))
        check(wanted == "harmless" or result == {"refused": "failed", "plays": "loaded"}[wanted], f"{result}, but should be {wanted}")
        if result == "loaded":
            check(abs(player.logged("loaded")[0].number("duration") - hostile.followed) > 0.01, "opened the file that it names")
            win32.wait_until(lambda: player.logged("restart") or player.logged("end") or player.logged("failed"), 1)      # some have nothing to show
            time.sleep(play_seconds)
    return step


def references_alone(env: Env):
    """Each as the only file of its own player, the way a double click does it."""
    hostile, problems = Hostile.beside(env.media), []
    names = [name for name in hostile.names("references") if "/http." in name] + ["references/share.m3u", "references/neighbour.ffconcat", "disguised/m3u http.mp4"]
    for name in names:
        with watched(env, hostile, problems, hostile.path(name)) as (player, _):
            try:
                result = player.wait_any("loaded", "failed", timeout=ANSWER_SECONDS, since=0).tag
                check(result == "failed", "was opened")
                player.never("loaded", 0.3)
            except AssertionError as error:
                problems.append(f"{name}: {error}")
    env.note(f"{len(names)} files")
    report(problems)


def references_in_a_playlist(env: Env):
    hostile, problems = Hostile.beside(env.media), []
    names = hostile.names("references", "scripts")
    with watched(env, hostile, problems, *map(hostile.path, names), hostile.good) as (player, _):
        player.wait("play-index", timeout=60, since=0, index=len(names))
        player.wait("restart", timeout=ANSWER_SECONDS, since=0)
        check(len(player.logged("loaded", since=0)) == 1, f"opened {[e.fields.get('file') for e in player.logged('loaded', since=0)]}")
        check(player.logged("playlist", since=0)[-1].number("count") == len(names) + 1, "the playlist has changed")
    env.note(f"{len(names)} files")
    report(problems)


def references_one_after_the_other(env: Env):
    hostile = Hostile.beside(env.media)
    names = hostile.names("references", "disguised", "scripts", "linked", "archives")
    names.remove(ABSURD_INSIDE)
    open_all(env, hostile, names, open_as_media(hostile, play_seconds=0.5))


def has_half_characters(name: str) -> bool:
    return any("\ud800" <= letter <= "\udfff" for letter in name)


def odd_names(env: Env):
    """All but the one with half a character, which the harness cannot drop: see messages_from_other_programs."""
    hostile = Hostile.beside(env.media)
    open_all(env, hostile, [name for name in hostile.names("names") if not has_half_characters(name)], open_as_media(hostile))


def damaged_files(env: Env):
    hostile = Hostile.beside(env.media)
    open_all(env, hostile, hostile.names("damaged"), open_as_media(hostile))


def enormous_files(env: Env):
    hostile = Hostile.beside(env.media)
    open_all(env, hostile, hostile.names("sizes", "bombs"), open_as_media(hostile, play_seconds=0.7))


def subtitles(env: Env):
    """Each beside a copy of the good file with the same name, so it is open before the film starts. The jumps prove
    that the engine still answers and draws."""
    hostile, films = Hostile.beside(env.media), env.work / "films"
    films.mkdir(parents=True)

    def step(player: Player, name: str) -> None:
        subtitle = films / name.replace("/", " ")
        shutil.copy(hostile.path(name), subtitle)
        film = Path(shutil.copy(hostile.good, f"{subtitle}.mp4"))
        subtitle.rename(f"{film.with_suffix('')}{subtitle.suffix}")
        check(open_now(player, film) == "loaded", "the good file was refused")
        player.wait("restart", timeout=ANSWER_SECONDS)
        for key in (VK_RIGHT, VK_LEFT):
            player.press(key)
            player.wait("restart", timeout=ANSWER_SECONDS)
    open_all(env, hostile, hostile.names("subtitles", "disguised", subtitles=True), step, SUBTITLES_MB)


def absurd_subtitles_inside_a_film(env: Env):
    """Nobody checks these before the engine lays them out. The player may end at its memory cap, but then at once and
    without a loss: the settings are there, and the next start plays."""
    hostile, problems = Hostile.beside(env.media), []
    settings = env.work / "player" / "data" / "settings.ini"
    with watched(env, hostile, problems) as (player, guard):
        player.wait("engine-ready", timeout=15, since=0)
        player.press(VK_DOWN)
        volume = player.wait("volume").number("value")
        check(win32.wait_until(settings.exists, 5), "the settings were not saved")
        player.drop([hostile.path(ABSURD_INSIDE)], 100, 100)
        player.wait("loaded", timeout=ANSWER_SECONDS)
        win32.wait_until(lambda: not player.running, 20)            # it needs 10 s on a fast PC
        check_memory(player, guard)
        if player.running:
            player.close(timeout=2)
            env.note("closed by hand")
        else:
            env.note("ended by itself")
    with watched(env, hostile, problems, hostile.good) as (player, _):
        player.wait("restart", timeout=15, since=0)
        player.press(VK_DOWN)
        check(player.wait("volume").number("value") < volume, "the settings are lost")
    report(problems)


# ---------------------------------------------------------------------------------------------------- everything but files

def addresses(hostile: Hostile) -> list[str]:
    """Things that are no files on this PC or on a share."""
    server = f"127.0.0.1:{hostile.port}"
    return [f"http://{server}/x.mp4", f"https://{server}/x.mp4", f"rtsp://{server}/x", f"rtp://{server}", f"udp://{server}", f"tcp://{server}", f"ftp://{server}/x.mp4",
            f"\\\\127.0.0.1@{hostile.port}\\dav\\x.mp4", f"\\\\127.0.0.1@{hostile.port}\\DavWWWRoot\\x.mp4", f"file://{hostile.good.as_posix()}", f"edl://{hostile.good.as_posix()}",
            f"lavf://http://{server}/x.mp4", f"ytdl://{server}", "av://lavfi:testsrc", "av://dshow:video=x", "memory://#EXTM3U", "fd://0", "-", "NUL", "CON", "\\\\.\\pipe\\atom-test",
            "\\\\.\\PhysicalDrive0", "\\\\?\\GLOBALROOT\\Device\\Null", f"{hostile.good}:stream", f"concat:{hostile.good}|{hostile.good}", f"subfile,,start,0,end,0,,:{hostile.good}"]


def addresses_on_the_command_line(env: Env):
    hostile, problems = Hostile.beside(env.media), []
    switches = ["--script=x.lua", "--input-ipc-server=\\\\.\\pipe\\atom-test", "--config-dir=.", f"--stream-record={hostile.marker}", f"--o={hostile.marker}"]
    with watched(env, hostile, problems, arguments=[*addresses(hostile), *switches]) as (player, _):
        player.wait("engine-ready", timeout=15, since=0)
        player.never("loaded", 3)
        play_good_file(player, hostile)
    report(problems)


def messages_from_other_programs(env: Env):
    hostile, problems = Hostile.beside(env.media), []
    good, half = wide(hostile.good), next(filter(has_half_characters, hostile.names("names")))
    odd = {"empty": b"", "one byte": b"C", "only ends": b"\0" * 1001, "half a letter at the end": good + b"x", "half a letter in front": b"x" + good, "half characters": wide(hostile.path(half)),
           "8 MB without an end": b"A\0" * (4 << 20), "a path of 40000 letters": wide("C:\\" + "a" * 40000 + ".mp4"), "deep path": wide("C:\\" + "a\\" * 16000), "climbing": wide("..\\" * 5000 + "x.mp4"),
           "100000 paths": wide(*[f"C:\\missing {i}.mp4" for i in range(100000)]), "noise": bytes(range(256)) * 400}
    with watched(env, hostile, problems) as (player, guard):
        player.wait("engine-ready", timeout=15, since=0)
        send(player, good)
        player.wait("loaded", timeout=ANSWER_SECONDS, since=0)       # this is how it is meant to be used
        for kind in (0, 1, OPEN_FILES + 1, 2 ** 64 - 1):
            player.set_mark()
            send(player, good, kind)
            player.never("load", 0.2)
        for name, data in odd.items():
            try:
                send(player, data)
                play_good_file(player, hostile)
            except AssertionError as error:
                raise AssertionError(f"message '{name}': {error}") from error
        for address in addresses(hostile):
            player.set_mark()
            send(player, wide(address))
            player.never("loaded", 0.2)
        play_good_file(player, hostile)
        check_memory(player, guard)
    report(problems)


def copy_player(exe: Path, home: Path) -> Path:
    shutil.copytree(exe.parent / ENGINE.parent, home / ENGINE.parent)
    return Path(shutil.copy(exe, home))


def plant_dlls(*folders: Path) -> None:
    """Windows' own DLLs, so loading one shows in the list of modules and does nothing else."""
    system = Path(os.environ["SystemRoot"]) / "System32"
    for folder in folders:
        folder.mkdir(parents=True, exist_ok=True)
        for name in PLANTED:
            original = system / f"{name}.dll"
            shutil.copy(original if original.exists() else system / "version.dll", folder / f"{name}.dll")


def planted_dlls_are_not_loaded(env: Env):
    hostile, problems = Hostile.beside(env.media), []
    home = env.work / "copy"
    env.exe = copy_player(env.exe, home)
    plant_dlls(home, home / ENGINE.parent, env.work / "current folder")
    with watched(env, hostile, problems, hostile.good) as (player, guard):
        player.wait("restart", timeout=15, since=0)
        player.press(VK_RIGHT)
        player.wait("restart", timeout=ANSWER_SECONDS)
        check(home / ENGINE in guard.modules, "the list of modules does not even show the engine")
        env.note(f"{len(PLANTED)} names, {len(guard.modules)} modules")
    report(problems)


def planted_dlls_are_not_loaded_by_the_setup(env: Env):
    """A setup usually runs in the folder of downloads, where anything may lie. Only its window opens; nobody presses a button."""
    programs = [path for name in SETUP_PROGRAMS if (path := env.exe.parent / name).exists()]
    if not programs:
        raise Skip(f"no {' or '.join(SETUP_PROGRAMS)} beside {env.exe.name}")
    for original in programs:
        home, around = env.work / original.stem, env.work / f"{original.stem} started here"
        plant_dlls(home, around)
        program = Path(shutil.copy(original, home))
        show = subprocess.STARTUPINFO(dwFlags=subprocess.STARTF_USESHOWWINDOW, wShowWindow=4)        # without activating
        with watch.surroundings(around):
            process = subprocess.Popen([program], startupinfo=show)
            guard = watch.Watch(process)
            try:
                check(win32.wait_until(lambda: win32.process_windows(process.pid), 10), f"{program.name} shows no window")
                time.sleep(1)
                guard.look()
                started = guard.started_programs
            finally:
                process.kill()
                process.wait()
                guard.stop()
        check(program in guard.modules, "the list of modules does not even show the program")
        planted = sorted(str(path) for path in guard.modules if path.is_relative_to(env.work) and path != program)
        check(not planted and not started, f"{program.name} loaded {planted} and started {started} programs")
        env.note(f"{program.stem}: {len(guard.modules)} modules")


def a_changed_engine_is_refused(env: Env):
    hostile, problems = Hostile.beside(env.media), []
    env.exe = copy_player(env.exe, env.work / "copy")
    engine = env.exe.parent / ENGINE
    with open(engine, "r+b") as file:
        file.seek(engine.stat().st_size // 2)
        byte = file.read(1)[0]
        file.seek(-1, 1)
        file.write(bytes([byte ^ 1]))
    with watched(env, hostile, problems, hostile.good) as (player, guard):
        said = win32.wait_until(lambda: player.log_file.exists() and ENGINE_REFUSED in player.log_file.read_text("utf-8", "replace"), ANSWER_SECONDS)
        check(not player.logged("engine-ready", since=0) and not player.logged("loaded", since=0), "the changed engine was used")
        check(engine not in guard.modules, "the changed engine was loaded")
        check(said, f"the log does not say: {ENGINE_REFUSED}")
    report(problems)
