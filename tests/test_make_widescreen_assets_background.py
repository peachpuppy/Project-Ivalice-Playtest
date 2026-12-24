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

    def test_mvp_plate_of_another_language(self):
        def page(letters, shift=0, size=0, rim=0xF, ink=0x49A0):
            art = bytearray(w.PAGE_ART_SIZE + size)
            for column in range(4):  # map row 22, columns 12..15: tiles 60..63 of palette bank 10
                struct.pack_into('<H', art, w.PAGE_BG_MAP_AT + shift + 2 * (22 * 32 + 12 + column), 10 << 12 | 60 + column)
                at = w.PAGE_BG_TILES_AT + shift + (60 + column) * 32
                art[at:at + 32] = bytes([rim * 17]) * 32
            for x, y in letters:
                at = w.PAGE_BG_TILES_AT + shift + (60 + (x + 2) // 8) * 32 + y * 4 + (x + 2) % 8 // 2
                art[at] = art[at] & 0x0F | 0xB0 if (x + 2) & 1 else art[at] & 0xF0 | 0x0B
            struct.pack_into('<H', art, w.PAGE_BG_PALETTES_AT + shift + 2 * (10 * 16 + 11), ink)
            return bytes(art)
        english, other = page([(3, 2), (5, 4)]), page([(4, 3)], 32, 192)
        pages = lambda o: (lambda name: english if name == w.PAGE_ART else o)
        plate = w.mvp_plate(pages(other), 3)
        self.assertEqual(len(plate), 26 * 8)
        self.assertEqual([i for i, k in enumerate(plate) if k != 10 * 16 + 15], [3 * 26 + 4])
        self.assertEqual(plate[3 * 26 + 4], 10 * 16 + 11)
        for broken in (page([(3, 2), (5, 4)], 32, 192), page([(4, 3)], 0, 192), page([(4, 3)], 32),
                       page([(0, 3)], 32, 192), page([(4, 3)], 32, 192, ink=0x1234)):
            with self.assertRaises(ValueError):
                w.mvp_plate(pages(broken), 3)

    def test_page_words_of_another_language(self):
        def page(seed, shift=0, size=0, places=w.PAGE_WORDS_US, badge=0x99, palette=0x21, colours=(1, 2)):
            art = bytearray(w.PAGE_ART_SIZE + size)
            first = w.PAGE_TILES_AT + shift
            art[first + 188 * 32:first + 196 * 32] = bytes([badge]) * 256
            for k, tile in enumerate(places):
                body = [colours[0] * 17] * 32
                body[(seed + k) % 32] = colours[1] * 17
                art[first + tile * 32:first + tile * 32 + 32] = bytes(body)
            at = w.PAGE_PALETTES_AT + (w.PAGE_ART_SHIFT if size else 0)
            art[at:at + w.PAGE_PALETTE_BYTES] = bytes([palette]) * w.PAGE_PALETTE_BYTES
            return bytes(art)
        english = page(0)
        pages = lambda o: (lambda name: english if name == w.PAGE_ART else o)
        for number, (shift, places) in w.PAGE_WORDS.items():
            words = w.page_words(pages(page(5, shift, 192, places)), number)
            self.assertEqual(len(words), 640)
            self.assertEqual([words[32 * k:32 * k + 32].index(0x22) for k in range(20)], [5 + k for k in range(20)])
            for broken in (page(0, shift, 192, places), page(5, shift, 0, places), page(5, shift + 32, 192, places),
                           page(5, shift, 192, places, badge=0x98), page(5, shift, 192, places, palette=0x22),
                           page(5, shift, 192, places, colours=(1, 3))):
                with self.assertRaises(ValueError):
                    w.page_words(pages(broken), number)


if __name__ == '__main__':
    unittest.main()
