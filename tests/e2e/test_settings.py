"""An update from 1.0.0 keeps what the user has chosen."""
import configparser
import shutil
from pathlib import Path

import win32
from harness import Player
from support import Env, Skip, check
from win32 import VK_UP

WRITTEN_BY_1_0_0 = Path(__file__).resolve().parents[1] / "data" / "v1" / "settings.ini"
PLACE = (170, 130, 1040, 660)       # of the window: x, y, width, height
STARTS_ITSELF = ("last_check",)     # what an update check writes down, not a choice


def values(file: Path) -> dict[str, dict[str, str]]:
    ini = configparser.ConfigParser(interpolation=None)
    ini.read(file, encoding="utf-8")
    return {section: {k: v for k, v in ini[section].items() if k not in STARTS_ITSELF} for section in ini.sections()}


def settings_of_1_0_0_are_kept(env: Env):
    """Volume, equalizer, place of the window and the switch for updates: 1.0.0 changes and stores them, then this version takes over."""
    if not env.old:
        raise Skip("no 1.0.0 to compare with: --old <AtomPlayer.exe>")
    folder = env.work / "update"
    file = folder / "data" / "settings.ini"
    file.parent.mkdir(parents=True)
    shutil.copy(WRITTEN_BY_1_0_0, file)
    with Player(env.old, folder=folder) as old:
        old.press(VK_UP)
        volume = old.wait("volume").number("value")
        win32.place(old.main, *PLACE)
        check(win32.wait_until(lambda: win32.window_rect(old.main) == PLACE, 2), "1.0.0 cannot be moved")
        check(old.close() == 0, "1.0.0 did not exit cleanly")
    stored = values(file)
    check(float(stored["audio"]["volume"]) == volume and stored["audio"]["equalizer"] == "1" and stored["updates"]["auto"] == "0", f"1.0.0 has stored {stored}")

    with Player(env.exe, folder=folder, switches=env.way, aside=False) as new:
        shown = win32.window_rect(new.main)
        check(shown == PLACE, f"the window opens at {shown}, 1.0.0 left it at {PLACE}")
        new.press(VK_UP)
        check(new.wait("volume").number("value") == volume + 5, "the volume of 1.0.0 is lost")
        check(new.close() == 0, "the player did not exit cleanly")
    kept = values(file)
    stored["audio"]["volume"] = kept["audio"]["volume"]
    lost = {f"{section}.{name}": (value, kept.get(section, {}).get(name)) for section in stored for name, value in stored[section].items()
            if kept.get(section, {}).get(name) != value}
    check(not lost, f"changed by the new version: {lost}")
