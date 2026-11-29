"""SBN script, map container and table-label checks on synthetic data. Never opens a ROM."""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import ffta2_maps as fm  # noqa: E402
import ffta2_pak as fk  # noqa: E402
import ffta2_sbn as fs  # noqa: E402
import ffta2_tables as ft  # noqa: E402
from test_ffta2_formats import build_pak  # noqa: E402


def make_sbn(switch_cases=3):
    entries = [(1, 5, 0xFFFF, 1), (2, 9, 0xFFFF, 0xFFFF)]
    ins = [bytes([0x1D, 4, 0, 0]), bytes([0x28, 2]), bytes([0x03, 8, 0, 0, 0, 0, 1, 0]),
           bytes([0x35, 8]) + b"ab.sbn",
           bytes([0x22, (4 + 8 * switch_cases) & 0xFF]) + struct.pack("<H", switch_cases) +
           b"".join(struct.pack("<II", k, 0x40 + k) for k in range(switch_cases)),
           bytes([0x2B, 2])]
    body = b"".join(ins)
    code = 16 + 8 * len(entries)
    head = struct.pack("<HHIII", len(entries), 0, code, code + len(body), code)
    return head + b"".join(struct.pack("<HHHH", *e) for e in entries) + body, ins


class SbnTests(unittest.TestCase):
    def test_split_and_rebuild(self):
        data, ins = make_sbn()
        doc = fs.parse(data)
        self.assertEqual(doc["instructions"], ins)
        self.assertEqual(fs.build(doc), data)

    def test_large_switch_length_wraps(self):
        data, _ = make_sbn(switch_cases=40)          # 324 bytes: length byte holds 324 % 256
        doc = fs.parse(data)
        self.assertEqual(len(doc["instructions"][4]), 4 + 8 * 40)
        self.assertEqual(fs.build(doc), data)

    def test_listing_round_trip(self):
        data, _ = make_sbn(switch_cases=40)
        text = fs.listing(fs.parse(data))
        self.assertIn(" 35 ", text)
        self.assertEqual(fs.build(fs.from_listing(text)), data)

    def test_control_transfer_targets(self):
        data, _ = make_sbn(switch_cases=2)
        doc = fs.parse(data)
        t = fs.targets(data, doc)
        cases = [x for x in t if x[1] == "case"]
        switch_at = 32 + 4 + 2 + 8 + 8
        self.assertEqual([c[2] for c in cases], [switch_at + 0x40, switch_at + 0x41])
        self.assertIn((None, "entry 1", 5 * 16), t)

    def test_rejects_broken_code(self):
        data, _ = make_sbn()
        bad = bytearray(data)
        bad[32 + 1] = 3                              # odd instruction length
        with self.assertRaises(fs.SbnError):
            fs.parse(bytes(bad))
        with self.assertRaises(fs.SbnError):
            fs.parse(data[:-2])                      # size field no longer matches


class MapTests(unittest.TestCase):
    def test_ctrl_round_trip(self):
        recs = b"".join(struct.pack("<HBBII", 100 + i, 1, 1, 0x800 * (i + 1), 0x200) + bytes(8) for i in range(3))
        data = fm.CTRL_MAGIC + struct.pack("<III", 0x100, 20 + len(recs), 7) + recs
        doc = fm.parse_ctrl(data)
        self.assertEqual([r["map_number"] for r in doc["records"]], [100, 101, 102])
        self.assertEqual(doc["records"][2]["texture_bytes"], 0x1800)
        self.assertEqual(fm.build_ctrl(doc), data)

    def test_map_chunks_round_trip_and_edit(self):
        chunks = [("PRTS", b"\x01" * 12), ("PANL", b"\x02" * 4), ("TEX ", b""), ("BACK", b"\x03" * 8)]
        body = b"".join(t.encode() + struct.pack("<I", 8 + len(c)) + c for t, c in chunks)
        data = fm.DATA_MAGIC + struct.pack("<III", 0x100, 32 + len(body), 0x20) + bytes(12) + body
        doc = fm.parse_map(data)
        self.assertEqual([t for t, _ in doc["chunks"]], ["PRTS", "PANL", "TEX ", "BACK"])
        self.assertEqual(fm.build_map(doc), data)
        doc["chunks"][1] = ("PANL", b"\x09" * 6)
        again = fm.parse_map(fm.build_map(doc))
        self.assertEqual(again["chunks"][1][1], b"\x09" * 6)
        with self.assertRaises(fm.MapFormatError):
            fm.parse_map(data[:-1])


class PanelTests(unittest.TestCase):
    def test_panels_round_trip_and_edit(self):
        recs = [bytes([2, 2, 0, 0, 1, 0, 0, 0, 0, 3, 0, 0]), bytes([0] * 10) + b"\x00\x80"] * 3
        panl = bytes([3, 2, 0, 0]) + b"".join(recs)
        doc = fm.parse_panels(panl)
        self.assertEqual((doc["width"], doc["depth"]), (3, 2))
        self.assertEqual(doc["panels"][1]["flags"], 0x8000)
        self.assertEqual(fm.build_panels(doc), panl)
        doc["panels"][0]["height_a"] = 7
        self.assertEqual(fm.build_panels(doc)[4], 7)
        with self.assertRaises(fm.MapFormatError):
            fm.parse_panels(panl[:-1])


class TableLabelTests(unittest.TestCase):
    def test_label_modes(self):
        names = ["", "Alpha", "Beta", "Gamma"]
        rows = [{"ability": 3}, {"ability": 1}, {"ability": 9}]
        self.assertEqual(ft.label_rows(names, rows, {"label_field": "ability"}), ["Gamma", "Alpha", ""])
        self.assertEqual(ft.label_rows(names, rows, {"name_offset": 1}), ["Alpha", "Beta", "Gamma"])

    def test_odd_members_join_and_split(self):
        schema = {"member": "odd", "record": 4, "fields": [(0, "u16", "a")]}
        idx, pak = build_pak([b"HDR0", b"AAAABBBB", b"HDR1", b"CCCC"])
        p = fk.Pak.from_files(idx, pak)
        data, owner = ft.table_bytes(p, schema)
        self.assertEqual((data, owner), (b"AAAABBBBCCCC", [1, 1, 3]))
        ft.put_table(p, schema, b"aaaabbbbcccc", owner)
        self.assertEqual([m.data for m in p.members], [b"HDR0", b"aaaabbbb", b"HDR1", b"cccc"])


if __name__ == "__main__":
    unittest.main()
