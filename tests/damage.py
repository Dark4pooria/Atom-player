"""Finds the structure of small media files and damages it the same way every time. Used by make_hostile.py."""
import random
import struct
from dataclasses import dataclass

EXTREMES = (0, 1, 7, 8, 0x7F, 0x80, 0xFFFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFF8, 0xFFFFFFFF)
WIDTH, HEIGHT = 176, 144                # of every clip that gets damaged
SIZES = ((0, 0), (1, 1), (65535, 65535), (65535, 1), (3, 65533), (16383, 16383), (32768, 2), (177, 145))


@dataclass(frozen=True)
class Field:
    """A number in a file that says how long or how many."""
    at: int
    length: int
    order: str = "big"
    ebml: bool = False


# ---------------------------------------------------------------------------------------------------- structure

MP4_FOLDERS = {b"moov", b"trak", b"mdia", b"minf", b"stbl", b"dinf", b"udta", b"edts", b"moof", b"traf", b"mvex"}
MP4_TABLES = {b"stts", b"stsc", b"stco", b"co64", b"ctts", b"stss", b"stsd", b"dref", b"elst", b"trun", b"sbgp", b"sgpd"}


def boxes(data: bytes, start: int = 0, end: int | None = None):
    """(type, start, end) of every MP4 box, parents first."""
    end = len(data) if end is None else end
    while start + 8 <= end:
        size = int.from_bytes(data[start:start + 4], "big")
        kind = data[start + 4:start + 8]
        stop = start + size if size >= 8 else end
        if stop > end:
            return
        yield kind, start, stop
        if kind in MP4_FOLDERS:
            yield from boxes(data, start + 8, stop)
        start = stop


def mp4_fields(data: bytes) -> list[Field]:
    fields = []
    for kind, start, _ in boxes(data):
        fields.append(Field(start, 4))
        if kind in MP4_TABLES:
            fields.append(Field(start + 12, 4))
        if kind == b"stsz":
            fields += [Field(start + 12, 4), Field(start + 16, 4)]
    return fields


EBML_FOLDERS = {0x1A45DFA3, 0x18538067, 0x114D9B74, 0x4DBB, 0x1549A966, 0x1654AE6B, 0xAE, 0xE0, 0xE1, 0x1F43B675, 0xA0, 0x1C53BB6B, 0xBB, 0xB7,
                0x1941A469, 0x61A7, 0x1254C367, 0x7373, 0x67C8, 0x6D80, 0x6240, 0x5034}


@dataclass(frozen=True)
class Element:
    id: int
    start: int
    size_at: int
    body: int
    end: int


def vint(data: bytes, at: int, keep_marker: bool) -> tuple[int, int]:
    """An EBML number and its length in bytes. (0, 0) if there is none."""
    if at >= len(data) or data[at] == 0:
        return 0, 0
    length = 9 - data[at].bit_length()
    value = int.from_bytes(data[at:at + length], "big")
    return (value if keep_marker else value & ((1 << 7 * length) - 1)), length


def elements(data: bytes, start: int = 0, end: int | None = None):
    """Every Matroska element, parents first."""
    end = len(data) if end is None else end
    while start < end:
        name, name_length = vint(data, start, True)
        size, size_length = vint(data, start + name_length, False)
        body = start + name_length + size_length
        if not name_length or not size_length:
            return
        stop = min(end, body + size)
        yield Element(name, start, start + name_length, body, stop)
        if name in EBML_FOLDERS:
            yield from elements(data, body, stop)
        start = stop


def element(name: int, body: bytes) -> bytes:
    return name.to_bytes((name.bit_length() + 7) // 8, "big") + (1 << 56 | len(body)).to_bytes(8, "big") + body


def riff_fields(data: bytes, start: int = 0, end: int | None = None) -> list[Field]:
    end = len(data) if end is None else end
    fields = []
    while start + 8 <= end:
        size = int.from_bytes(data[start + 4:start + 8], "little")
        fields.append(Field(start + 4, 4, "little"))
        if data[start:start + 4] in (b"RIFF", b"LIST"):
            fields += riff_fields(data, start + 12, min(end, start + 8 + size))
        start += 8 + size + size % 2
    return fields


def size_fields(data: bytes) -> list[Field]:
    """Length and count fields where the format is known, else every aligned number near the start."""
    if data[4:8] in (b"ftyp", b"wide", b"moov", b"mdat"):
        return mp4_fields(data)
    if data.startswith(b"\x1a\x45\xdf\xa3"):
        return [Field(e.size_at, e.body - e.size_at, ebml=True) for e in elements(data)]
    if data.startswith(b"RIFF"):
        return riff_fields(data)
    return [Field(at, 4, order) for at in range(4, min(len(data) - 4, 1024), 2) for order in ("big", "little")]


# ---------------------------------------------------------------------------------------------------- damage

def flipped(data: bytearray, dice: random.Random) -> None:
    """About two changed bits in every thousand bytes."""
    for _ in range(max(4, len(data) // 500)):
        data[dice.randrange(len(data))] ^= 1 << dice.randrange(8)


def header_noise(data: bytearray, dice: random.Random) -> None:
    for _ in range(12):
        data[dice.randrange(4, min(len(data), 1500))] = dice.choice((0, 1, 0x7F, 0x80, 0xFF, dice.randrange(256)))


def cut(data: bytearray, dice: random.Random) -> None:
    """Three blocks and often the end are missing."""
    for _ in range(3):
        at = dice.randrange(len(data))
        del data[at:at + dice.randrange(1, max(2, len(data) // 12))]
    if dice.random() < 0.5:
        del data[dice.randrange(len(data) // 2, len(data)):]


def duplicated(data: bytearray, dice: random.Random) -> None:
    for _ in range(4):
        at = dice.randrange(len(data))
        block = data[at:at + dice.randrange(1, max(2, len(data) // 10))]
        target = dice.randrange(len(data))
        data[target:target] = block * dice.randrange(1, 4)


def absurd_sizes(data: bytearray, dice: random.Random) -> None:
    fields = size_fields(bytes(data))
    for field in dice.sample(fields, min(len(fields), 3)):
        value = dice.choice(EXTREMES)
        if field.ebml:
            room = 7 * field.length
            number = 1 << room | min(value, (1 << room) - 1)        # all ones: "unknown size"
        else:
            number = value & ((1 << 8 * field.length) - 1)
        data[field.at:field.at + field.length] = number.to_bytes(field.length, field.order)


def resize(data: bytearray, new: tuple[int, int], old: tuple[int, int] = (WIDTH, HEIGHT)) -> bool:
    """Writes another picture size wherever the container stores the real one as plain numbers. The pictures stay as they are."""
    (width, height), found = new, False
    for layout in (">HH", "<HH", ">II", "<II"):
        before, real = bytes(data), struct.pack(layout, *old)
        data[:] = before.replace(real, struct.pack(layout, width, height))
        found |= real in before
    if data.startswith(b"\x1a\x45\xdf\xa3"):
        for e in list(elements(bytes(data))):
            if e.id in (0xB0, 0xBA, 0x54B0, 0x54BA) and e.end > e.body:     # stored and shown width and height
                value = width if e.id in (0xB0, 0x54B0) else height
                data[e.body:e.end] = (value & ((1 << 8 * (e.end - e.body)) - 1)).to_bytes(e.end - e.body, "big")
                found = True
    return found


def absurd_dimensions(data: bytearray, dice: random.Random) -> None:
    if not resize(data, dice.choice(SIZES)):
        header_noise(data, dice)        # raw streams store it in compressed form only


KINDS = {"flipped": flipped, "header": header_noise, "cut": cut, "duplicated": duplicated, "sizes": absurd_sizes, "dimensions": absurd_dimensions}


def damaged(data: bytes, kind: str, seed: str) -> bytes:
    """The same damage for the same seed, on every PC."""
    copy = bytearray(data)
    KINDS[kind](copy, random.Random(seed))
    return bytes(copy)
