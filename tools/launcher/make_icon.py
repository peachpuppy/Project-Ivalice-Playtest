"""Draw the Project Ivalice program icon (tools/launcher/ivalice.ico) from simple shapes.

Original art made for this project (no game graphics): a deep-blue rounded tile with a
gold-rimmed pale crystal. Pure Python (zlib only), so every PC draws the exact same file.
Setup and tools/build_game_portable.py run it when the icon is missing (the .ico itself is
not kept in the repo):
    python tools/launcher/make_icon.py
Copyright (C) 2026 Project Ivalice contributors. SPDX-License-Identifier: GPL-3.0-or-later
"""
import struct
import zlib
from pathlib import Path

SIZES = (256, 48, 32, 16)
SS = 4  # supersampling per axis


def inside_round_rect(x, y, r):
    """Unit square [0,1] with corner radius r."""
    cx = min(max(x, r), 1 - r)
    cy = min(max(y, r), 1 - r)
    return (x - cx) ** 2 + (y - cy) ** 2 <= r * r and 0 <= x <= 1 and 0 <= y <= 1


def diamond(x, y, cx, cy, w, h):
    return abs(x - cx) / w + abs(y - cy) / h <= 1


def shade(x, y):
    """Colour (r, g, b, a) at a point of the unit square, or None for transparent."""
    if not inside_round_rect(x, y, 0.18):
        return None
    # background: deep blue, slightly lighter at the top
    t = y
    bg = (int(22 + 18 * (1 - t)), int(40 + 30 * (1 - t)), int(92 + 50 * (1 - t)), 255)
    # thin gold frame just inside the tile edge
    if not inside_round_rect((x - 0.05) / 0.9, (y - 0.05) / 0.9, 0.15):
        return (196, 160, 72, 255)
    cx, cy, w, h = 0.5, 0.5, 0.26, 0.40
    if diamond(x, y, cx, cy, w + 0.045, h + 0.06):
        if not diamond(x, y, cx, cy, w, h):
            return (226, 190, 92, 255)  # gold rim
        # crystal facets: left half lighter, right half cooler
        if x < cx:
            return (236, 244, 255, 255) if y < cy else (176, 208, 244, 255)
        return (200, 226, 252, 255) if y < cy else (128, 172, 228, 255)
    return bg


def render(size):
    rows = []
    for py in range(size):
        row = bytearray([0])  # PNG filter byte
        for px in range(size):
            acc = [0, 0, 0, 0]
            for sy in range(SS):
                for sx in range(SS):
                    c = shade((px + (sx + 0.5) / SS) / size, (py + (sy + 0.5) / SS) / size)
                    if c:
                        for i in range(3):
                            acc[i] += c[i] * c[3]
                        acc[3] += c[3]
            n = SS * SS
            a = acc[3] / n
            if acc[3]:
                row += bytes(int(acc[i] / acc[3] + 0.5) for i in range(3)) + bytes([int(a + 0.5)])
            else:
                row += b'\0\0\0\0'
        rows.append(bytes(row))
    return png(size, b''.join(rows))


def png(size, raw):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', size, size, 8, 6, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def main():
    images = [render(s) for s in SIZES]
    out = bytearray(struct.pack('<HHH', 0, 1, len(images)))
    offset = 6 + 16 * len(images)
    for size, data in zip(SIZES, images):
        out += struct.pack('<BBBBHHII', size % 256, size % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    for data in images:
        out += data
    path = Path(__file__).with_name('ivalice.ico')
    path.write_bytes(bytes(out))
    print(path, len(out), 'bytes')


if __name__ == '__main__':
    main()
