"""tools/make_sprite_pack.py with authored data only (no ROM, no game art)."""
import json
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import make_sprite_pack as sp  # noqa: E402


def png(path, w, h, pixel):
    raw = b''.join(b'\0' + bytes(v for x in range(w) for v in pixel(x, y)) for y in range(h))
    chunk = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    Path(path).write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0))
                           + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))


def lz10_literal(data):
    """LZ10 stream made of literals only (valid input for the decoder)."""
    out = bytearray(b'\x10' + len(data).to_bytes(3, 'little'))
    for i in range(0, len(data), 8):
        out.append(0); out += data[i:i + 8]
    return bytes(out)


class SpritePackTest(unittest.TestCase):
    def test_fnv64_reference_values(self):
        self.assertEqual(sp.fnv64(b''), 0xcbf29ce484222325)
        self.assertEqual(sp.fnv64(b'a'), 0xaf63dc4c8601ec8c)

    def test_lz10_round_trip_and_back_reference(self):
        data = bytes(range(40))
        self.assertEqual(sp.unlz10(lz10_literal(data))[0], data)
        # 'ab' then a 4-byte copy from distance 2 -> 'ababab'
        blob = b'\x10\x06\x00\x00' + bytes([0b00100000]) + b'ab' + bytes([0x10, 0x01])
        self.assertEqual(sp.unlz10(blob)[0], b'ababab')

    def test_ds_colour(self):
        self.assertEqual(sp.ds_colour(255, 0, 0, 255), 0x8000 | 31)
        self.assertEqual(sp.ds_colour(0, 0, 255, 255), 0x8000 | 31 << 10)
        self.assertEqual(sp.ds_colour(255, 255, 255, 0), 0)

    def test_build_and_file_layout(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            frames = [bytes((f + i) & 0xff for i in range(32 * 48)) for f in range(2)]
            cg = SimpleNamespace(members=[SimpleNamespace(data=b''.join(
                lz10_literal(f) + bytes((-len(lz10_literal(f))) % 4) for f in frames))])
            pals = bytes([0x33, 0x4a]) + bytes(62) + bytes(range(64))
            sst = SimpleNamespace(members=[SimpleNamespace(data=b'\0\0' + lz10_literal(pals))])
            sp.rom_unit = lambda rom: (cg, sst)
            for f in range(2):
                png(tmp / ('%d.png' % f), 64, 96, lambda x, y: (255, 0, 0, 255) if y < 64 else (0, 0, 255, 255))
            (tmp / 'manifest.json').write_text(json.dumps({'scale': 2, 'sets': {'battle': {'frames': [
                {'index': f, 'file': '%d.png' % f} for f in range(2)]}}}))
            entries = sp.build('rom', 0, 1, tmp / 'manifest.json')
            self.assertEqual(len(entries), 4)
            top, bottom = entries[0], entries[1]
            self.assertEqual(top[:5], (sp.fnv64(frames[0][:1024]), sp.fnv64(bytes(range(64))), 32, 32, 2))
            self.assertEqual(bottom[:5], (sp.fnv64(frames[0][1024:]), sp.fnv64(bytes(range(64))), 32, 16, 2))
            self.assertEqual(set(top[5]), {0x8000 | 31}); self.assertEqual(set(bottom[5]), {0x8000 | 31 << 10})
            self.assertEqual((len(top[5]), len(bottom[5])), (64 * 64, 64 * 32))
            sp.write(entries, tmp / 'p.ivsp')
            blob = (tmp / 'p.ivsp').read_bytes()
            self.assertEqual(blob[:12], b'IVSP' + struct.pack('<II', 1, 4))
            self.assertEqual(struct.unpack_from('<QQHHHH', blob, 12), (top[0], top[1], 32, 32, 2, 0))
            self.assertEqual(len(blob), 12 + 4 * 24 + 2 * 2 * (64 * 64 + 64 * 32))


if __name__ == '__main__':
    unittest.main()
