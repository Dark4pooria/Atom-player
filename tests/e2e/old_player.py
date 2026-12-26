"""1.0.0 from outside, for measure.py. Its log names no places, so the two that are needed are written down here."""
import win32
from harness import Player
from image import Image

BAR_HEIGHT, TIME_LEFT, TIME_WIDTH = 36, 230, 45         # DIPs, in a window of 800x520 and wider


class OldPlayer(Player):
    def film_window(self) -> int:
        """The engine has a window of its own there."""
        found = [h for h in win32.child_windows(self.main) if win32.class_name(h) == "mpv" and win32.user32.IsWindowVisible(h)]
        if not found:
            raise AssertionError("no visible video window")
        return found[0]

    def video_area(self) -> Image:
        left, top, _, _ = win32.client_rect(self.main)
        x, y, width, height = win32.client_rect(self.film_window())
        return self.screenshot().crop(x - left, y - top, width, height)

    def time_shown(self) -> Image:
        whole, height = self.screenshot(), self.dips(BAR_HEIGHT)
        return whole.crop(self.dips(TIME_LEFT), whole.height - height, self.dips(TIME_WIDTH), height)
