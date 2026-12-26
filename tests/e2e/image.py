"""A captured picture: BGRA bytes, top row first. Enough to sample colours, compare and write PNG files."""
import operator
import struct
import zlib
from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class Image:
    width: int
    height: int
    data: bytes

    def pixel(self, x: int, y: int) -> tuple[int, int, int]:
        i = (y * self.width + x) * 4
        b, g, r = self.data[i:i + 3]
        return r, g, b

    def average(self, x=0, y=0, w=None, h=None, samples=40) -> tuple[float, float, float]:
        """Mean colour of a rectangle, read on a grid of at most samples x samples points."""
        w, h = w or self.width - x, h or self.height - y
        columns = range(x, x + w, max(1, w // samples))
        rows = range(y, y + h, max(1, h // samples))
        points = [self.pixel(px, py) for py in rows for px in columns]
        return tuple(sum(p[c] for p in points) / len(points) for c in range(3))

    def brightness(self, x=0, y=0, w=None, h=None) -> float:
        return sum(self.average(x, y, w, h)) / 3

    def count(self, predicate, x=0, y=0, w=None, h=None, step=1) -> int:
        """How many pixels of a rectangle satisfy predicate(r, g, b)."""
        w, h = w or self.width - x, h or self.height - y
        return sum(predicate(*self.pixel(px, py)) for py in range(y, y + h, step) for px in range(x, x + w, step))

    def crop(self, x: int, y: int, w: int, h: int) -> "Image":
        rows = (self.data[(r * self.width + x) * 4:(r * self.width + x + w) * 4] for r in range(y, y + h))
        return Image(w, h, b"".join(rows))

    def paste(self, other: "Image", x: int, y: int) -> "Image":
        """This picture with another one laid over it."""
        rows = [self.data[r * self.width * 4:(r + 1) * self.width * 4] for r in range(self.height)]
        for r in range(other.height):
            row = rows[y + r]
            rows[y + r] = row[:x * 4] + other.data[r * other.width * 4:(r + 1) * other.width * 4] + row[(x + other.width) * 4:]
        return Image(self.width, self.height, b"".join(rows))

    def difference(self, other: "Image") -> float:
        """Share of pixels that differ visibly, 0..1. Pictures of different size differ completely."""
        if (self.width, self.height) != (other.width, other.height):
            return 1.0
        if self.data == other.data:
            return 0.0
        changed = 0
        for i in range(0, len(self.data), 4):
            a, b = self.data[i:i + 3], other.data[i:i + 3]
            changed += a != b and max(abs(p - q) for p, q in zip(a, b)) > 12
        return changed / (self.width * self.height)

    def other_words(self, other: "Image") -> bool:
        """Whether the text on glass has changed. The blurred picture behind it may change as well, but never by so much."""
        return max(map(abs, map(operator.sub, self.data[1::4], other.data[1::4])), default=0) > 110

    def save(self, path: Path) -> Path:
        rgb = bytearray(self.width * self.height * 3)
        rgb[0::3], rgb[1::3], rgb[2::3] = self.data[2::4], self.data[1::4], self.data[0::4]
        stride = self.width * 3
        raw = b"".join(b"\0" + bytes(rgb[y * stride:(y + 1) * stride]) for y in range(self.height))

        def chunk(tag: bytes, body: bytes) -> bytes:
            return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body))

        header = struct.pack(">IIBBBBB", self.width, self.height, 8, 2, 0, 0, 0)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))
        return path
