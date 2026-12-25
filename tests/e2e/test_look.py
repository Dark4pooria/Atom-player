"""What is new in 2.0: the sign that says what a key has done, bars that come and go, the menu button, the repeat switch, and the ways
of drawing. The film is mostly a black one, so whatever is lit belongs to the player."""
import time
import winreg

import win32
from harness import Place, Player
from image import Image
from support import FPS, Env, check, near
from test_arrow_keys import CLIP, landed, skips_both_ways
from win32 import VK_ESCAPE, VK_LEFT, VK_RIGHT, VK_SPACE

BLACK = "subtitles/no match.mkv"
REST_MS, FADED = 2500, 0.4          # the mouse rests, then the bars go; seconds until they have faded
SIGN_SECONDS = 1.5                  # the sign has left again
SOLID = (0x26, 0x27, 0x2B)          # glass without a blur


def between_the_bars(player: Player) -> Image:
    return player.uncovered()


def text_box(picture: Image) -> Place | None:
    """The rectangle around everything that is as bright as text."""
    lit = [(x, y) for y in range(0, picture.height, 2) for x in range(0, picture.width, 2) if max(picture.pixel(x, y)) > 150]
    if not lit:
        return None
    left, top = (min(at) for at in zip(*lit))
    right, bottom = (max(at) for at in zip(*lit))
    return left, top, right - left, bottom - top


def sign_shows(player: Player, text: str) -> None:
    """The log names the last sign, the screen shows one on the side of its direction, and it leaves."""
    check(win32.wait_until(lambda: (signs := player.logged("sign")) and signs[-1].fields["text"] == text, 1),
          f"signs {[e.fields['text'] for e in player.logged('sign')]}, the last should be {text}")
    box = win32.wait_until(lambda: text_box(between_the_bars(player)), 0.6)
    check(box, f"the sign {text} is not on the screen")
    middle, width = box[0] + box[2] / 2, player.place("picture")[2]
    check(middle > width / 2 if text.startswith("+") else middle < width / 2, f"the sign {text} is on the wrong side: {box} of {width}")
    check(win32.wait_until(lambda: not text_box(between_the_bars(player)), SIGN_SECONDS + 1), f"the sign {text} stays")


def the_sign_adds_up_quick_taps(env: Env):
    """With the bars (paused) and without them (the film runs and the mouse rests). An arrow key does not bring them."""
    for paused in (True, False):
        with env.playing(BLACK) as player:
            if paused:
                player.press(VK_SPACE)
                player.place("play")
            else:
                player.wait("bars", since=0, shown=0)
                time.sleep(FADED)
            player.press(VK_RIGHT)
            sign_shows(player, "+10 s")
            player.taps(VK_RIGHT, 3)
            sign_shows(player, "+30 s")
            player.taps(VK_LEFT, 2)
            sign_shows(player, "\u221220 s")
            if not paused:
                check("play" not in player.places(), "an arrow key brought the bars")


def bars_leave_when_the_mouse_rests_and_come_back(env: Env):
    with env.playing(BLACK) as player:
        player.wait("bars", since=0, shown=0)
        time.sleep(FADED)
        empty = player.screenshot()
        check(empty.brightness() < 1, "something lies over the film although the bars are away")
        _, _, width, height = win32.client_rect(player.main)
        moved = player.now()
        player.move(width / 2, height / 2)
        near(player.wait("bars", shown=1).ms - moved, 0, 200, "ms from the move to the bars")
        for step in range(1, 9):                    # longer than they would stay without it
            time.sleep(0.4)
            player.move(width / 2 + step, height / 2)
            check("play" in player.places(), "the bars left while the mouse moved")
        moved = player.now()
        near(player.wait("bars", shown=0).ms - moved, REST_MS, 300, "ms from the last move until the bars leave")
        check(win32.wait_until(lambda: player.screenshot().data == empty.data, 1), "the bars have left something on the screen")


def bars_stay_while_paused(env: Env):
    with env.playing(BLACK) as player:
        player.wait("bars", since=0, shown=0)
        player.press(VK_SPACE)
        player.wait("bars", timeout=1, shown=1)
        player.never("bars", REST_MS / 1000 + 1, shown=0)
        player.press(VK_SPACE)
        player.wait("bars", timeout=REST_MS / 1000 + 1, shown=0)


def hidden_bars_take_no_click(env: Env):
    """A click where a button was belongs to the video, which does nothing with it."""
    with env.playing(BLACK) as player:
        stop = player.point_in("stop")
        player.wait("bars", since=0, shown=0)
        time.sleep(FADED)
        target, x, y = win32.window_at(player.main, *map(round, stop))
        down, up, _, held = win32.BUTTON_MESSAGES["left"]
        player.set_mark()
        win32.post(target, down, held, win32.point(x, y))       # without a move before it, as a finger does
        win32.post(target, up, 0, win32.point(x, y))
        player.never("view", 0.5)
        player.show_bars()
        player.click_on("stop")
        player.wait("view", library=1)


def the_menu_button_opens_the_whole_menu(env: Env):
    with env.paused(CLIP) as (player, _):
        for mirrored, view in ((1, "video"), (0, "list")):
            if view == "list":
                player.press("L")
                player.wait("view", library=1)
            player.menu("V\nM\n", button="menu")
            player.wait("mirror", h=mirrored)
            check(win32.wait_until(lambda: not player.other_windows(), 1), "the menu is still open")


def chosen_segment(player: Player) -> int:
    """The part of the repeat switch with the brightest ground: its upper left corner, where no letter is."""
    picture = player.screenshot()
    grounds = []
    for index in range(3):
        x, y, width, height = player.place(f"repeat{index}")
        grounds.append(picture.brightness(x + width // 4, y + 2, width // 2, 2))
    check(max(grounds) > sorted(grounds)[1] + 15, f"no part of the repeat switch stands out: {grounds}")
    return grounds.index(max(grounds))


def the_repeat_switch_and_r_agree(env: Env):
    with env.paused(CLIP) as (player, _):
        player.press("L")
        player.wait("view", library=1)
        modes = ((1, "one"), (2, "all"), (0, "off"))
        for by_mouse in (True, False):
            for index, mode in modes:
                player.click_on(f"repeat{index}") if by_mouse else player.press("R")
                player.wait("repeat", mode=mode)
                check(win32.wait_until(lambda: chosen_segment(player) == index, 1), f"the switch shows part {chosen_segment(player)} at repeat {mode}")


def transparency_is_on() -> bool:
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize") as key:
        return bool(winreg.QueryValueEx(key, "EnableTransparency")[0])


def glass_shows_the_film_or_is_solid(env: Env):
    """The empty right half of the title, over a film in all colours."""
    def ground(player: Player) -> Image:
        x, y, width, height = player.place("title")
        return player.screenshot().crop(x + width // 2, y + height // 4, width // 2, height // 2)

    for switches in ((), ("solid",), ("engine-window",)):
        with env.paused(CLIP, switches=switches) as (player, _):
            words = {*env.way, *switches}
            if not words and not transparency_is_on():
                env.note("transparency is off in Windows: no blur here")
                continue
            time.sleep(FADED)                       # a new blur needs a few frames
            seen = ground(player)
            far = max(abs(a - b) for pixel in range(0, seen.width * seen.height, 7) for a, b in zip(seen.pixel(pixel % seen.width, pixel // seen.width), SOLID))
            check(far <= 2 if words else far > 20, f"{' and '.join(words) or 'normal'}: the glass is up to {far} away from its solid colour")


def the_right_one_draws(env: Env):
    """The player shows the engine's picture itself, and only the way out gives the engine a window of its own."""
    for switches in ((), ("engine-window",)):
        with env.playing(CLIP, switches=switches) as player:
            own = "engine-window" in (*env.way, *switches)
            windows = [h for h in win32.child_windows(player.main) if win32.class_name(h) == "mpv" and win32.user32.IsWindowVisible(h)]
            check(bool(windows) == own, f"the engine has {len(windows)} windows on show")
            check(own or not player.logged("drawing", since=0), f"the way out was taken: {player.logged('drawing', since=0)}")
            if own:
                check(win32.client_rect(windows[0]) == win32.client_rect(player.main), "the engine's window does not fill the video view")


def arrow_keys_are_exact_in_every_way_of_drawing(env: Env):
    """In the video view, in the playlist view and in full screen."""
    for switches in (("solid",), ("engine-window",), ("engine-window", "bare")):
        with env.paused(CLIP, switches=switches) as (player, start):
            skips_both_ways(player, start, FPS)
            player.press("L")
            player.wait("view", library=1)
            skips_both_ways(player, start, FPS)
            player.press("F")
            player.wait("fullscreen", on=1)
            skips_both_ways(player, start, FPS)
            player.taps(VK_RIGHT, 3)
            landed(player, start + 30 * FPS)
            player.press(VK_ESCAPE)
            player.wait("fullscreen", on=0)
