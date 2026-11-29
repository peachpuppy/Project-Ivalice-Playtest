"""NitroFS listing checks on a synthetic, hand-built image. Never opens a ROM."""
import contextlib
import io
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[0] / "tools"))
sys.path.insert(0, str(HERE))
import nitrofs_list as nl  # noqa: E402
from nitrofs_fixture import build_image  # noqa: E402

NARC = b"NARC\xfe\xff\x00\x01" + b"\0" * 24
NCGR = b"RGCN\xff\xfe\x01\x01" + b"\0" * 40
BMG = b"MESGbmg1" + b"\0" * 24
LZ = bytes([0x10, 0x00, 0x01, 0x00]) + b"\0" * 60   # LZ77, 256 bytes unpacked
FILES = [
    ("readme.txt", b"hello"),
    ("battle/map01.narc", NARC),
    ("battle/unit/sprite.NCGR", NCGR),
    ("battle/unit/empty.bin", b""),
    ("text/msg_en.bmg", BMG),
    ("data/packed.bin", LZ),
]


class NitroFsListTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.image, cls.ids = build_image(FILES, overlays=[b"\x01" * 100, b"\x02" * 40])
        cls.listing = nl.list_image(cls.image)

    def by_path(self, path):
        return next(f for f in self.listing["files"] if f["path"] == path)

    def test_every_file_listed_with_exact_bytes(self):
        files = self.listing["files"]
        self.assertEqual(len(files), len(FILES) + 2)
        for path, data in FILES:
            f = self.by_path(path)
            self.assertEqual(f["id"], self.ids[path])
            self.assertEqual(f["size"], len(data))
            self.assertEqual(self.image[f["rom_offset"]:f["rom_offset"] + f["size"]], data)

    def test_formats_from_magic(self):
        self.assertEqual(self.by_path("battle/map01.narc")["format"], "NARC")
        self.assertEqual(self.by_path("battle/unit/sprite.NCGR")["format"], "NCGR")
        self.assertEqual(self.by_path("battle/unit/sprite.NCGR")["extension"], ".ncgr")
        self.assertEqual(self.by_path("text/msg_en.bmg")["format"], "BMG")
        self.assertEqual(self.by_path("battle/unit/empty.bin")["format"], "empty")
        self.assertEqual(self.by_path("readme.txt")["format"], "unknown")
        self.assertTrue(self.by_path("data/packed.bin")["format"].startswith("LZ10"))

    def test_overlays_come_first(self):
        o = [f for f in self.listing["files"] if f["kind"] == "overlay"]
        self.assertEqual([f["id"] for f in o], [0, 1])
        self.assertEqual(o[1]["path"], "<arm9 overlay 1>")
        self.assertEqual(o[1]["ram_address"], 0x02101000)
        self.assertEqual(self.listing["first_named_file"], 2)

    def test_folders(self):
        self.assertEqual(set(self.listing["folders"]),
                         {"", "battle", "battle/unit", "text", "data"})

    def test_summary(self):
        s = self.listing["summary"]
        self.assertEqual(s["total"], 8)
        self.assertEqual(s["kinds"], {"overlay": 2, "file": 6})
        self.assertEqual(s["formats"]["NARC"], 1)

    def test_page_map(self):
        narc = self.by_path("battle/map01.narc")
        fat = next(r for r in self.listing["regions"] if r["name"] == "fat")
        with tempfile.TemporaryDirectory() as tmp:
            log = Path(tmp) / "stderr.log"
            log.write_text(
                "noise\n"
                "DEV_CARD_PAGE n=1 rom=%08x dest=02000000 len=512 fnv=0\n" % (fat["rom_offset"] & ~511) +
                "DEV_CARD_PAGE n=2 rom=%08x dest=02000000 len=512 fnv=0\n" % narc["rom_offset"] +
                "DEV_CARD_PAGE n=3 rom=%08x dest=02000000 len=512 fnv=0\n" % 0x7ff000, encoding="utf-8")
            pages = nl.map_pages(self.listing, [log])[str(log)]
        self.assertEqual(pages["pages"], 3)
        self.assertEqual(pages["unlisted_pages"], 1)
        names = [e["path"] for e in pages["files"]]
        self.assertIn("<fat>", names)
        self.assertIn("battle/map01.narc", names)

    def test_cli_json(self):
        with tempfile.TemporaryDirectory() as tmp:
            rom = Path(tmp) / "t.nds"
            rom.write_bytes(self.image)
            out = Path(tmp) / "l.json"
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(nl.main([str(rom), "--json", str(out), "--quiet"]), 0)
            self.assertEqual(json.loads(out.read_text())["summary"]["total"], 8)

    def test_rejects_corrupt_tables(self):
        bad = bytearray(self.image)
        fat_off = struct.unpack_from("<I", bad, 0x48)[0]
        struct.pack_into("<II", bad, fat_off, 0x100, 0x80)      # end before start
        with self.assertRaisesRegex(ValueError, "ends before"):
            nl.list_image(bytes(bad))
        bad = bytearray(self.image)
        struct.pack_into("<I", bad, 0x40, len(bad))             # FNT outside image
        with self.assertRaisesRegex(ValueError, "outside"):
            nl.list_image(bytes(bad))

    def test_lz_guess_needs_plausible_size(self):
        self.assertEqual(nl.guess_format(b"\x10\x00\x00\x00", 64), "unknown")
        self.assertEqual(nl.guess_format(b"\x11\x00\x10\x00rest", 64), "LZ11")


if __name__ == "__main__":
    unittest.main()
