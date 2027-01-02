"""Check FFTA2 mods written as small change lists (``mod.json``).

Plain-language summary
----------------------
A mod says "table X, row 12, field price: 100 becomes 120". It does not carry
the table. This tool reads every ``mod.json`` in a mods folder and reports:

* mistakes inside one mod (unknown table or field, value too large ...);
* conflicts between mods (two of them want different values in one place);
* with ``--rom``, whether the old values are really what the cartridge has,
  whether the rows exist, and whether changed text fits the game's limits.

It only reads. It builds nothing, and the game does not know about it. The
format is described in ``docs/DESIGN_MOD_FORMAT_01.md``.

usage:
  python -B tools/ffta2_modcheck.py MODS_DIR [--rom ROM.nds] [--json REPORT.json]
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ffta2_tables as ft  # noqa: E402
import ffta2_textpack as fxp  # noqa: E402

FORMAT = 1
MANIFEST, SELECTION = "mod.json", "mods.json"
MAX_FILE = 4 << 20                       # a change list is small; anything bigger is a mistake
MANY_CHANGES = 2000
RANGES = {"u8": (0, 0xFF), "s8": (-0x80, 0x7F), "u16": (0, 0xFFFF), "s16": (-0x8000, 0x7FFF),
          "u32": (0, 0xFFFFFFFF)}
TOP_KEYS = {"format", "id", "name", "version", "author", "description", "needs", "conflicts_with",
            "tables", "texts"}
CELL_KEYS, TEXT_KEYS = {"table", "row", "field", "old", "new", "note"}, {
    "archive", "group", "message", "old_sha256", "new", "note"}
ID_RE = re.compile(r"[a-z0-9][a-z0-9-]{1,39}")
HASH_RE = re.compile(r"[0-9a-f]{16}")
ARCHIVE_RE = re.compile(r"(system|event)/rom/[A-Za-z_]{1,24}[0-9]")

# Fields that must match the size of something else in the game's files.
FIXED_FIELDS = {("battle_headers", "unit_count"): "it must equal the number of units stored for the battle"}
# Fields that name a row of another table: the new value must be an existing row.
REFERENCES = {("battle_units", "job"): "jobs", ("battle_units", "named_character"): "named_characters",
              ("named_characters", "job"): "jobs", ("job_changes", "job"): "jobs",
              ("ability_set_members", "ability"): "abilities", ("quest_events", "battle"): "battle_headers",
              ("jobs", "ability_set"): "ability_sets",
              ("ability_sets", "first_member_row"): "ability_set_members",
              ("ability_sets", "last_member_row"): "ability_set_members"}
for _i in range(4):
    REFERENCES["learn_jobs", "job_%d" % (_i + 1)] = "jobs"


class ManifestError(ValueError):
    pass


def text_fingerprint(raw: bytes) -> str:
    """Short check value of a message as stored, used instead of the game's text."""
    return hashlib.sha256(raw).hexdigest()[:16]


def _no_duplicates(pairs):
    out = {}
    for k, v in pairs:
        if k in out:
            raise ManifestError("the key %r appears twice" % k)
        out[k] = v
    return out


def read_json(path: Path):
    if path.stat().st_size > MAX_FILE:
        raise ManifestError("the file is larger than %d MiB" % (MAX_FILE >> 20))
    try:
        return json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=_no_duplicates)
    except (UnicodeDecodeError, json.JSONDecodeError, RecursionError) as exc:
        raise ManifestError("not a readable JSON file: %s" % exc)


def _whole(v) -> bool:
    return isinstance(v, int) and not isinstance(v, bool)


def field_type(table: str, field: str):
    """The type of a field, or None. Raises ManifestError with the reason when unknown."""
    if table not in ft.SCHEMAS:
        raise ManifestError("unknown table %r" % table)
    cols = ft.columns(ft.SCHEMAS[table])
    for _, typ, name in cols:
        if name == field:
            return typ
    m = re.fullmatch(r"b([0-9A-F]{2})", str(field))
    if m:
        at = int(m.group(1), 16)
        for off, typ, name in cols:
            if off <= at < off + struct.calcsize(ft.TYPES[typ]):
                raise ManifestError("field %s of %s now has a name: use %r" % (field, table, name))
    raise ManifestError("table %s has no field %r" % (table, field))


def check_manifest(doc) -> tuple:
    """(places, errors, warnings). places maps ("table", t, row, field) and
    ("text", archive, group, message) to the change."""
    places, errors, warnings = {}, [], []
    if not isinstance(doc, dict):
        return places, ["the file must hold one JSON object"], warnings
    for k in sorted(set(doc) - TOP_KEYS):
        errors.append("unknown entry %r" % k)
    if doc.get("format") != FORMAT or not _whole(doc.get("format")):
        errors.append("format must be %d" % FORMAT)
    if not isinstance(doc.get("id"), str) or not ID_RE.fullmatch(doc["id"]):
        errors.append("id must be 2 to 40 small letters, digits and dashes")
    for k in ("name", "version"):
        if not isinstance(doc.get(k), str) or not doc[k].strip():
            errors.append("%s is missing" % k)
    for k in ("needs", "conflicts_with"):
        v = doc.get(k, [])
        if not isinstance(v, list) or not all(isinstance(x, str) for x in v):
            errors.append("%s must be a list of mod ids" % k)
    for part, keys, one in (("tables", CELL_KEYS, _check_cell), ("texts", TEXT_KEYS, _check_text)):
        items = doc.get(part, [])
        if not isinstance(items, list):
            errors.append("%s must be a list" % part)
            continue
        for n, c in enumerate(items):
            where = "%s[%d]" % (part, n)
            if not isinstance(c, dict):
                errors.append(where + ": must be an object")
                continue
            extra = set(c) - keys
            missing = keys - {"note"} - set(c)
            if extra or missing:
                errors.append("%s: %s" % (where, "; ".join(
                    ["unknown entry %r" % k for k in sorted(extra)] + ["%s is missing" % k for k in sorted(missing)])))
                continue
            try:
                key, notes = one(c)
            except ManifestError as exc:
                errors.append("%s: %s" % (where, exc))
                continue
            if key in places:
                errors.append("%s: %s is changed twice in this mod" % (where, describe(key)))
                continue
            places[key] = c
            warnings += ["%s: %s" % (where, x) for x in notes]
    if not places and not errors:
        warnings.append("this mod changes nothing")
    if len(places) > MANY_CHANGES:
        warnings.append("%d changes: a list this long can amount to a copy of a game table" % len(places))
    return places, errors, warnings


def _check_cell(c) -> tuple:
    if not isinstance(c["table"], str) or not isinstance(c["field"], str):
        raise ManifestError("table and field must be text")
    typ = field_type(c["table"], c["field"])
    if not _whole(c["row"]) or c["row"] < 0:
        raise ManifestError("row must be a whole number from 0")
    lo, hi = RANGES[typ]
    for k in ("old", "new"):
        if not _whole(c[k]) or not lo <= c[k] <= hi:
            raise ManifestError("%s must be a whole number from %d to %d" % (k, lo, hi))
    why = FIXED_FIELDS.get((c["table"], c["field"]))
    if why:
        raise ManifestError("%s.%s cannot be changed: %s" % (c["table"], c["field"], why))
    notes = []
    if c["old"] == c["new"]:
        notes.append("old and new are the same")
    if re.fullmatch(r"b[0-9A-F]{2}", c["field"]):
        notes.append("the meaning of %s.%s is not known" % (c["table"], c["field"]))
    return ("table", c["table"], c["row"], c["field"]), notes


def _check_text(c) -> tuple:
    if not isinstance(c["archive"], str) or not ARCHIVE_RE.fullmatch(c["archive"]):
        raise ManifestError("archive must be the path of a text archive, such as system/rom/JD_message_0")
    for k in ("group", "message"):
        if not _whole(c[k]) or c[k] < 0:
            raise ManifestError("%s must be a whole number from 0" % k)
    if not isinstance(c["old_sha256"], str) or not HASH_RE.fullmatch(c["old_sha256"]):
        raise ManifestError("old_sha256 must be the first 16 digits of the old message's SHA-256")
    if not isinstance(c["new"], str):
        raise ManifestError("new must be text")
    return ("text", c["archive"], c["group"], c["message"]), []


def describe(key) -> str:
    if key[0] == "table":
        return "%s row %d %s" % key[1:]
    return "%s group %d message %d" % key[1:]


def archive_of(key) -> str:
    return ft.SCHEMAS[key[1]]["pak"] if key[0] == "table" else key[1]


# ------------------------------------------------------------ several mods
def read_folder(mods_dir) -> tuple:
    """(mods, choices, errors, warnings). A mod is {"id", "doc", "places", "files"}."""
    root = Path(mods_dir)
    mods, errors, warnings, selected, choices = [], [], [], None, {}
    if (root / SELECTION).is_file():
        try:
            selected, choices = _read_selection(read_json(root / SELECTION))
        except ManifestError as exc:
            errors.append("%s: %s" % (SELECTION, exc))
    for folder in sorted(p for p in root.iterdir() if p.is_dir()):
        files = {"%s/%s" % (kind, f.relative_to(folder / kind).as_posix()): f for kind in ("pc", "nitrofs")
                 if (folder / kind).is_dir() for f in sorted((folder / kind).rglob("*")) if f.is_file()}
        path = folder / MANIFEST
        if not path.is_file():
            if files:
                errors.append("%s: whole files without a %s" % (folder.name, MANIFEST))
            continue
        try:
            doc = read_json(path)
        except ManifestError as exc:
            errors.append("%s: %s" % (folder.name, exc))
            continue
        name = doc.get("id") if isinstance(doc, dict) else None
        if selected is not None and isinstance(name, str) and name not in selected:
            continue
        places, e, w = check_manifest(doc)
        errors += ["%s: %s" % (folder.name, x) for x in e]
        warnings += ["%s: %s" % (folder.name, x) for x in w if not (files and x == "this mod changes nothing")]
        if files:
            warnings.append("%s: holds %d whole file(s). They contain game data: never share this mod" % (
                folder.name, len(files)))
        if not e:
            mods.append({"id": doc["id"], "doc": doc, "places": places, "files": files})
    for x in sorted((selected or set()) - {m["id"] for m in mods}):
        errors.append("%s: the chosen mod %r is missing or has errors" % (SELECTION, x))
    return mods, choices, errors, warnings


def _read_selection(doc) -> tuple:
    if not isinstance(doc, dict) or set(doc) - {"format", "use", "choices"} or doc.get("format") != FORMAT:
        raise ManifestError('must hold only "format": %d, "use" and "choices"' % FORMAT)
    use, choices = doc.get("use"), {}
    if use is not None and (not isinstance(use, list) or not all(isinstance(x, str) for x in use)):
        raise ManifestError("use must be a list of mod ids")
    if not isinstance(doc.get("choices", []), list):
        raise ManifestError("choices must be a list")
    for c in doc.get("choices", []):
        try:
            key = (("table", c["table"], c["row"], c["field"]) if "table" in c
                   else ("text", c["archive"], c["group"], c["message"]))
            choices[key] = c["use"]
        except (TypeError, KeyError):
            raise ManifestError("a choice names a place (table, row, field or archive, group, message) and use")
    return None if use is None else set(use), choices


def combine(mods, choices=None) -> tuple:
    """(final places, errors, notes). The order of the mods never matters."""
    choices, errors, notes = dict(choices or {}), [], []
    mods = sorted(mods, key=lambda m: m["id"])
    ids = [m["id"] for m in mods]
    for x in sorted({x for x in ids if ids.count(x) > 1}):
        errors.append("two mods have the id %r" % x)
    for m in mods:
        for x in m["doc"].get("needs", []):
            if x not in ids:
                errors.append("%s needs the mod %r" % (m["id"], x))
        for x in m["doc"].get("conflicts_with", []):
            if x in ids:
                errors.append("%s says it cannot be used with %r" % (m["id"], x))
    wanted, owners = {}, {}
    for m in mods:
        for key, c in m["places"].items():
            wanted.setdefault(key, []).append((m["id"], c))
        for path in m["files"]:
            if path in owners:
                errors.append("CONFLICT: %s is replaced by %s and %s" % (path, owners[path], m["id"]))
            owners[path] = m["id"]
    final = {}
    for key, asks in sorted(wanted.items(), key=lambda kv: repr(kv[0])):
        whole = [owners[p] for p in _archive_files(key) if p in owners]
        if whole:
            errors.append("CONFLICT: %s changes %s, but %s replaces that whole archive" % (
                asks[0][0], describe(key), whole[0]))
        olds = {c["old" if key[0] == "table" else "old_sha256"] for _, c in asks}
        if len(olds) > 1:
            errors.append("%s: the mods %s expect different old values; they were made for different cartridges" % (
                describe(key), ", ".join(i for i, _ in asks)))
        winner = choices.pop(key, None)
        if winner is not None:
            asks = [a for a in asks if a[0] == winner]
            if not asks:
                errors.append("%s: the choice names %r, which does not change it" % (describe(key), winner))
                continue
            notes.append("%s: %s was chosen" % (describe(key), winner))
        news = {c["new"] for _, c in asks}
        if len(news) > 1:
            shown = "; ".join("%s wants %r" % (i, c["new"]) for i, c in asks)
            errors.append("CONFLICT: %s: %s" % (describe(key), shown))
            continue
        if len(asks) > 1:
            notes.append("%s: %s want the same change" % (describe(key), ", ".join(i for i, _ in asks)))
        final[key] = asks[0][1]
    rows = {}
    for key, asks in wanted.items():
        if key[0] == "table":
            rows.setdefault(key[1:3], set()).update(i for i, _ in asks)
    for (table, row), who in sorted(rows.items()):
        if len(who) > 1:
            notes.append("%s row %d is changed by %s" % (table, row, ", ".join(sorted(who))))
    for key in choices:
        notes.append("the choice for %s is not needed" % describe(key))
    return final, errors, notes


def _archive_files(key) -> tuple:
    import ffta2_pak
    base = archive_of(key)
    return "pc/" + base + ".pak", "pc/" + ffta2_pak.index_name(base)


def set_id(final, files=None) -> str:
    """The id of what the mods do together. Names, versions, notes and order do not change it."""
    h = hashlib.sha256(json.dumps(sorted([list(k), c["new"]] for k, c in final.items()),
                                  separators=(",", ":"), ensure_ascii=True).encode("ascii"))
    for path in sorted(files or {}):
        h.update(("\0%s\0" % path).encode("utf-8") + hashlib.sha256(Path(files[path]).read_bytes()).digest())
    return h.hexdigest()[:16]


def save_effect(final, files=None) -> str:
    """How carefully saves must be handled (section 6 of the design)."""
    if files:
        return "files"
    return "values" if any(k[0] == "table" for k in final) else "text" if final else "none"


# ------------------------------------------------------------ against the cartridge
def check_against_game(final, game) -> tuple:
    """(errors, warnings). ``game`` offers rows(table), messages(archive, group),
    group_widest(archive, group), map_numbers(), charset and widths."""
    errors, warnings = [], []
    for key, c in final.items():
        name = describe(key)
        if key[0] == "table":
            rows = game.rows(key[1])
            if key[2] >= len(rows):
                errors.append("%s: the table has only rows 0 to %d" % (name, len(rows) - 1))
                continue
            have = rows[key[2]][key[3]]
            if have != c["old"]:
                errors.append("%s: the mod expects %d, the cartridge has %d" % (name, c["old"], have))
            target = REFERENCES.get((key[1], key[3]))
            if target and c["new"] >= len(game.rows(target)):
                errors.append("%s: %d is not a row of %s" % (name, c["new"], target))
            if key[1] == "quests" and key[3] == "battle_map" and c["new"] and c["new"] not in game.map_numbers():
                errors.append("%s: there is no map %d" % (name, c["new"]))
            continue
        msgs = game.messages(key[1], key[2])
        if msgs is None or key[3] >= len(msgs) or msgs[key[3]] is None:
            errors.append("%s: there is no such message" % name)
            continue
        old = msgs[key[3]]
        if text_fingerprint(old) != c["old_sha256"]:
            errors.append("%s: the old text is not the one the mod expects (the cartridge gives %s)" % (
                name, text_fingerprint(old)))
        try:
            new = game.charset.encode(c["new"])
        except ValueError as exc:
            errors.append("%s: %s" % (name, exc))
            continue
        if fxp._plain_zero(new):
            errors.append(name + ": a zero byte would cut the text short")
        e, w = fxp.check_message(old, new, game.widths, game.group_widest(key[1], key[2]))
        errors += ["%s: %s" % (name, x) for x in e]
        warnings += ["%s: %s" % (name, x) for x in w]
    return errors, warnings


class Cartridge:
    """The read-only view of the owner's own cartridge file used by --rom."""

    def __init__(self, image):
        import ffta2_text
        self.src, self.get = ft._getter(image)
        self.charset = ffta2_text.Charset(self.get("menu/font/UseMoji_table.bin"))
        self.widths = self.get("menu/font/FontWidthTable.bin")
        self._paks, self._rows = {}, {}

    def close(self):
        self.src.close()

    def pak(self, base):
        if base not in self._paks:
            try:
                self._paks[base] = ft.load_pak(self.get, base)
            except KeyError:
                self._paks[base] = None
        return self._paks[base]

    def rows(self, table):
        if table not in self._rows:
            schema = ft.SCHEMAS[table]
            self._rows[table] = ft.decode_records(ft.table_bytes(self.pak(schema["pak"]), schema)[0], schema)
        return self._rows[table]

    def messages(self, archive, group):
        pak = self.pak(archive)
        if pak is None or group >= len(pak.members) or pak.members[group].empty:
            return None
        return fxp.raw_messages(pak.members[group].data)

    def group_widest(self, archive, group):
        found = [self.messages(b, group) for b in [archive] + fxp.sibling_bases(archive)]
        return max((fxp.widest(fxp.measure(r, self.widths)) for m in found if m for r in m if r), default=0)

    def map_numbers(self):
        import ffta2_maps
        return {r["map_number"] for r in ffta2_maps.parse_ctrl(self.get("map/rom/MapCtrl.bin"))["records"]}


def report(mods_dir, game=None) -> dict:
    mods, choices, errors, warnings = read_folder(mods_dir)
    final, e, notes = combine(mods, choices)
    errors += e
    files = {p: f for m in mods for p, f in m["files"].items()}
    if game is not None:
        # Every mod is checked on its own too, so a wrong old value is found even in a losing choice.
        for m in mods:
            e, w = check_against_game(m["places"], game)
            errors += ["%s: %s" % (m["id"], x) for x in e]
            warnings += ["%s: %s" % (m["id"], x) for x in w]
    return {"mods": [m["id"] for m in mods], "errors": errors, "warnings": warnings, "notes": notes,
            "changes": len(final), "set_id": None if errors else set_id(final, files),
            "save_effect": save_effect(final, files), "checked_against_cartridge": game is not None}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="Check mods written as change lists. Reads only.")
    ap.add_argument("mods_dir")
    ap.add_argument("--rom", help="also compare the old values with this cartridge file")
    ap.add_argument("--json", help="write the report here (it can name game values: private folder)")
    args = ap.parse_args(argv)
    if not Path(args.mods_dir).is_dir():
        ap.error("no such folder: %s" % args.mods_dir)
    game = Cartridge(args.rom) if args.rom else None
    try:
        out = report(args.mods_dir, game)
    finally:
        if game:
            game.close()
    for kind in ("errors", "warnings", "notes"):
        for line in out[kind]:
            print("%s: %s" % ("ERROR" if kind == "errors" else kind[:-1], line))
    print("%d mod(s), %d change(s), %d error(s); saves: %s; set id: %s%s" % (
        len(out["mods"]), out["changes"], len(out["errors"]), out["save_effect"], out["set_id"] or "none",
        "" if args.rom else " (not compared with a cartridge)"))
    if args.json:
        Path(args.json).write_text(json.dumps(out, indent=1, ensure_ascii=False), encoding="utf-8")
    return 1 if out["errors"] else 0


if __name__ == "__main__":
    sys.exit(main())
