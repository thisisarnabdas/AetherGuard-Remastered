#!/usr/bin/env python3
"""Generate Android launcher icons + assets/aetherguard-512.png from
assets/aetherguard.svg, using only the Python standard library.

The shield path in the SVG is flattened (cubic segments subdivided),
rasterised with 3x3 supersampling, filled with the same vertical violet
gradient, and the white keyhole shapes are drawn on top. Re-run after
changing the SVG:

    python3 scripts/generate-android-icons.py
"""

import re
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SVG = ROOT / "assets" / "aetherguard.svg"

BG = (13, 13, 23)            # Theme.bg #0d0d17
TOP = (0x8B, 0x7C, 0xFF)     # gradient start #8b7cff
BOTTOM = (0x3B, 0x2F, 0xB8)  # gradient end   #3b2fb8
WHITE = (0xF4, 0xF2, 0xFF)

KEYHOLE = [
    (116, 122), (140, 122), (148, 168), (149, 176),
    (144, 182), (120, 182), (112, 176), (108, 168),
]


def flatten_shield(path_d):
    tokens = re.findall(r"[MLVHCZ]|-?\d+(?:\.\d+)?", path_d)
    pts = []
    cmd = None
    nums = []
    i = 0

    def take(n):
        nonlocal i
        vals = [float(tokens[i + k]) for k in range(n)]
        i += n
        return vals

    while i < len(tokens):
        tok = tokens[i]
        if tok.isalpha():
            cmd = tok
            i += 1
            if cmd == "Z":
                break
            continue
        if cmd == "M":
            x, y = take(2)
            pts.append((x, y))
            cmd = "L"
        elif cmd == "L":
            x, y = take(2)
            pts.append((x, y))
        elif cmd == "V":
            (y,) = take(1)
            pts.append((pts[-1][0], y))
        elif cmd == "H":
            (x,) = take(1)
            pts.append((x, pts[-1][1]))
        elif cmd == "C":
            x1, y1, x2, y2, x3, y3 = take(6)
            x0, y0 = pts[-1]
            for s in range(1, 25):
                t = s / 24.0
                mt = 1.0 - t
                x = mt**3 * x0 + 3 * mt * mt * t * x1 + 3 * mt * t * t * x2 + t**3 * x3
                y = mt**3 * y0 + 3 * mt * mt * t * y1 + 3 * mt * t * t * y2 + t**3 * y3
                pts.append((x, y))
        else:  # pragma: no cover - svg uses only the commands above
            raise ValueError(f"unsupported SVG command {cmd!r}")
    return pts


def inside(px, py, poly):
    inside_ = False
    j = len(poly) - 1
    for i in range(len(poly)):
        xi, yi = poly[i]
        xj, yj = poly[j]
        if (yi > py) != (yj > py) and px < (xj - xi) * (py - yi) / (yj - yi) + xi:
            inside_ = not inside_
        j = i
    return inside_


def sample(x, y, poly):
    if (x - 128) ** 2 + (y - 104) ** 2 <= 26 ** 2 or inside(x, y, KEYHOLE):
        return WHITE
    if inside(x, y, poly):
        t = max(0.0, min(1.0, (y - 12) / (244 - 12)))
        return tuple(round(TOP[c] + (BOTTOM[c] - TOP[c]) * t) for c in range(3))
    return BG


def render(poly, size, samples=3):
    pixels = bytearray()
    for row in range(size):
        pixels.append(0)  # PNG filter type: none
        for col in range(size):
            r = g = b = 0
            for sy in range(samples):
                for sx in range(samples):
                    x = (col + (sx + 0.5) / samples) / size * 256.0
                    y = (row + (sy + 0.5) / samples) / size * 256.0
                    cr, cg, cb = sample(x, y, poly)
                    r += cr
                    g += cg
                    b += cb
            n = samples * samples
            pixels += bytes((r // n, g // n, b // n, 255))
    return bytes(pixels)


def write_png(path, size, raw):
    def chunk(tag, data):
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    ihdr = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    png = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", ihdr)
           + chunk(b"IDAT", zlib.compress(raw, 9))
           + chunk(b"IEND", b""))
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)
    print(f"wrote {path} ({size}x{size})")


def main():
    svg = SVG.read_text(encoding="utf-8")
    match = re.search(r'<path[^>]*\bd="([^"]+)"', svg)
    poly = flatten_shield(match.group(1))

    write_png(ROOT / "assets" / "aetherguard-512.png", 512, render(poly, 512))
    densities = {
        "mipmap-mdpi": 48,
        "mipmap-hdpi": 72,
        "mipmap-xhdpi": 96,
        "mipmap-xxhdpi": 144,
        "mipmap-xxxhdpi": 192,
    }
    for folder, size in densities.items():
        write_png(ROOT / "android" / "res" / folder / "ic_launcher.png",
                  size, render(poly, size))


if __name__ == "__main__":
    main()
