"""Tests for tools/ffta2_modcheck.py. All tables, texts and mods here are made up."""
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import ffta2_modcheck as mc  # noqa: E402
import ffta2_text as fx  # noqa: E402


def cell(row, new, field="buy_price", table="loot", old=100, **more):
    return dict({"table": table, "row": row, "field": field, "old": old, "new": new}, **more)


def manifest(mod_id, tables=(), texts=(), **more):
    return dict({"format": 1, "id": mod_id, "name": "Test " + mod_id, "version": "1", "tables": list(tables),
                 "texts": list(texts)}, **more)


def mod(mod_id, tables=(), texts=(), files=None, **more):
    doc = manifest(mod_id, tables, texts, **more)
    places, errors, _ = mc.check_manifest(doc)
    assert not errors, errors
    return {"id": mod_id, "doc": doc, "places": places, "files": files or {}}


class FakeGame:
    """Made-up values behind the same questions the cartridge answers."""

    def __init__(self):
        self.charset = fx.Charset("ABCDEF ".encode("utf-8"))
        self.widths = bytes([0, 0] + [4] * 200)
        self.text = bytes([3, 0xC1])

    def rows(self, table):
        fields = [c[2] for c in mc.ft.columns(mc.ft.SCHEMAS[table])]
        return [dict.fromkeys(fields, 100) for _ in range(5)]

    def messages(self, archive, group):
        return [self.text, None] if group == 0 else None

    def group_widest(self, archive, group):
        return 40

    def map_numbers(self):
        return {101, 201}


class ManifestTests(unittest.TestCase):
    def errors(self, doc):
        return " | ".join(mc.check_manifest(doc)[1])

    def test_good_mod(self):
        places, errors, warnings = mc.check_manifest(manifest("cheap-loot", [cell(3, 50, note="cheaper")]))
        self.assertEqual((errors, warnings), ([], []))
        self.assertEqual(list(places), [("table", "loot", 3, "buy_price")])

    def test_mistakes_are_named(self):
        for change, words in ((cell(1, 5, table="nothing"), "unknown table"),
                              (cell(1, 5, field="nothing"), "has no field"),
                              (cell(1, 70000), "from 0 to 65535"), (cell(1, -1), "from 0 to 65535"),
                              (cell(1, True), "whole number"), (cell(1, 1.5), "whole number"),
                              (cell(-1, 5), "row must be"), (cell("1", 5), "row must be"),
                              (cell(1, 5, extra=1), "unknown entry 'extra'"),
                              ({"table": "loot", "row": 1, "field": "buy_price", "new": 5}, "old is missing"),
                              (cell(1, 5, table="battle_headers", field="unit_count"), "cannot be changed"),
                              (cell(1, 5, field="b00"), "use 'buy_price'")):
            self.assertIn(words, self.errors(manifest("bad-mod", [change])), change)
        self.assertIn("changed twice", self.errors(manifest("bad-mod", [cell(1, 5), cell(1, 6)])))
        self.assertIn("format must be", self.errors(dict(manifest("bad-mod"), format=2)))
        self.assertIn("id must be", self.errors(manifest("../up")))
        self.assertIn("unknown entry", self.errors(manifest("bad-mod", old_text="x")))
        self.assertIn("one JSON object", self.errors([]))

    def test_old_text_is_a_fingerprint_only(self):
        good = {"archive": "system/rom/JD_message_0", "group": 0, "message": 0, "old_sha256": "0" * 16, "new": "A"}
        self.assertEqual(self.errors(manifest("words", texts=[good])), "")
        self.assertIn("unknown entry 'old'", self.errors(manifest("words", texts=[dict(good, old="B")])))
        self.assertIn("old_sha256", self.errors(manifest("words", texts=[dict(good, old_sha256="B")])))
        self.assertIn("archive must be", self.errors(manifest("words", texts=[dict(good, archive="../x0")])))

    def test_warnings(self):
        _, errors, warnings = mc.check_manifest(manifest("odd-mod", [cell(1, 100), cell(1, 5, field="b06")]))
        self.assertEqual(errors, [])
        self.assertTrue(any("same" in w for w in warnings) and any("not known" in w for w in warnings))


class CombineTests(unittest.TestCase):
    def test_different_fields_of_one_row_combine_in_any_order(self):
        a, b = mod("aa", [cell(1, 50)]), mod("bb", [cell(1, 7, field="sell_price")])
        one, two = mc.combine([a, b]), mc.combine([b, a])
        self.assertEqual(one, two)
        self.assertEqual((len(one[0]), one[1]), (2, []))
        self.assertTrue(any("row 1 is changed by aa, bb" in n for n in one[2]))
        self.assertEqual(mc.set_id(one[0]), mc.set_id(two[0]))

    def test_conflict_is_reported_and_a_choice_solves_it(self):
        a, b = mod("aa", [cell(1, 50)]), mod("bb", [cell(1, 60)])
        final, errors, _ = mc.combine([a, b])
        self.assertEqual(final, {})
        self.assertIn("aa wants 50; bb wants 60", errors[0])
        final, errors, notes = mc.combine([a, b], {("table", "loot", 1, "buy_price"): "bb"})
        self.assertEqual((errors, [c["new"] for c in final.values()]), ([], [60]))
        _, errors, _ = mc.combine([a, b], {("table", "loot", 1, "buy_price"): "cc"})
        self.assertIn("does not change it", errors[0])

    def test_same_change_twice_is_fine(self):
        final, errors, notes = mc.combine([mod("aa", [cell(1, 50)]), mod("bb", [cell(1, 50)])])
        self.assertEqual((len(final), errors), (1, []))
        self.assertIn("want the same change", notes[0])

    def test_different_old_values(self):
        _, errors, _ = mc.combine([mod("aa", [cell(1, 50)]), mod("bb", [cell(1, 50, old=90)])])
        self.assertIn("different cartridges", errors[0])

    def test_whole_files_needs_and_exclusions(self):
        path = "pc/system/rom/sysdata.pak"
        _, errors, _ = mc.combine([mod("aa", [cell(1, 50)]), mod("bb", files={path: None})])
        self.assertIn("replaces that whole archive", errors[0])
        _, errors, _ = mc.combine([mod("aa", files={path: None}), mod("bb", files={path: None})])
        self.assertIn("CONFLICT", errors[0])
        _, errors, _ = mc.combine([mod("aa", needs=["cc"], conflicts_with=["bb"]), mod("bb")])
        self.assertEqual(len(errors), 2)
        self.assertIn("two mods have the id", mc.combine([mod("aa"), mod("aa")])[1][0])

    def test_set_id_follows_effect_only(self):
        a = mc.combine([mod("aa", [cell(1, 50)])])[0]
        renamed = mc.combine([mod("zz", [cell(1, 50, note="other words")], version="2")])[0]
        other = mc.combine([mod("aa", [cell(1, 51)])])[0]
        self.assertEqual(mc.set_id(a), mc.set_id(renamed))
        self.assertNotEqual(mc.set_id(a), mc.set_id(other))
        self.assertEqual((mc.save_effect(a), mc.save_effect({}), mc.save_effect({}, {"pc/x": None})),
                         ("values", "none", "files"))


class GameTests(unittest.TestCase):
    def check(self, *changes, texts=()):
        return mc.check_against_game(mod("aa", changes, texts)["places"], FakeGame())

    def test_old_value_row_and_reference(self):
        self.assertEqual(self.check(cell(1, 5)), ([], []))
        self.assertIn("expects 99, the cartridge has 100", self.check(cell(1, 5, old=99))[0][0])
        self.assertIn("only rows 0 to 4", self.check(cell(5, 5))[0][0])
        self.assertIn("not a row of jobs", self.check(cell(1, 5, table="battle_units", field="job"))[0][0])
        self.assertEqual(self.check(cell(1, 4, table="battle_units", field="job")), ([], []))
        self.assertIn("no map 102", self.check(cell(1, 102, table="quests", field="battle_map"))[0][0])

    def test_texts(self):
        game = FakeGame()
        shown = game.charset.decode(game.text)
        good = {"archive": "system/rom/JD_message_0", "group": 0, "message": 0,
                "old_sha256": mc.text_fingerprint(game.text), "new": shown[0] * 3 + shown[1:]}
        self.assertEqual(self.check(texts=[good]), ([], []))
        self.assertIn("not the one", self.check(texts=[dict(good, old_sha256="0" * 16)])[0][0])
        self.assertIn("no such message", self.check(texts=[dict(good, message=1)])[0][0])
        self.assertIn("no such message", self.check(texts=[dict(good, group=9)])[0][0])
        self.assertIn("characters", self.check(texts=[dict(good, new=shown[0] * 62 + shown[1:])])[0][0])
        self.assertTrue(self.check(texts=[dict(good, new="\u2603" + shown[1:])])[0])


class FolderTests(unittest.TestCase):
    def folder(self, root, name, doc, files=()):
        d = Path(root) / name
        d.mkdir()
        if doc is not None:
            (d / "mod.json").write_text(doc if isinstance(doc, str) else json.dumps(doc), encoding="utf-8")
        for rel in files:
            (d / rel).parent.mkdir(parents=True, exist_ok=True)
            (d / rel).write_bytes(b"made up")

    def test_folder_selection_and_report(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.folder(tmp, "one", manifest("aa", [cell(1, 50)]))
            self.folder(tmp, "two", manifest("bb", [cell(1, 60)]))
            out = mc.report(tmp)
            self.assertTrue(out["errors"] and out["set_id"] is None)
            before = sorted(p.name for p in Path(tmp).rglob("*"))
            (Path(tmp) / "mods.json").write_text('{"format": 1, "use": ["bb"]}', encoding="utf-8")
            out = mc.report(tmp, FakeGame())
            self.assertEqual((out["mods"], out["errors"], out["changes"]), (["bb"], [], 1))
            (Path(tmp) / "mods.json").write_text(json.dumps({"format": 1, "choices": [
                {"table": "loot", "row": 1, "field": "buy_price", "use": "aa"}]}), encoding="utf-8")
            self.assertEqual(mc.report(tmp)["errors"], [])
            (Path(tmp) / "mods.json").write_text('{"format": 1, "use": ["gone"]}', encoding="utf-8")
            self.assertIn("missing", mc.report(tmp)["errors"][0])
            self.assertEqual(sorted(p.name for p in Path(tmp).rglob("*")), sorted(before + ["mods.json"]))

    def test_broken_and_whole_file_mods(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.folder(tmp, "a", '{"format": 1, "format": 1}')
            self.folder(tmp, "b", "{")
            self.folder(tmp, "c", None, ["pc/x.bin"])
            self.folder(tmp, "d", manifest("dd"), ["pc/y.bin"])
            out = mc.report(tmp)
            self.assertEqual(len(out["errors"]), 3)
            (Path(tmp) / "mods.json").write_text('{"format": 1, "use": ["dd"]}', encoding="utf-8")
            self.folder(tmp, "e", dict(manifest("ee"), id=["not", "text"]))
            self.assertIn("id must be", " ".join(mc.report(tmp)["errors"]))
            (Path(tmp) / "mods.json").unlink()
            self.assertIn("appears twice", out["errors"][0])
            self.assertTrue(any("never share" in w for w in out["warnings"]))
            self.assertEqual(out["save_effect"], "files")


if __name__ == "__main__":
    unittest.main()
