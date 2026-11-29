"""Mod-loader reference model on a synthetic cartridge. Never opens a ROM."""
import struct
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "tools"))
sys.path.insert(0, str(HERE))
import ffta2_pack  # noqa: E402
import ivalice_mods as im  # noqa: E402
import nitrofs_list as nl  # noqa: E402
from nitrofs_fixture import build_image  # noqa: E402
from test_ffta2_formats import build_index  # noqa: E402

INNER = [("system/rom/table.pak", b"T" * 40), ("map/a.bin", b"M" * 24), ("map/b.bin", b"B" * 16)]


def make_image():
    blob, entries, pos = bytearray(), [], 0
    for name, data in INNER:
        entries.append((name, pos, len(data)))
        blob += data
        pos += len(data)
    idx = build_index(entries, slots=4)
    files = [("master/pc.idx", idx), ("master/pc.bin", bytes(blob)),
             ("strm/song.bin", b"S" * 300), ("data/small.bin", b"D" * 64)]
    image, ids = build_image(files, overlays=[b"\x01" * 32], capacity_shift=0)
    return image


def read_file(card, listing_path, image_listing=None):
    listing = nl.list_image(card.read(0, card.size))
    f = next(x for x in listing["files"] if x["path"] == listing_path)
    return card.read(f["rom_offset"], f["size"])


def read_inner(card, name):
    data = card.read(0, card.size)
    listing = nl.list_image(data)
    files = {f["path"]: f for f in listing["files"] if f["path"]}
    i, b = files["master/pc.idx"], files["master/pc.bin"]
    index = ffta2_pack.PackIndex(data[i["rom_offset"]:i["rom_offset"] + i["size"]])
    e = index.lookup(name)
    # The game reads through the pc.bin file handle: stay inside its FAT range.
    assert e.offset + e.size <= b["size"], "entry outside pc.bin's FAT range"
    return data[b["rom_offset"] + e.offset:b["rom_offset"] + e.offset + e.size]


class ModLoaderModelTests(unittest.TestCase):
    def setUp(self):
        self.image = make_image()
        self.tmp = tempfile.TemporaryDirectory()
        self.mods = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def put(self, mod, rel, data):
        p = self.mods / mod / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)

    def card(self):
        return im.VirtualCard(self.image, im.build_plan(self.image, self.mods))

    def test_empty_mods_folder_is_byte_identical(self):
        card = self.card()
        self.assertEqual(card.size, len(self.image))
        self.assertEqual(card.read(0, len(self.image)), self.image)
        missing = im.VirtualCard(self.image, im.build_plan(self.image, self.mods / "absent"))
        self.assertEqual(missing.read(0, len(self.image)), self.image)

    def test_nitrofs_same_or_smaller_in_place(self):
        self.put("m1", "nitrofs/data/small.bin", b"d" * 40)
        card = self.card()
        self.assertEqual(read_file(card, "data/small.bin"), b"d" * 40)
        self.assertEqual(read_file(card, "strm/song.bin"), b"S" * 300)
        self.assertEqual(card.size, len(self.image))

    def test_nitrofs_larger_is_relocated(self):
        self.put("m1", "nitrofs/data/small.bin", b"L" * 1000)
        card = self.card()
        self.assertEqual(read_file(card, "data/small.bin"), b"L" * 1000)
        listing = nl.list_image(card.read(0, card.size))
        moved = next(f for f in listing["files"] if f["path"] == "data/small.bin")
        self.assertGreaterEqual(moved["rom_offset"], listing["header"]["used_rom_size"])
        self.assertEqual(read_file(card, "strm/song.bin"), b"S" * 300)

    def test_inner_file_same_size_and_larger(self):
        self.put("m1", "pc/map/a.bin", b"a" * 24)
        self.put("m2", "pc/system/rom/table.pak", b"N" * 100)
        card = self.card()
        self.assertEqual(read_inner(card, "map/a.bin"), b"a" * 24)
        self.assertEqual(read_inner(card, "system/rom/table.pak"), b"N" * 100)
        self.assertEqual(read_inner(card, "map/b.bin"), b"B" * 16)

    def test_inner_size_padded_to_four(self):
        self.put("m1", "pc/map/b.bin", b"xyz")
        self.assertEqual(read_inner(self.card(), "map/b.bin"), b"xyz\0")

    def test_refusals(self):
        self.put("m1", "nitrofs/master/pc.idx", b"x")
        with self.assertRaisesRegex(im.ModError, "cannot be replaced"):
            self.card()

    def test_conflict_between_mods(self):
        self.put("a", "pc/map/a.bin", b"1" * 24)
        self.put("b", "pc/map/a.bin", b"2" * 24)
        with self.assertRaisesRegex(im.ModError, "replaced by both"):
            self.card()

    def test_unknown_inner_name(self):
        self.put("a", "pc/nope/none.bin", b"1")
        with self.assertRaisesRegex(im.ModError, "not a pc.bin entry"):
            self.card()

    def test_capacity_limit(self):
        self.put("a", "nitrofs/strm/song.bin", b"Z" * 0x40000)
        with self.assertRaisesRegex(im.ModError, "capacity"):
            self.card()

    def test_relocation_uses_padding_inside_a_full_size_image(self):
        # A dump padded with 0xFF up to the chip size: relocated data goes
        # into that padding instead of past the end.
        listing = nl.list_image(self.image)
        used = listing["header"]["used_rom_size"]
        cap = listing["header"]["capacity_bytes"]
        self.image = self.image[:used] + b"\xff" * (cap - used)
        self.put("m1", "nitrofs/data/small.bin", b"L" * 1000)
        card = self.card()
        self.assertEqual(card.size, cap)
        self.assertEqual(read_file(card, "data/small.bin"), b"L" * 1000)

    def test_reads_cross_patch_edges(self):
        self.put("m1", "nitrofs/data/small.bin", b"d" * 64)
        card = self.card()
        listing = nl.list_image(self.image)
        f = next(x for x in listing["files"] if x["path"] == "data/small.bin")
        window = card.read(f["rom_offset"] - 4, 72)
        self.assertEqual(window[4:68], b"d" * 64)
        self.assertEqual(window[:4], self.image[f["rom_offset"] - 4:f["rom_offset"]])


if __name__ == "__main__":
    unittest.main()
