"""FFTA2 archive, text and table format checks on synthetic data. Never opens a ROM.

Every byte used here is made up for the test: hand-built indexes, archives,
a tiny character list and fake table records.
"""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import ffta2_battles  # noqa: E402
import ffta2_pack as fp  # noqa: E402
import ffta2_pak as fk  # noqa: E402
import ffta2_tables as ft  # noqa: E402
import ffta2_text as fx  # noqa: E402
import ffta2_textpack as fxp  # noqa: E402


def build_index(files, slots=16, pad=0x1B):
    """files: list of (name, offset, size). Returns pc.idx bytes.

    Uses the game's scheme: hash slot, then collision lists whose items each
    carry one (character, position) test that later names in the list fail.
    """
    by_slot = {}
    for name, off, size in files:
        by_slot.setdefault(fp.name_hash(name, slots), []).append((name, off, size))
    head = struct.pack("<II", slots, 0)
    table = bytearray(9 * slots)
    lists = bytearray()
    list_base = 8 + 9 * slots
    for s, items in by_slot.items():
        if len(items) == 1:
            name, off, size = items[0]
            v = 0 | (off // 4) << 1 | (size // 4) << 26 | pad << 49
        else:
            pos_here = list_base + len(lists)
            body = bytearray([len(items)])
            for i, (name, off, size) in enumerate(items):
                body += struct.pack("<I", off // 4)
                if i:
                    body += struct.pack("<II", size // 4, 0)
                later = [n for n, _, _ in items[i + 1:]]
                for p, ch in enumerate(name):
                    if all(p >= len(o) or o[p] != ch for o in later):
                        body += bytes([ord(ch), p])
                        break
                body += b"\0"
            lists += body
            first = items[0]
            v = 1 | pos_here << 1 | (first[2] // 4) << 26 | pad << 49
        table[9 * s:9 * s + 9] = v.to_bytes(9, "little")
    return head + bytes(table) + bytes(lists)


class PackIndexTests(unittest.TestCase):
    NAMES = ["a/one.bin", "a/two.bin", "b/three.pak", "b/four_rom.idx", "c/five.dat",
             "c/six.bin", "d/seven.bin", "d/eight.bin", "e/nine.bin", "e/ten.bin"]

    def setUp(self):
        self.files, pos = [], 0
        for k, n in enumerate(self.NAMES):
            size = 4 * (k + 3)
            self.files.append((n, pos, size))
            pos += size
        self.total = pos
        self.raw = build_index(self.files, slots=8)   # 10 names in 8 slots: collisions guaranteed

    def test_hash_matches_game_formula(self):
        h = ord("a")
        for c in "bc":
            h = (h * 37 + ord(c)) & 0xFFFFFFFF
        self.assertEqual(fp.name_hash("abc", 1024), h & 1023)

    def test_lookup_every_name_including_collisions(self):
        index = fp.PackIndex(self.raw)
        self.assertTrue(any(s and s[0] == "list" for s in index.slots))
        for name, off, size in self.files:
            e = index.lookup(name)
            self.assertIsNotNone(e, name)
            self.assertEqual((e.offset, e.size), (off, size), name)

    def test_tiling_and_identical_rebuild(self):
        index = fp.PackIndex(self.raw)
        self.assertEqual(index.check_tiling(self.total), [])
        self.assertEqual(index.build(), self.raw)

    def test_rebuild_after_moving_an_entry(self):
        index = fp.PackIndex(self.raw)
        e = index.lookup("c/five.dat")
        e.size += 8
        again = fp.PackIndex(index.build())
        self.assertEqual(again.lookup("c/five.dat").size, e.size)
        self.assertEqual(again.lookup("a/one.bin").offset, 0)

    def test_name_expansion(self):
        self.assertEqual(fp.expand("x/%s_%d.pak", ["us"], 2), ["x/us_0.pak", "x/us_1.pak"])
        self.assertEqual(fp.expand("m/Map%04d.bin", [], 2), ["m/Map0000.bin", "m/Map0001.bin"])


def build_pak(members, align=8):
    """members: list of bytes or None (empty slot). Returns (idx, pak)."""
    pak, recs = bytearray(), []
    for m in members:
        if m is None:
            recs.append(7 | (len(pak) // 4) << 3)
            continue
        recs.append(0 | (len(pak) // 4) << 3 | (len(m) // 4) << 27)
        pak += m
        while len(pak) % align:
            pak += b"\0"
    recs.append(7 | (len(pak) // 4) << 3 | 0x7FFF << 27)
    idx = bytearray(4)
    for v in recs:
        idx += v.to_bytes(6, "little")
    while len(idx) % 4:
        idx += b"\0"
    return bytes(idx), bytes(pak)


class PakTests(unittest.TestCase):
    def setUp(self):
        self.members = [b"ABCD" * 3, None, b"WXYZ", b"1234" * 5]
        self.idx, self.pak = build_pak(self.members)

    def test_members_and_identical_rebuild(self):
        p = fk.Pak.from_files(self.idx, self.pak)
        self.assertEqual([None if m.empty else m.data for m in p.members], self.members)
        self.assertEqual(p.build(), (self.idx, self.pak))

    def test_grow_member_moves_the_rest(self):
        p = fk.Pak.from_files(self.idx, self.pak)
        p.members[2].data = b"LONGER!!" * 2
        idx2, pak2 = p.build()
        q = fk.Pak.from_files(idx2, pak2)
        self.assertEqual(q.members[2].data, b"LONGER!!" * 2)
        self.assertEqual(q.members[3].data, self.members[3])
        self.assertEqual(q.members[0].data, self.members[0])

    def test_shrunk_member_keeps_later_members_in_place(self):
        p = fk.Pak.from_files(self.idx, self.pak)
        p.members[0].data = b"ABCD"
        idx2, pak2 = p.build()
        q = fk.Pak.from_files(idx2, pak2)
        self.assertEqual(len(pak2), len(self.pak))
        self.assertEqual([m.offset for m in q.members], [m.offset for m in fk.Pak.from_files(self.idx, self.pak).members])
        self.assertEqual(q.members[0].data, b"ABCD")
        self.assertEqual(q.members[3].data, self.members[3])

    def test_rejects_missing_end_marker(self):
        with self.assertRaisesRegex(ValueError, "end marker"):
            fk.Pak.from_files(self.idx, self.pak + b"\0" * 4)

    def test_index_names(self):
        self.assertEqual(fk.index_name("system/rom/sysdata"), "system/rom/sysdata_rom.idx")
        self.assertEqual(fk.index_name("system/rom/JD_message_2"), "system/rom/JD_message_rom_2.idx")
        self.assertEqual(fk.index_name("event/rom/ev_msg1"), "event/rom/ev_msg1_rom.idx")
        self.assertEqual(fk.index_name("char/rom/pak/UnitCg"), "char/rom/rom_idx/UnitCg.rom_idx")


# A made-up character list: code 1 = ' ', 2 = 'A', 3 = 'B', 4 = 'é', 5 = '{', 6 = 'A' again.
TABLE = "﻿ ABé{A".encode("utf-8") + b"\0\0"


def group(strings, flags=None, pad=0):
    flags = flags or [0] * len(strings)
    head, body = bytearray(struct.pack("<H", len(strings))), bytearray()
    base = 2 + 10 * len(strings)
    for s, f in zip(strings, flags):
        head += struct.pack("<IIH", len(s) + 1, base + len(body), f)
        body += s + b"\0"
    return bytes(head + body + b"\0" * pad)


class TextTests(unittest.TestCase):
    def setUp(self):
        self.cs = fx.Charset(TABLE)

    def test_decode_and_encode(self):
        raw = bytes([2, 1, 3, 4, 0xC0, 0x00, 2, 0x99, 5, 0xC1])
        text = self.cs.decode(raw)
        self.assertEqual(text, "{X:02} Bé{C0:00}{X:02}{X:99}{X:05}{C1}")   # 'A' and '{' are ambiguous
        self.assertEqual(self.cs.encode(text), raw)

    def test_group_round_trip_and_edit(self):
        data = group([bytes([3, 1, 3]), bytes([3, 0xC1]), b""], flags=[0, 2, 1], pad=2)
        doc = fx.dump_group(data, self.cs)
        self.assertEqual([m["text"] for m in doc["messages"]], ["B B", "B{C1}", ""])
        self.assertEqual(fx.pack_group(doc, self.cs), data)
        doc["messages"][0]["text"] = "BBBB B"
        edited = fx.pack_group(doc, self.cs)
        again = fx.dump_group(edited, self.cs)
        self.assertEqual([m["text"] for m in again["messages"]], ["BBBB B", "B{C1}", ""])
        self.assertEqual([m["flags"] for m in again["messages"]], [0, 2, 1])

    def test_shorter_text_relayout(self):
        data = group([bytes([3] * 9), bytes([3, 0xC1])], pad=1)
        doc = fx.dump_group(data, self.cs)
        doc["messages"][0]["text"] = "B"
        out = fx.pack_group(doc, self.cs)
        self.assertEqual(len(out) % 4, 0)
        self.assertEqual([m["text"] for m in fx.dump_group(out, self.cs)["messages"]], ["B", "B{C1}"])

    def test_quest_text_prefix(self):
        data = b"\0\0" + group([bytes([2, 3])])
        doc = fx.dump_group(data, self.cs)
        self.assertEqual(doc["prefix"], "0000")
        self.assertEqual(fx.pack_group(doc, self.cs), data)

    def test_rejects_non_text(self):
        with self.assertRaises(ValueError):
            fx.parse_group(struct.pack("<H", 0) + b"\x01" * 40)

    def _edit(self, strings, edits, siblings=()):
        """Pack made-up strings, change some of them, and run the checks."""
        idx, pak = build_pak([group(strings, pad=-len(group(strings)) % 4)])
        pak = fk.Pak.from_files(idx, pak)
        doc = {"groups": [dict(fx.dump_group(pak.members[0].data, self.cs), member=0)]}
        for k, text in edits.items():
            doc["groups"][0]["messages"][k]["text"] = text
        result = fxp.apply_edits(pak, doc, self.cs, bytes([0, 0] + [4] * 40), siblings)
        return pak, result

    def test_longer_text_is_stored_and_others_stay(self):
        pak, (changed, errors, warnings) = self._edit([bytes([3, 0xC1]), bytes([3, 3])], {0: "B B B{C1}"})
        self.assertEqual((changed, errors), (1, []))
        self.assertTrue(any("wider" in w or "pixels wide" in w for w in warnings))
        again = fx.dump_group(fk.Pak.from_files(*pak.build()).members[0].data, self.cs)
        self.assertEqual([m["text"] for m in again["messages"]], ["B B B{C1}", "BB"])

    def test_text_limits(self):
        ok = bytes([3] * 61)
        for text, expected in (("B" * 61, []), ("B" * 62, ["characters"]),
                               ("B" * 40 + "{C0:00}" + "B" * 40, []), ("B" * 60 + "{CB:11}", ["characters"])):
            _, (_, errors, _) = self._edit([ok[:5]], {0: text})
            self.assertEqual([any(e in x for x in errors) for e in expected], [True] * len(expected), text)
            self.assertEqual(bool(errors), bool(expected), text)
        wide = fxp.check_message(b"\x03", b"\x03" * 52, bytes([0, 0] + [5] * 40), 999)
        self.assertIn("260 pixels", wide[0][0])

    def test_text_structure_must_stay(self):
        old = bytes([3, 0xC7, 0x01, 3, 0xC8, 0, 3, 0xC8, 0, 0xC1])
        for text in ("B{C7:01}B{C8:00}B{C8:00}", "B{C7:01}B{C8:00}{C1}"):
            pak, (_, errors, _) = self._edit([old], {0: text})
            self.assertTrue(errors, text)
            self.assertEqual(fxp.raw_messages(pak.members[0].data), [old])      # nothing was put in
        _, (_, errors, _) = self._edit([old], {0: "BB{C7:01}BB{C8:00}B{C8:00}{C1}"})
        self.assertEqual(errors, [])
        _, (_, errors, _) = self._edit([b"\x03"], {0: "B{X:00}B"})
        self.assertIn("zero byte", errors[0])

    def test_text_language_siblings(self):
        self.assertEqual(fxp.sibling_bases("a/ev_msg2"), ["a/ev_msg0", "a/ev_msg1", "a/ev_msg3"])

    def test_unknown_character_is_an_error(self):
        with self.assertRaisesRegex(ValueError, "font table"):
            self.cs.encode("Z")


class TableTests(unittest.TestCase):
    SCHEMA = {"record": 8, "names": None, "member": 0,
              "fields": [(0, "u16", "id"), (4, "u16", "price"), (7, "s8", "bonus")]}

    def test_columns_cover_every_byte_once(self):
        cols = ft.columns(self.SCHEMA)
        self.assertEqual([c[2] for c in cols], ["id", "b02", "b03", "price", "b06", "bonus"])

    def test_csv_round_trip_and_edit(self):
        data = bytes(range(1, 17))
        rows = ft.decode_records(data, self.SCHEMA)
        text = ft.rows_to_csv(rows, self.SCHEMA, labels=["one", "two"])
        self.assertEqual(ft.encode_records(ft.csv_to_rows(text), self.SCHEMA), data)
        edited = ft.csv_to_rows(text)
        edited[1]["price"] = "500"
        out = ft.encode_records(edited, self.SCHEMA)
        self.assertEqual(struct.unpack_from("<H", out, 12)[0], 500)
        self.assertEqual(out[:12] + out[14:], data[:12] + data[14:])

    def test_overlapping_fields_rejected(self):
        bad = dict(self.SCHEMA, fields=[(0, "u16", "a"), (1, "u8", "b")])
        with self.assertRaisesRegex(ValueError, "overlaps"):
            ft.columns(bad)

    def test_real_schemas_are_consistent(self):
        for name, schema in ft.SCHEMAS.items():
            self.assertEqual(sum(struct.calcsize(ft.TYPES[t]) for _, t, _ in ft.columns(schema)),
                             schema["record"], name)

    def test_the_ai_script_number_and_the_auction_prizes_have_names(self):
        unit = bytearray(ft.SCHEMAS["battle_units"]["record"])
        unit[0x0D] = 77
        self.assertEqual(ft.decode_records(bytes(unit), ft.SCHEMAS["battle_units"])[0]["ai_script"], 77)
        prizes = struct.pack("<16H", *range(500, 516))      # eight pairs: item, flag it waits for
        for table in ("auction_prizes", "auction_prizes_b"):
            row = ft.decode_records(prizes, ft.SCHEMAS[table])[0]
            self.assertEqual((row["item_1"], row["required_flag_1"], row["item_8"], row["required_flag_8"]),
                             (500, 501, 514, 515))

    def test_every_real_schema_round_trips_synthetic_records(self):
        for name, schema in ft.SCHEMAS.items():
            data = bytes((7 * i + 3) & 0xFF for i in range(3 * schema["record"]))
            rows = ft.decode_records(data, schema)
            text = ft.rows_to_csv(rows, schema)
            self.assertEqual(ft.encode_records(ft.csv_to_rows(text), schema), data, name)

    def test_action_and_quest_field_positions(self):
        action = bytearray(52)
        action[0x03], action[0x0B], action[0x0C], action[0x0D], action[0x0E] = 9, 0, 4, 5, 2
        action[0x15] = 77                      # second effect, effect script ID
        struct.pack_into("<I", action, 0x20, 1 << 28)
        row = ft.decode_records(bytes(action), ft.SCHEMAS["abilities"])[0]
        self.assertEqual((row["mp_cost"], row["aim_reach"], row["aim_area"], row["aim_height"]), (9, 4, 5, 2))
        self.assertEqual((row["effect2_effect"], row["flags"]), (77, 1 << 28))
        quest = bytearray(100)
        struct.pack_into("<H", quest, 0x52, 300 | 5 << 10)
        struct.pack_into("<b", quest, 0x5B, -3)
        row = ft.decode_records(bytes(quest), ft.SCHEMAS["quests"])[0]
        self.assertEqual((row["reward_2_packed"] & 1023, row["reward_2_packed"] >> 10), (300, 5))
        self.assertEqual(row["talent_change_2"], -3)

    def test_quest_result_and_battle_fields(self):
        quest = bytearray(100)
        struct.pack_into("<H", quest, 0x22, 1234)
        struct.pack_into("<HHBB", quest, 0x3A, 700, 60, 1, 5)       # second success record
        struct.pack_into("<HHBB", quest, 0x40, 701, 61, 2, 6)       # first failure record
        quest[0x4E], quest[0x4F] = 8, 20
        row = ft.decode_records(bytes(quest), ft.SCHEMAS["quests"])[0]
        self.assertEqual(row["battle_map"], 1234)
        self.assertEqual([row["success_2_" + k] for k in ("set_flag", "variable", "operation", "value")], [700, 60, 1, 5])
        self.assertEqual([row["failure_1_" + k] for k in ("set_flag", "variable", "operation", "value")], [701, 61, 2, 6])
        self.assertEqual((row["reward_ap_tens"], row["reward_clan_points"]), (8, 20))
        header = bytearray(68)
        header[0], header[2], header[0x1A], header[0x1C], header[0x24:0x28] = 9, 3, 11, 12, bytes([1, 4, 5, 60])
        row = ft.decode_records(bytes(header), ft.SCHEMAS["battle_headers"])[0]
        self.assertEqual((row["law"], row["deploy_facing"], row["deploy11_x"], row["arrival0_x"]), (9, 3, 11, 12))
        self.assertEqual([row["trap0_" + k] for k in ("type", "x", "y", "value")], [1, 4, 5, 60])
        unit = bytearray(60)
        struct.pack_into("<H", unit, 0x18, 400)
        struct.pack_into("<H", unit, 0x22, 401)
        struct.pack_into("<H", unit, 0x30, 402)
        unit[0x39], unit[0x3A] = 7, 5
        row = ft.decode_records(bytes(unit), ft.SCHEMAS["battle_units"])[0]
        self.assertEqual((row["ability_6"], row["second_ability_4"], row["equipment_5"], row["loot_row_6"],
                          row["role_flags"]), (400, 401, 402, 7, 5))

    def test_battle_to_quest_link(self):
        rows = [{"battle": 0, "battle_event": 0}, {"battle": 7, "battle_event": 95}, {"battle": 1, "battle_event": 97}]
        self.assertEqual(ffta2_battles.quest_of_battle(rows), {7: (1, 95), 1: (2, 97)})
        with self.assertRaises(ValueError):
            ffta2_battles.quest_of_battle(rows + [{"battle": 7, "battle_event": 99}])


if __name__ == "__main__":
    unittest.main()
