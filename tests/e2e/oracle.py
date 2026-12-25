"""Tells which frame of a test clip is on screen, from pixels alone.

make_media.py draws the frame number into every frame as a row of 32 black or white cells across the full width:
guard 1010 | 16 bit number | 8 bit checksum | guard 0011. The row sits just below the middle, clear of on-screen
messages (top) and subtitles (bottom). Because it is off-centre and its guards differ, it also tells how the player
turned or mirrored the picture.
"""
from dataclasses import dataclass

from image import Image

CELLS = 32
STRIP_TOP, STRIP_HEIGHT = 5 / 9, 1 / 9      # fractions of the picture height
START, END = (1, 0, 1, 0), (0, 0, 1, 1)
MIN_CONTRAST = 60


def checksum(number: int) -> int:
    return (number * 157 + 101) % 251


def encode(number: int) -> list[int]:
    """The 32 cells of one frame, 1 = white."""
    word = (number & 0xFFFF) << 8 | checksum(number & 0xFFFF)
    return [*START, *((word >> (23 - i)) & 1 for i in range(24)), *END]


@dataclass(frozen=True)
class Reading:
    frame: int
    rotation: int       # degrees clockwise
    mirrored: bool      # left-right flip, applied after the rotation


def _place(u: float, v: float, rotation: int, mirrored: bool) -> tuple[float, float]:
    """Where a point of the source picture ends up on screen. Everything in 0..1."""
    x, y = {0: (u, v), 90: (1 - v, u), 180: (1 - u, 1 - v), 270: (v, 1 - u)}[rotation]
    return (1 - x if mirrored else x), y


def _decode(picture: Image, rotation: int, mirrored: bool) -> int | None:
    v = STRIP_TOP + STRIP_HEIGHT / 2
    levels = []
    for cell in range(CELLS):
        x, y = _place((cell + 0.5) / CELLS, v, rotation, mirrored)
        levels.append(picture.brightness(min(int(x * picture.width), picture.width - 2),
                                         min(int(y * picture.height), picture.height - 2), 2, 2))
    return number(levels)


def number(levels: list[float]) -> int | None:
    """What the brightness of the 32 cells says."""
    guards = list(zip(levels[:4] + levels[-4:], START + END))
    white = min(level for level, bit in guards if bit)
    black = max(level for level, bit in guards if not bit)
    if white - black < MIN_CONTRAST:
        return None
    middle = (white + black) / 2
    word = 0
    for level in levels[4:28]:
        word = word << 1 | (level > middle)
    frame = word >> 8
    return frame if checksum(frame) == word & 0xFF else None


def read(picture: Image) -> Reading | None:
    """picture: exactly the area the video fills. None if there is no readable code."""
    for mirrored in (False, True):
        for rotation in (0, 90, 180, 270):
            frame = _decode(picture, rotation, mirrored)
            if frame is not None:
                return Reading(frame, rotation, mirrored)
    return None
