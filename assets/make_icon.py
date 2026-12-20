"""Draws the Atom Player icons: atom.ico, atom-256.png and atom-file.ico (for media files in Explorer).

    python assets/make_icon.py [output folder]

Needs only Python. Every size is drawn on its own from distance fields, so small ones stay crisp.
All coordinates are fractions of the icon, from -0.5 to 0.5 with y pointing down.
"""
import math
import struct
import sys
import zlib
from pathlib import Path

SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]
SUBSAMPLES = 4          # per axis


# --- Distance fields: negative inside, in fractions of the icon ---

def rounded_box(x, y, half_w, half_h, radius):
    qx, qy = abs(x) - half_w + radius, abs(y) - half_h + radius
    return math.hypot(max(qx, 0), max(qy, 0)) + min(max(qx, qy), 0) - radius


def ellipse_line(x, y, angle, a, b, width):
    c, s = math.cos(angle), math.sin(angle)
    u, v = x * c + y * s, y * c - x * s
    q = math.hypot(u / a, v / b)
    if q < 1e-6:
        return b
    slope = math.hypot(u / (a * a), v / (b * b)) / q
    return abs(q - 1) / slope - width / 2


def triangle(x, y, size, radius):
    """Equilateral, pointing right, centred on its centroid. `size` is centroid to corner, before rounding."""
    inner = size - 2 * radius
    corners = [(inner * math.cos(t), inner * math.sin(t)) for t in (0, 2 * math.pi / 3, 4 * math.pi / 3)]
    nearest, inside = 9.0, True
    for (ax, ay), (bx, by) in zip(corners, corners[1:] + corners[:1]):
        ex, ey, px, py = bx - ax, by - ay, x - ax, y - ay
        t = min(max((px * ex + py * ey) / (ex * ex + ey * ey), 0), 1)
        nearest = min(nearest, math.hypot(px - ex * t, py - ey * t))
        inside = inside and ex * py - ey * px >= 0
    return (-nearest if inside else nearest) - radius


# --- Paint: (r, g, b, a) with 0..1 values, straight alpha ---

def grey(value, alpha=1.0):
    return (value / 255, value / 255, value / 255, alpha)


def mix(a, b, t):
    t = min(max(t, 0), 1)
    return tuple(p + (q - p) * t for p, q in zip(a, b))


def over(below, paint, coverage):
    alpha = paint[3] * min(max(coverage, 0), 1)
    if alpha <= 0:
        return below
    total = alpha + below[3] * (1 - alpha)
    return tuple((p * alpha + b * below[3] * (1 - alpha)) / total for p, b in zip(paint[:3], below[:3])) + (total,)


def snap(value, size):
    """Moves an edge onto the pixel grid."""
    return round(value * size) / size


def cover(distance, pixel):
    return 0.5 - distance / pixel * SUBSAMPLES          # antialiased once more inside each sample


def play(x, y, pixel, size, corner, rounding):
    """Distance to the play triangle, its left edge on the pixel grid."""
    left = -corner / 2
    return triangle(x - snap(left, size) + left, y, corner + rounding, rounding)


def atom(x, y, pixel, size):
    """The badge, `size` pixels wide."""
    if size <= 24:                                      # no room for three orbits: one, with the nucleus in front
        half, corner, nucleus, rounding = 0.5, 0.2, 0.25, 0.02
        orbits, reach, narrow, line, gap = [-math.pi / 6], 0.40, 0.17, 1.15 / size, 1.3 / size
    elif size <= 48:
        half, corner, nucleus, rounding = 0.5, 0.2, 0.15, 0.016
        orbits, reach, narrow, line, gap = [0, math.pi / 3, 2 * math.pi / 3], 0.42, 0.185, 1.1 / size, 0.02
    else:
        half, corner, nucleus, rounding = snap(0.47, size), 0.205, 0.137, 0.016
        orbits, reach, narrow, line, gap = [0, math.pi / 3, 2 * math.pi / 3], 0.39, 0.17, max(0.0155, 1.2 / size), 0.02

    box = rounded_box(x, y, half, half, corner)
    if box > pixel:
        return (0, 0, 0, 0)
    height = (y + half) / (2 * half)
    body = mix(grey(0x3A), grey(0x11), height)
    color = over((0, 0, 0, 0), body, cover(box, pixel))
    rim = max(pixel, 0.006)                             # a faint light rim keeps it visible on a black taskbar
    color = over(color, grey(0xFF, 0.30 - 0.14 * height), cover(abs(box + rim / 2) - rim / 2, pixel))

    nucleus_edge = play(x, y, pixel, size, nucleus, rounding)
    for angle in orbits:
        ring = ellipse_line(x, y, angle, reach, narrow, line)
        color = over(color, grey(0xC9), min(cover(ring, pixel), cover(gap - nucleus_edge, pixel)))
    if size >= 64:
        for angle, at in zip(orbits, (0.5, 0.5 + math.pi, 0.5)):           # evenly around the nucleus
            u, v = reach * math.cos(at), narrow * math.sin(at)
            away = math.hypot(x - u * math.cos(angle) + v * math.sin(angle), y - u * math.sin(angle) - v * math.cos(angle))
            color = over(color, body, cover(away - 0.042, pixel))
            color = over(color, grey(0xF4), cover(away - 0.027, pixel))
    return over(color, grey(0xFF), cover(nucleus_edge, pixel))


def media_file(x, y, pixel, size):
    """A sheet of paper with a folded corner, carrying the badge (only a dark nucleus when tiny)."""
    half_w, half_h, fold = snap(0.375, size), snap(0.47, size), snap(0.2, size)
    cut = ((x - half_w) - (y + half_h) + fold) / math.sqrt(2)                   # the line that takes the corner off
    sheet = max(rounded_box(x, y, half_w, half_h, 0.03), cut)
    color = over((0, 0, 0, 0), mix(grey(0xF6), grey(0xD2), y + 0.5), cover(sheet, pixel))
    flap = max(cut, half_w - fold - x, y + half_h - fold)
    color = over(color, grey(0xA8), min(cover(flap, pixel), cover(sheet, pixel)))
    rim = max(pixel, 0.007)
    color = over(color, grey(0x70), cover(abs(sheet + rim / 2) - rim / 2, pixel))

    if size <= 24:
        return over(color, grey(0x26), cover(play(x, y - 2 / size, pixel, size, 0.26, 0.015), pixel))
    badge_size = 2 * round(0.31 * size)
    scale, down = badge_size / size, snap(0.09, size)
    badge = atom(x / scale, (y - down) / scale, pixel / scale, badge_size)
    return over(color, badge[:3] + (1,), badge[3])


def draw(shape, size):
    """RGBA bytes, rows from the top."""
    pixel, out = 1 / size, bytearray()
    steps = [(i + 0.5) / SUBSAMPLES for i in range(SUBSAMPLES)]
    for row in range(size):
        for column in range(size):
            red = green = blue = alpha = 0.0
            for dy in steps:
                for dx in steps:
                    r, g, b, a = shape((column + dx) * pixel - 0.5, (row + dy) * pixel - 0.5, pixel, size)
                    red, green, blue, alpha = red + r * a, green + g * a, blue + b * a, alpha + a
            if alpha > 0:
                out += bytes(round(255 * c / alpha) for c in (red, green, blue)) + bytes([round(255 * alpha / len(steps) ** 2)])
            else:
                out += bytes(4)
    return bytes(out)


# --- Files ---

def png(size, rgba):
    def chunk(tag, data):
        return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data))
    rows = b''.join(b'\0' + rgba[y * size * 4:(y + 1) * size * 4] for y in range(size))
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', size, size, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(rows, 9)) + chunk(b'IEND', b'')


def bitmap(size, rgba):
    """The classic icon format: BGRA from the bottom up, then a 1-bit mask."""
    header = struct.pack('<IiiHHIIiiII', 40, size, size * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    pixels, mask = bytearray(), bytearray()
    for y in reversed(range(size)):
        row = rgba[y * size * 4:(y + 1) * size * 4]
        for x in range(size):
            r, g, b, a = row[x * 4:x * 4 + 4]
            pixels += bytes((b, g, r, a))
        bits = ''.join('1' if row[x * 4 + 3] == 0 else '0' for x in range(size)).ljust((size + 31) // 32 * 32, '0')
        mask += int(bits, 2).to_bytes(len(bits) // 8, 'big')
    return header + bytes(pixels) + bytes(mask)


def ico(images):
    entries, data, offset = b'', b'', 6 + 16 * len(images)
    for size, rgba in images:
        body = png(size, rgba) if size >= 128 else bitmap(size, rgba)
        entries += struct.pack('<BBBBHHII', size % 256, size % 256, 0, 0, 1, 32, len(body), offset + len(data))
        data += body
    return struct.pack('<HHH', 0, 1, len(images)) + entries + data


def main():
    folder = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).parent
    badge = [(size, draw(atom, size)) for size in SIZES]
    sheet = [(size, draw(media_file, size)) for size in SIZES]
    (folder / 'atom.ico').write_bytes(ico(badge))
    (folder / 'atom-file.ico').write_bytes(ico(sheet))
    (folder / 'atom-256.png').write_bytes(png(*badge[-1]))


if __name__ == '__main__':
    main()
