"""SBN script, map container and table-label checks on synthetic data. Never opens a ROM."""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import ffta2_events as fe  # noqa: E402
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
        data = fm.CTRL_MAGIC + struct.pack("<III", 0x100, 20 + len(recs), 0x0314) + recs
        doc = fm.parse_ctrl(data)
        self.assertEqual([r["map_number"] for r in doc["records"]], [100, 101, 102])
        self.assertEqual(doc["records"][2]["texture_bytes"], 0x1800)
        self.assertEqual(fm.build_ctrl(doc), data)

    def test_map_chunks_round_trip_and_edit(self):
        chunks = [("PRTS", b"\x01" * 12), ("PANL", b"\x02" * 4), ("TEX ", b""), ("BACK", b"\x03" * 8)]
        body = b"".join(t.encode() + struct.pack("<I", 8 + len(c)) + c for t, c in chunks)
        data = fm.DATA_MAGIC + struct.pack("<III", 0x100, 32 + len(body), 0x0420) + bytes(12) + body
        doc = fm.parse_map(data)
        self.assertEqual([t for t, _ in doc["chunks"]], ["PRTS", "PANL", "TEX ", "BACK"])
        self.assertEqual(fm.build_map(doc), data)
        doc["chunks"][1] = ("PANL", b"\x09" * 6)
        doc["chunks"].append(("CLIP", bytes(4)))
        again = fm.parse_map(fm.build_map(doc))
        self.assertEqual(again["unknown"], 0x0520)                      # the count the game reads follows
        self.assertEqual(again["chunks"][1][1], b"\x09" * 6)
        with self.assertRaises(fm.MapFormatError):
            fm.parse_map(data[:-1])


class EventTriggerTests(unittest.TestCase):
    def member(self, compare):
        """One made-up trigger: ask for a unit's HP %, jump over one command, set flag 7 to 1."""
        script = (struct.pack("<HBH", 0x51, 5, 0xC0) + struct.pack("<HIBh", 0x65, 70, compare, 5)
                  + struct.pack("<HHB", 0x20, 7, 1) + struct.pack("<H", 0x1E))
        return struct.pack("<4I", 16, 16, 16, 16 + len(script)) + script

    def test_the_actions_run_when_the_comparison_is_false(self):
        unit = {"job_name": "Testjob", "name": ""}
        readings = [fe.describe(fe.triggers(self.member(c))[0], [unit]) for c in range(6)]
        self.assertEqual([r.split("HP ")[1] for r in readings],
                         ["== 70%", "!= 70%", "<= 70%", "< 70%", ">= 70%", "> 70%"])

    def test_the_action_bytes_start_after_the_jump(self):
        self.assertEqual(fe.triggers(self.member(3))[0]["action_bytes"], "20 00 07 00 01 1e 00")


class PanelTests(unittest.TestCase):
    def test_panels_round_trip_and_edit(self):
        flat, water = struct.pack("<BBHIBBH", 5, 5, 9, 0x40000000, 0, 3, 0), struct.pack("<BBHIBBH", 4, 3, 0, 2, 0, 0, 0)
        none = struct.pack("<BBHIBBH", 0, 0, 0, 0x80000000, 0, 0, 0)
        panl = bytes([3, 2, 0, 0]) + flat + none + water + none + none + flat
        doc = fm.parse_panels(panl)
        self.assertEqual((doc["width"], doc["depth"]), (3, 2))
        self.assertEqual(fm.build_panels(doc), panl)
        self.assertEqual((doc["panels"][0]["edges"], doc["panels"][2]["height_low"]), (9, 3))
        self.assertEqual([[bool(fm.panel_at(doc, x, y)) for x in range(4)] for y in range(3)],
                         [[True, False, True, False], [False, False, True, False], [False] * 4])
        doc["panels"][0].update(height=7, flags=1 << fm.NO_PANEL)
        again = fm.parse_panels(fm.build_panels(doc))
        self.assertIsNone(fm.panel_at(again, 0, 0))
        self.assertEqual(again["panels"][0]["height"], 7)
        with self.assertRaises(fm.MapFormatError):
            fm.parse_panels(panl[:-1])

    def test_clip_and_part_limits(self):
        clip = bytes([2, 0, 0, 0]) + struct.pack("<8h", 1, 2, 3, 4, -5, 6, 7, 8)
        self.assertEqual(fm.parse_clip(clip), [(1, 2, 3, 4), (-5, 6, 7, 8)])
        with self.assertRaises(fm.MapFormatError):
            fm.parse_clip(clip[:-2])
        part = lambda a, b, c, d: struct.pack("<2h", a, b) + bytes(20) + struct.pack("<2h", c, d) + bytes(32)  # noqa: E731
        prts = struct.pack("<HH", 2, 0) + part(300, 200, 340, 260) + part(280, 220, 330, 290)
        self.assertEqual(fm.part_limits(prts), (280, 200, 340, 290))


class DrawnPartTests(unittest.TestCase):
    def make_part(self, left, top, right, bottom, texture=1, palette=2):
        corners = [(left, top, 40, 60), (left, bottom, 40, 60 + bottom - top),
                   (right, bottom, 40 + right - left, 60 + bottom - top), (right, top, 40 + right - left, 60)]
        body = b"".join(struct.pack("<6h", x, y, 32, u, v, 0) for x, y, u, v in corners)
        return body + struct.pack("<H4BBBHH", 0, texture, palette, 31, 1, 0, 1, 0, 0)

    def test_a_part_is_a_rectangle_of_a_texture(self):
        prts = struct.pack("<HH", 2, 0) + self.make_part(100, 50, 116, 58) + self.make_part(0, 0, 32, 8, 0, 3)
        first, second = fm.parse_parts(prts)
        self.assertEqual((first["left"], first["top"], first["right"], first["bottom"]), (100, 50, 116, 58))
        self.assertEqual((first["texture_x"], first["texture_y"], first["depth"]), (40, 60, 32))
        self.assertEqual((first["strength"], first["depth_rule"], first["group"]), (31, 1, 1))
        self.assertEqual((second["texture"], second["palette"]), (0, 3))
        with self.assertRaises(fm.MapFormatError):
            fm.parse_parts(prts[:-1])

    def test_textures(self):
        tex = struct.pack("<II", 1, 0) + struct.pack("<HHB3xI", 256, 128, 4, 0)
        self.assertEqual(fm.parse_textures(tex), [{"width": 256, "height": 128, "kind": 4, "start": 0}])
        with self.assertRaises(fm.MapFormatError):
            fm.parse_textures(tex + b"\0")

    def test_animations_move_a_part_through_the_texture(self):
        record = struct.pack("<I4h", 7, 0, 16, 32, 16)
        head = struct.pack("<BBHHHIII", 5, 2, 10, 6, 1, len(record), 3, 20)
        anim = struct.pack("<II", 1, 8 + 8) + head + record
        animation, = fm.parse_animations(anim)
        self.assertEqual((animation["number"], animation["pictures_per_frame"], animation["wait_pictures"]), (5, 10, 6))
        self.assertEqual((animation["runs_at_start"], animation["repeats"]), (True, True))
        self.assertEqual(animation["parts"], {7: [(0, 16), (32, 16)]})
        with self.assertRaises(fm.MapFormatError):
            fm.parse_animations(anim[:-1])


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


class InventoryTests(unittest.TestCase):
    """Read-only inventory modes (counts only) on authored bytes."""

    def test_sbn_inventory_counts_scripts_and_skips_other_data(self):
        script, _ = make_sbn(switch_cases=2)
        native = bytes([0x31, 4]) + struct.pack("<H", 77)
        body = native + bytes([0x2D, 2])
        head = struct.pack("<HHIII", 0, 0, 16, 16 + len(body), 0)
        inv = fs.inventory([("a", script), ("not a script", b"\x01" * 40), ("b", head + body)])
        self.assertEqual(inv["files"], 2)
        self.assertEqual([f["label"] for f in inv["per_file"]], ["a", "b"])
        self.assertEqual(inv["rebuild_identical"], 2)
        self.assertEqual(inv["listing_round_trip_identical"], 2)
        self.assertEqual(inv["native_ids"], {"77": 1})
        self.assertEqual(inv["opcodes"]["22"], 1)
        self.assertEqual(inv["instructions"], 6 + 2)

    def test_map_inventory_counts_chunks_and_grids(self):
        recs = b"".join(struct.pack("<HBBII", 100 + i, 1, 1, 0x800, 0x200) + bytes(8) for i in range(2))
        ctrl = fm.CTRL_MAGIC + struct.pack("<III", 0x100, 20 + len(recs), 0x0214) + recs
        panl = bytes([2, 1, 0, 0]) + bytes([4, 3, 0, 0, 2]) + bytes(7) + bytes(7) + b"\x80" + bytes(4)
        chunks = [("PRTS", bytes(4)), ("PANL", panl), ("CLIP", bytes(4)), ("BACK", b"")]
        body = b"".join(t.encode() + struct.pack("<I", 8 + len(c)) + c for t, c in chunks)
        member = fm.DATA_MAGIC + struct.pack("<III", 0x100, 32 + len(body), 0x0420) + bytes(12) + body
        inv = fm.inventory(ctrl, [member, member])
        self.assertEqual(inv["mapctrl_records"], 2)
        self.assertTrue(inv["mapctrl_rebuild_identical"])
        self.assertEqual((inv["maps"], inv["maps_rebuild_identical"], inv["panl_rebuild_identical"]), (2, 2, 2))
        self.assertEqual(inv["chunk_tags"], {"PRTS": 2, "PANL": 2, "CLIP": 2, "BACK": 2})
        self.assertEqual(inv["grid_sizes"], {"2x1": 2})
        self.assertEqual((inv["panel_tiles"], inv["no_panel_tiles"]), (4, 2))
        self.assertEqual((inv["water_tiles"], inv["water_tiles_one_lower"]), (2, 2))
        self.assertEqual((inv["chunk_counts_ok"], inv["part_counts_ok"]), (2, 2))


if __name__ == "__main__":
    unittest.main()
