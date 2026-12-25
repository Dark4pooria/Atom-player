"""Makes the pictures of the README. Usage: python tests/e2e/screenshots.py <AtomPlayer.exe> <folder with the films below> <folder for the pictures>

Windows scale 100 %. The window lies on top for a few seconds each time: menus and panels are copied from the screen, and only where the
player's own window is behind them, so nothing else on the screen can get into a picture.
"""
import sys
import tempfile
import time
from pathlib import Path

sys.dont_write_bytecode = True
import win32  # noqa: E402
from harness import Player  # noqa: E402
from image import Image  # noqa: E402
from measure import on_top  # noqa: E402
from win32 import VK_RETURN  # noqa: E402

LAKE, MOON, RAIN = "Evening at the lake.mkv", "Moonrise.mp4", "Rain on the roof.mp3"
FILMS = (LAKE, MOON, "Harbour walk.mov", "Night train to the coast.mp4", "Northern lights, take 2.mp4", "Birdsong.flac", RAIN, "Summer 2026.mp4")
WINDOW = 976, 608           # 960x600 without the frame
ROW, SHADOW, TITLE = 38, 32, 38                         # of the list; around a panel; its first line
EQUALIZER = "[audio]\nequalizer=1\npreamp=-5\nbands=7,6,3,0,-1,1,4,6,7,7\n"         # "Bass and treble"


def go_to(player: Player, part: float) -> None:
    player.show_bars()
    player.click_on("track", across=part)
    player.wait("restart")
    time.sleep(0.5)


def whole(player: Player) -> Image:
    """The window as it is, with the menus and panels that lie over it."""
    time.sleep(0.5)                 # glass needs a moment
    picture = player.screenshot()
    left, top, width, height = win32.client_rect(player.main)
    for popup in reversed(player.other_windows()):
        x, y, w, h = win32.window_rect(popup)
        x, y, right, bottom = max(x, left), max(y, top), min(x + w, left + width), min(y + h, top + height)
        picture = picture.paste(win32.capture_screen(x, y, right - x, bottom - y), x - left, y - top)
    return picture


def panel(player: Player, key: str, shift=False) -> int:
    """Opens an effects panel and moves it over the lower right of the picture."""
    player.press(key, ctrl=True, shift=shift)
    window = player.wait_window()
    left, top, width, height = win32.client_rect(player.main)
    _, _, w, h = win32.window_rect(window)
    win32.show_on_top(window, left + width - w - 20, top + height - h - 70, w, h)
    time.sleep(0.3)
    return window


def main() -> None:
    exe, films, out = map(Path, sys.argv[1:4])

    def player(*names: str, settings: str = "") -> Player:
        folder = Path(tempfile.mkdtemp(prefix="atom-pictures-"))
        if settings:
            (folder / "data").mkdir()
            (folder / "data" / "settings.ini").write_text(settings, encoding="utf-8")
        return Player(exe.resolve(), [(films / name).resolve() for name in names], folder, size=WINDOW)

    def show(p: Player, name: str) -> None:
        print(out / whole(p).save(out / f"{name}.png").name, flush=True)

    def ready(p: Player, part: float) -> None:
        p.wait("restart", timeout=15, since=0)
        on_top(p, WINDOW)
        go_to(p, part)

    with player() as p:
        on_top(p, WINDOW)
        show(p, "start")
    with player(LAKE) as p:
        ready(p, 0.378)
        show(p, "player")
        p.click(360, 90, button="right")
        p.wait_window()
        for key in ("P", VK_RETURN):
            p.press(key)
            time.sleep(0.3)
        show(p, "menu")
    with player(LAKE) as p:
        ready(p, 0.388)
        window = panel(p, "E")
        for line, value in enumerate((20, 11, 32)):
            p.click(SHADOW + 98 + 6 + (value + 100) / 200 * 232, SHADOW + TITLE + 44 + 34 * line + 11, window=window)
        show(p, "video-effects")
    with player(MOON, settings=EQUALIZER) as p:
        ready(p, 0.522)
        panel(p, "E", shift=True)
        show(p, "audio-effects")
    with player(RAIN) as p:
        ready(p, 0.318)
        show(p, "sound")
    with player(*FILMS) as p:
        p.wait("restart", timeout=15, since=0)
        p.press("N")
        ready(p, 0.454)
        p.press("L")
        x, y = p.point_in("row0", across=0.3)
        p.click(x, y + 3 * ROW)
        time.sleep(1.5)
        show(p, "library")
    with player(MOON) as p:
        ready(p, 0.51)
        p.press("B")
        go_to(p, 0.56)
        p.press("B")
        go_to(p, 0.526)
        p.press("F")
        p.wait("fullscreen", on=1)
        time.sleep(1)
        p.show_bars()
        show(p, "fullscreen")


if __name__ == "__main__":
    main()
