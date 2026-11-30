"""tools/make_title_skin.py on authored, synthetic frames only (no game data, no game run)."""
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import make_title_skin as skin

DARK, CREST, LOGO = (12, 77, 101), (93, 174, 142), (8, 12, 8)


def write_bmp(path, rows):
    h, w = len(rows), len(rows[0])
    body = b''.join(bytes(c for p in row for c in (p[2], p[1], p[0])) for row in rows)
    head = b'BM' + struct.pack('<IHHI', 54 + len(body), 0, 0, 54) + struct.pack('<IiiHHIIiiII', 40, w, -h, 1, 24, 0, len(body), 0, 0, 0, 0)
    path.write_bytes(head + body)


def screen(fill, logo=False, scale=1.0):
    rows = []
    for y in range(192):
        row = []
        for x in range(256):
            p = CREST if fill(x, y) else DARK
            if logo and 10 <= y < 40 and 20 <= x < 230 and (x // 6) % 2 == 0:
                p = LOGO
            row.append(tuple(int(c * scale) for c in p))
        rows.append(row)
    return rows


class TitleSkin(unittest.TestCase):
    def frames(self, folder):
        diamond = lambda x, y: abs(x - 128) + abs(y - 96) < 80
        cases = {870: dict(scale=0.6), 880: {}, 890: {}, 900: dict(logo=True)}
        for n, kw in cases.items():
            d = folder / ('frame-%d' % n)
            d.mkdir()
            write_bmp(d / 'top.bmp', screen(diamond, scale=kw.get('scale', 1.0)))
            write_bmp(d / 'bottom.bmp', screen(diamond, **kw))

    def test_picks_lit_frames_without_lettering(self):
        with tempfile.TemporaryDirectory() as t:
            self.frames(Path(t))
            chosen, scored = skin.clean_frames(skin.load_frames(t))
            self.assertEqual(chosen, [880, 890])
            self.assertEqual([s[0] for s in scored], [870, 880, 890, 900])

    def test_crest_cover_fades_before_the_screen_edges(self):
        with tempfile.TemporaryDirectory() as t:
            self.frames(Path(t))
            frames = skin.load_frames(t)
            alpha, shade = skin.crest_maps(frames, [880, 890])
            self.assertGreater(alpha[96][128], 0.9)            # crest, top screen
            self.assertEqual(alpha[5][5], 0.0)                 # background
            self.assertEqual(alpha[383][128], 0.0)             # bottom edge: faded out
            self.assertTrue(all(0.0 <= v <= 1.0 for row in shade for v in row))

    def test_writes_a_skin_the_viewer_accepts(self):
        with tempfile.TemporaryDirectory() as t:
            self.frames(Path(t))
            out = Path(t) / 'title.skin'
            self.assertEqual(skin.main(['--frames', t, '--out', str(out)]), 0)
            data = out.read_bytes()
            self.assertEqual(data[:4], b'IVT3')
            v = struct.unpack_from('<9i', data, 4)
            self.assertEqual(v[:6], (3, 1920, 1080, 576, 470, 3))   # same layout as runtime/dev_title_crest.hpp
            self.assertEqual(struct.unpack_from('<6I', data, 40), skin.SIGNATURE)
            self.assertEqual(len(data), 64 + 1920 * 1080 * 4)

    def test_no_clean_frame_writes_nothing(self):
        with tempfile.TemporaryDirectory() as t:
            d = Path(t) / 'frame-900'
            d.mkdir()
            black = [[(0, 0, 0)] * 256 for _ in range(192)]
            write_bmp(d / 'top.bmp', black)
            write_bmp(d / 'bottom.bmp', black)
            out = Path(t) / 'title.skin'
            self.assertEqual(skin.main(['--frames', t, '--out', str(out)]), 2)
            self.assertFalse(out.exists())


if __name__ == '__main__':
    unittest.main()
