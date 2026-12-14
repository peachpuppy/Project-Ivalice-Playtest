"""v0.4.3: the Unit Info page's background layer in tools/make_widescreen_assets.py (decorations).
Authored bytes only (no cartridge): a made-up nc.pak with the background at the game's offsets."""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools'))
import make_widescreen_assets as w  # noqa: E402


def fake_page(bank=10, tile=48, figure=0x3D20, disc=0x55A0):
    art = bytearray(w.PAGE_ART_SIZE)
    entries = [(bank << 12) | tile] * (32 * 32)
    struct.pack_into('<%dH' % len(entries), art, w.PAGE_BG_MAP_AT, *entries)
    struct.pack_into('<H', art, w.PAGE_BG_PALETTES_AT + 12 * 32 + 12 * 2, figure)
    struct.pack_into('<H', art, w.PAGE_BG_PALETTES_AT + 10 * 32 + 7 * 2, disc)
    art[w.PAGE_BG_TILES_AT + 48 * 32] = 0x11
    return bytes(art)


class Background(unittest.TestCase):
    def test_sections_at_the_game_offsets(self):
        art = fake_page()
        tiles, tile_map, palettes = w.unit_info_background(lambda name: art)
        self.assertEqual((len(tiles), len(tile_map), len(palettes)), (32768, 2048, 512))
        self.assertEqual(tile_map, art[w.PAGE_BG_MAP_AT:w.PAGE_BG_MAP_AT + 2048])
        self.assertEqual(tiles[48 * 32], 0x11)

    def test_unexpected_data_is_left_out(self):
        for broken in (fake_page(bank=5), fake_page(tile=1001), fake_page(figure=0x1234), fake_page(disc=0)):
            with self.assertRaises(ValueError):
                w.unit_info_background(lambda name, a=broken: a)
        with self.assertRaises(ValueError):
            w.unit_info_background(lambda name: b'short')
        # optional(): a failed check leaves the section out instead of failing the whole file.
        self.assertIsNone(w.optional('Unit Info background', lambda: w.unit_info_background(lambda name: b'short')))


if __name__ == '__main__':
    unittest.main()
