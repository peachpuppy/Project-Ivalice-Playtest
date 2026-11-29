"""Dump FFTA2 data tables to editable CSV and pack them back byte-identically.

Plain-language summary
----------------------
The game's rule tables (jobs, items, abilities, quests, ...) live in
``system/rom/sysdata.pak`` inside pc.bin; the per-battle unit lists live in
``system/rom/entrydata.pak``. Each table is a list of fixed-size records.
This tool turns one table into a CSV file (one row per record, one column
per field) that a spreadsheet can edit, and turns the CSV back into the
exact bytes. Fields whose meaning is not known yet are kept as plain byte
columns (``b2A`` = the byte at record offset 0x2A), so nothing is lost and
an unedited CSV packs back to the identical table.

What each known field means, and how sure we are, is documented in
``docs/MODDING_DATA_TABLES_01.md``. The schemas below hold only offsets and
field names (formats, not game data).

Usage (outputs go to the private folder, never the repository)::

    python -B tools/ffta2_tables.py ROM.nds dump jobs  OUT.csv
    python -B tools/ffta2_tables.py ROM.nds pack jobs  IN.csv  OUT_DIR
    python -B tools/ffta2_tables.py ROM.nds check                      # round-trip every table

``pack`` writes the rebuilt ``sysdata.pak`` (or ``entrydata.pak``) plus its
``_rom.idx`` into OUT_DIR, named by their pc.bin paths, ready for the mod
folder (see docs/DESIGN_MOD_LOADER_01.md).
"""
from __future__ import annotations

import argparse
import csv
import io
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ffta2_pak  # noqa: E402

SYSDATA = "system/rom/sysdata"
ENTRYDATA = "system/rom/entrydata"
JD_MESSAGE = "system/rom/JD_message_0"   # English menu text (language 0)

TYPES = {"u8": "<B", "s8": "<b", "u16": "<H", "s16": "<h", "u32": "<I"}

# Field = (offset, type, name). Confidence notes live in the doc.
STAT_NAMES = ["hp", "mp", "speed", "attack", "defense", "magick", "resistance"]
JOB_FIELDS = [(0x00, "u16", "seq_a"), (0x02, "u16", "seq_b"), (0x0E, "u8", "race"),
              (0x11, "u8", "move"), (0x12, "u8", "jump")]
for _i, _s in enumerate(STAT_NAMES):
    JOB_FIELDS += [(0x13 + 2 * _i, "u8", _s + "_base"), (0x14 + 2 * _i, "u8", _s + "_growth")]
JOB_FIELDS += [(0x2E, "u16", "ability_set")]

BATTLE_HEADER_FIELDS = [(0x00, "u8", "map_index"), (0x01, "u8", "unit_count"), (0x03, "u8", "deploy_slots")]
for _i in range(16):
    BATTLE_HEADER_FIELDS += [(0x04 + 2 * _i, "u8", "deploy%d_x" % _i), (0x05 + 2 * _i, "u8", "deploy%d_y" % _i)]

# Schema keys: pak, member (index, or "odd"/"even" for every odd/even member),
# record, fields, names (JD_message group used for the CSV 'name' column),
# name_offset (row + offset = name index) or label_field (a field whose value
# is the name index). The 'name' column is a label only; pack ignores it.
SCHEMAS = {
    "jobs": {"pak": SYSDATA, "member": 1, "record": 72, "names": 1, "fields": JOB_FIELDS},
    "ability_sets": {"pak": SYSDATA, "member": 2, "record": 12, "names": 2,
                     "fields": [(0x00, "u16", "first_member_row"), (0x02, "u16", "last_member_row")]},
    "ability_set_members": {"pak": SYSDATA, "member": 3, "record": 12, "names": 3, "label_field": "ability",
                            "fields": [(0x00, "u16", "ability")]},
    "items": {"pak": SYSDATA, "member": 16, "record": 40, "names": 11,
              "fields": [(0x00, "u16", "category"), (0x02, "u16", "sort_order"),
                         (0x0E, "u16", "buy_price"), (0x10, "u16", "sell_price")]},
    "consumables": {"pak": SYSDATA, "member": 17, "record": 8, "names": 11, "name_offset": 412,
                    "fields": [(0x00, "u16", "buy_price"), (0x02, "u16", "sell_price"),
                               (0x04, "u16", "item_ability")]},
    "loot": {"pak": SYSDATA, "member": 18, "record": 8, "names": 11, "name_offset": 431,
             "fields": [(0x00, "u16", "buy_price"), (0x02, "u16", "sell_price"),
                        (0x04, "u8", "loot_category"), (0x05, "u8", "grade")]},
    "bazaar_recipes": {"pak": SYSDATA, "member": 26, "record": 8, "names": 11,
                       "fields": [(0x00, "u16", "loot_1"), (0x02, "u16", "loot_2"),
                                  (0x04, "u16", "loot_3"), (0x06, "u16", "loot_4")]},
    "abilities": {"pak": SYSDATA, "member": 4, "record": 52, "names": 3,
                  "fields": [(0x06, "u16", "power")]},
    "abilities_b": {"pak": SYSDATA, "member": 5, "record": 24, "names": 3, "fields": []},
    "quests": {"pak": SYSDATA, "member": 11, "record": 100, "names": 6,
               "fields": [(0x4C, "u16", "reward_gil")]},
    "quests_b": {"pak": SYSDATA, "member": 39, "record": 100, "names": 6, "fields": []},
    # entrydata: member 2k is battle k's 68-byte header, member 2k+1 its unit list.
    "battle_headers": {"pak": ENTRYDATA, "member": "even", "record": 68, "names": None,
                       "fields": BATTLE_HEADER_FIELDS},
    "battle_units": {"pak": ENTRYDATA, "member": "odd", "record": 60, "names": 0, "label_field": "name_id",
                     "fields": [(0x01, "u8", "job"), (0x02, "u8", "level_min"), (0x03, "u8", "level_max"),
                                (0x04, "u16", "name_id"), (0x0A, "u8", "x"), (0x0B, "u8", "y"),
                                (0x0E, "u16", "ability_1"), (0x10, "u16", "ability_2"),
                                (0x12, "u16", "ability_3")]},
}


def columns(schema: dict) -> list:
    """Ordered (offset, type, name) covering every byte of the record once."""
    size = schema["record"]
    covered = {}
    for off, typ, name in schema["fields"]:
        width = struct.calcsize(TYPES[typ])
        for k in range(off, off + width):
            if k in covered or k >= size:
                raise ValueError("field %s overlaps or overruns the record" % name)
            covered[k] = name
    out = list(schema["fields"])
    for k in range(size):
        if k not in covered:
            out.append((k, "u8", "b%02X" % k))
    return sorted(out)


def decode_records(data: bytes, schema: dict) -> list:
    size = schema["record"]
    if len(data) % size:
        raise ValueError("table size %d is not a multiple of %d" % (len(data), size))
    cols = columns(schema)
    rows = []
    for r in range(len(data) // size):
        rec = data[r * size:(r + 1) * size]
        rows.append({name: struct.unpack_from(TYPES[typ], rec, off)[0] for off, typ, name in cols})
    return rows


def encode_records(rows: list, schema: dict) -> bytes:
    cols = columns(schema)
    out = bytearray()
    for row in rows:
        rec = bytearray(schema["record"])
        for off, typ, name in cols:
            struct.pack_into(TYPES[typ], rec, off, int(row[name]))
        out += rec
    return bytes(out)


def rows_to_csv(rows: list, schema: dict, labels=None, extra=None) -> str:
    cols = [c[2] for c in columns(schema)]
    head = ["row"] + (["member"] if extra else []) + (["name"] if labels is not None else []) + cols
    buf = io.StringIO()
    w = csv.writer(buf, lineterminator="\n")
    w.writerow(head)
    for i, row in enumerate(rows):
        line = [i]
        if extra:
            line.append(extra[i])
        if labels is not None:
            line.append(labels[i] if i < len(labels) else "")
        w.writerow(line + [row[c] for c in cols])
    return buf.getvalue()


def csv_to_rows(text: str) -> list:
    """Rows in file order. The 'name' column is a label only and is ignored."""
    return list(csv.DictReader(io.StringIO(text)))


# ------------------------------------------------------------ pak plumbing
def load_pak(get, base):
    return ffta2_pak.Pak.from_files(get(ffta2_pak.index_name(base)), get(base + ".pak"))


def table_bytes(pak, schema):
    """(bytes, member_list) of the table; "odd"/"even" joins several members."""
    if isinstance(schema["member"], int):
        return pak.members[schema["member"]].data, None
    parity = 1 if schema["member"] == "odd" else 0
    members = [i for i, m in enumerate(pak.members) if i % 2 == parity and not m.empty]
    for i in members:
        if len(pak.members[i].data) % schema["record"]:
            raise ValueError("member %d is not a whole number of %d-byte records" % (i, schema["record"]))
    blob, owner = bytearray(), []
    for i in members:
        blob += pak.members[i].data
        owner += [i] * (len(pak.members[i].data) // schema["record"])
    return bytes(blob), owner


def put_table(pak, schema, data, owner):
    if isinstance(schema["member"], int):
        pak.members[schema["member"]].data = data
        return
    size = schema["record"]
    by_member = {}
    for k, m in enumerate(owner):
        by_member.setdefault(m, bytearray()).extend(data[k * size:(k + 1) * size])
    for m, blob in by_member.items():
        pak.members[m].data = bytes(blob)


def label_rows(names: list, rows: list, schema: dict) -> list:
    """The CSV 'name' column for each row (a label; pack ignores it)."""
    def name(k):
        return names[k] if 0 <= k < len(names) else ""
    if "label_field" in schema:
        return [name(int(r[schema["label_field"]])) for r in rows]
    off = schema.get("name_offset", 0)
    return [name(i + off) for i in range(len(rows))]


def labels_for(get, schema, rows):
    if schema["names"] is None:
        return None
    import ffta2_text
    charset = ffta2_text.Charset(get("menu/font/UseMoji_table.bin"))
    group = load_pak(get, JD_MESSAGE).members[schema["names"]].data
    names = [m["text"] or "" for m in ffta2_text.dump_group(group, charset)["messages"]]
    return label_rows(names, rows, schema)


def _getter(image):
    import ffta2_pack
    import nitrofs_list
    _, index, bin_file = ffta2_pack.open_pack(image)
    src = nitrofs_list.Source(image)

    def get(name):
        e = index.lookup(name)
        if e is None:
            raise KeyError(name)
        return src.read(bin_file["rom_offset"] + e.offset, e.size)
    return src, get


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="FFTA2 data tables <-> CSV (private output only).")
    ap.add_argument("image")
    sub = ap.add_subparsers(dest="cmd", required=True)
    d = sub.add_parser("dump")
    d.add_argument("table", choices=sorted(SCHEMAS))
    d.add_argument("out")
    p = sub.add_parser("pack")
    p.add_argument("table", choices=sorted(SCHEMAS))
    p.add_argument("csv")
    p.add_argument("out_dir")
    sub.add_parser("check")
    args = ap.parse_args(argv)
    src, get = _getter(args.image)
    try:
        if args.cmd == "check":
            ok = True
            for name, schema in sorted(SCHEMAS.items()):
                pak = load_pak(get, schema["pak"])
                data, owner = table_bytes(pak, schema)
                rows = decode_records(data, schema)
                text = rows_to_csv(rows, schema, labels_for(get, schema, rows), owner)
                again = encode_records(csv_to_rows(text), schema)
                put_table(pak, schema, again, owner)
                idx2, pak2 = pak.build()
                same = (again == data and idx2 == get(ffta2_pak.index_name(schema["pak"]))
                        and pak2 == get(schema["pak"] + ".pak"))
                ok &= same
                print("%-12s %5d records x %3d bytes: round trip %s" % (
                    name, len(rows), schema["record"], "IDENTICAL" if same else "DIFFERENT"))
            return 0 if ok else 1
        schema = SCHEMAS[args.table]
        pak = load_pak(get, schema["pak"])
        data, owner = table_bytes(pak, schema)
        if args.cmd == "dump":
            rows = decode_records(data, schema)
            text = rows_to_csv(rows, schema, labels_for(get, schema, rows), owner)
            Path(args.out).write_text(text, encoding="utf-8")
            print("wrote %d rows" % (len(data) // schema["record"]))
            return 0
        rows = csv_to_rows(Path(args.csv).read_text(encoding="utf-8"))
        if len(rows) != len(data) // schema["record"]:
            raise SystemExit("row count changed; adding or removing rows is not supported yet")
        put_table(pak, schema, encode_records(rows, schema), owner)
        idx_bytes, pak_bytes = pak.build()
        out = Path(args.out_dir)
        for rel, blob in ((ffta2_pak.index_name(schema["pak"]), idx_bytes), (schema["pak"] + ".pak", pak_bytes)):
            target = out / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(blob)
            print("wrote", target)
        return 0
    finally:
        src.close()


if __name__ == "__main__":
    sys.exit(main())
