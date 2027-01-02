"""Private Setup's map reader, with a made-up background split into six pieces. No cartridge required."""
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import make_widescreen_assets as assets  # noqa: E402


def archive(files, name, number, data):
    base = 'map/rom/' + name
    prefix_bytes = 16
    record = ((len(data) // 4) << 27) | ((prefix_bytes // 4) << 3)
    files[base + '.idx'] = bytes(4 + 6 * number) + record.to_bytes(6, 'little')
    files[base + '.dat'] = bytes(prefix_bytes) + data


def make_parts():
    # Three columns and two rows, deliberately out of order. Exchange the top and bottom halves.
    parts = bytearray()
    for left, right in [(112, 256), (-16, 32), (32, 112)]:
        for top in [96, 0]:
            part = bytearray(60)
            struct.pack_into('<5h', part, 0, 400 + left, 160 + top, 0, 0, 96 - top)
            struct.pack_into('<2h', part, 24, 400 + right, 160 + top + 96)
            parts.extend(part)
    return parts


class MenuWood(unittest.TestCase):
    def setUp(self):
        self.texture = bytes((x + y) % 256 for y in range(192) for x in range(256))
        self.parts = make_parts()

    def test_whole_picture_and_palette(self):
        files = {}
        palette = bytes(range(256)) * 2
        header = b'MapData ' + bytes(24)
        chunk = struct.pack('<4sIHH', b'PRTS', len(self.parts) + 12, 6, 0)
        archive(files, 'MapData', 85, header + chunk + self.parts)
        archive(files, 'TexData', 85, self.texture)
        archive(files, 'PlttData', 134, palette)
        rows = []
        for y in range(192):
            first = (y + 96) % 192 * 256
            row = self.texture[first:first + 256]
            rows.append(row[16:48] + row[:80] + row[:144])
        self.assertEqual(assets.menu_wood(files.__getitem__), palette + b''.join(rows))
        files['map/rom/TexData.dat'] = self.texture
        with self.assertRaises(ValueError):
            assets.menu_wood(files.__getitem__)

    def test_missing_part_gap_overlap_and_short_texture(self):
        for start in (111, 113):
            struct.pack_into('<h', self.parts, 0, 400 + start)
            with self.assertRaises(ValueError):
                assets.wood_indices(self.parts, self.texture)
        with self.assertRaises(ValueError):
            assets.wood_indices(make_parts()[:-60], self.texture)
        with self.assertRaises(ValueError):
            assets.wood_indices(make_parts(), self.texture[:-1])


if __name__ == '__main__':
    unittest.main()
