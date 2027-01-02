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
# Affinity order = element IDs 1-8; values 0 weak, 1 normal, 2 half, 3 none, 4 absorb.
for _i in range(8):
    JOB_FIELDS.append((0x21 + _i, "u8", "affinity_%d" % (_i + 1)))
JOB_FIELDS += [(0x29, "u8", "hit_base_physical"), (0x2D, "u8", "hit_base_status"),
               (0x2E, "u8", "ability_set"), (0x30, "u8", "unarmed_power"), (0x32, "u8", "body_size")]

# Four effects per action: a script function ID for each step of the effect.
ACTION_FIELDS = [(0x02, "u8", "element"), (0x03, "u8", "mp_cost"), (0x06, "u16", "power"),
                 (0x0A, "u8", "required_terrain"), (0x0B, "u8", "aim_mode"), (0x0C, "u8", "aim_reach"),
                 (0x0D, "u8", "aim_area"), (0x0E, "u8", "aim_height"), (0x0F, "u8", "command_kind"),
                 (0x20, "u32", "flags"), (0x32, "u16", "follow_up_action")]
for _i in range(4):
    for _k, _s in enumerate(["target_rule", "effect", "hit_rule", "value_rule"]):
        ACTION_FIELDS.append((0x10 + 4 * _i + _k, "u8", "effect%d_%s" % (_i + 1, _s)))
for _i in range(6):
    ACTION_FIELDS += [(0x24 + 2 * _i, "u8", "learn%d_race" % (_i + 1)),
                      (0x25 + 2 * _i, "u8", "learn%d_ap_slot" % (_i + 1))]

ITEM_FIELDS = [(0x00, "u16", "category"), (0x02, "u16", "sort_order"), (0x04, "u8", "element"),
               (0x05, "u8", "weapon_range"), (0x0E, "u16", "buy_price"), (0x10, "u16", "sell_price"),
               (0x12, "u8", "equip_effect"), (0x13, "u8", "attack"), (0x14, "u8", "defense"),
               (0x15, "u8", "magick"), (0x16, "u8", "resistance"), (0x17, "u8", "speed"),
               (0x18, "u8", "evasion"), (0x19, "u8", "move"), (0x1A, "u8", "jump")]
for _i in range(3):
    ITEM_FIELDS += [(0x1B + _i, "u8", "teach_jobs_%d" % (_i + 1)), (0x1E + 2 * _i, "u16", "teach_ability_%d" % (_i + 1))]

# Quest meanings were read from the game's code; see docs/MODDING_DATA_TABLES_01.md 6e.
QUEST_FIELDS = [(0x00, "u8", "kind"), (0x01, "u8", "quest_group"), (0x02, "u8", "rank"), (0x03, "u8", "flags"),
                (0x04, "u16", "min_story_progress"),
                (0x06, "u16", "required_flag"), (0x08, "u16", "required_variable"),
                (0x0A, "u8", "required_variable_min"), (0x0B, "u8", "month"), (0x0C, "u8", "day"),
                (0x0D, "u8", "posting_days"),
                (0x0E, "u16", "required_mastered_ability"), (0x10, "u8", "day_limit"),
                (0x11, "u8", "wait_after_lapse"), (0x12, "u8", "wait_after_result"), (0x13, "u8", "fee_units"),
                (0x14, "u16", "required_item_1"), (0x16, "u8", "required_item_1_count"),
                (0x18, "u16", "required_item_2"), (0x1A, "u8", "required_item_2_count"),
                (0x20, "u8", "location_state_when_accepted"), (0x21, "u8", "location"),
                (0x22, "u16", "battle_map"), (0x24, "u8", "map_variant"), (0x25, "u8", "map_effect"),
                (0x26, "u8", "map_setting_3"), (0x27, "u8", "battle_music"), (0x28, "u8", "event_music"),
                (0x29, "u8", "units_per_destination"), (0x2A, "u8", "dispatch_allowed"),
                (0x2B, "u8", "completion_message"), (0x2C, "u8", "notice_after_completion"),
                (0x2D, "u8", "type_heading"), (0x2E, "u8", "dispatch_difficulty"),
                (0x2F, "u8", "good_job_1"), (0x30, "u8", "good_job_2"),
                (0x31, "u8", "poor_job_1"), (0x32, "u8", "poor_job_2"),
                (0x4C, "u16", "reward_gil"), (0x4E, "u8", "reward_ap_tens"), (0x4F, "u8", "reward_clan_points"),
                (0x58, "u16", "quest_flag"), (0x62, "u8", "stages_in_one_place")]
for _i in range(4):
    # What finishing the quest changes: two records for success, then two for failure or expiry.
    _n = ("success_1", "success_2", "failure_1", "failure_2")[_i]
    QUEST_FIELDS += [(0x1C + _i, "u8", "required_talent_%d" % (_i + 1)),
                     (0x34 + 6 * _i, "u16", _n + "_set_flag"), (0x36 + 6 * _i, "u16", _n + "_variable"),
                     (0x38 + 6 * _i, "u8", _n + "_operation"), (0x39 + 6 * _i, "u8", _n + "_value"),
                     (0x5A + _i, "s8", "talent_change_%d" % (_i + 1)),
                     # item ID in the low 10 bits, count in the high 6 bits
                     (0x50 + 2 * _i, "u16", "reward_%d_packed" % (_i + 1))]

# The battle's map is NOT here: it is the quest's battle_map (proven by code and data, 2026-12-21).
BATTLE_HEADER_FIELDS = [(0x00, "u8", "law"), (0x01, "u8", "unit_count"), (0x02, "u8", "deploy_facing"),
                        (0x03, "u8", "deploy_slots")]
for _i in range(12):
    BATTLE_HEADER_FIELDS += [(0x04 + 2 * _i, "u8", "deploy%d_x" % _i), (0x05 + 2 * _i, "u8", "deploy%d_y" % _i)]
for _i in range(4):
    BATTLE_HEADER_FIELDS += [(0x1C + 2 * _i, "u8", "arrival%d_x" % _i), (0x1D + 2 * _i, "u8", "arrival%d_y" % _i)]
for _i in range(8):
    BATTLE_HEADER_FIELDS += [(0x24 + 4 * _i, "u8", "trap%d_type" % _i), (0x25 + 4 * _i, "u8", "trap%d_x" % _i),
                             (0x26 + 4 * _i, "u8", "trap%d_y" % _i), (0x27 + 4 * _i, "u8", "trap%d_value" % _i)]

BATTLE_UNIT_FIELDS = [(0x00, "u8", "named_character"), (0x01, "u8", "job"), (0x02, "u8", "level_min"),
                      (0x03, "u8", "level_max"), (0x04, "u16", "name_id"), (0x0A, "u8", "x"), (0x0B, "u8", "y"),
                      (0x0C, "u8", "facing"), (0x0D, "u8", "ai_script"),
                      (0x1A, "u8", "second_ability_set"), (0x24, "u16", "reaction"), (0x26, "u16", "passive"),
                      (0x32, "u8", "script_value_1"), (0x33, "u8", "script_value_2"),
                      (0x3A, "u8", "role_flags"), (0x3B, "u8", "more_flags")]
BATTLE_UNIT_FIELDS += [(0x0E + 2 * _i, "u16", "ability_%d" % (_i + 1)) for _i in range(6)]
BATTLE_UNIT_FIELDS += [(0x1C + 2 * _i, "u16", "second_ability_%d" % (_i + 1)) for _i in range(4)]
BATTLE_UNIT_FIELDS += [(0x28 + 2 * _i, "u16", "equipment_%d" % (_i + 1)) for _i in range(5)]
BATTLE_UNIT_FIELDS += [(0x34 + _i, "u8", "loot_row_%d" % (_i + 1)) for _i in range(6)]

# Auction house, sysdata members 27-34; see docs/MODDING_DATA_TABLES_01.md 6g for what is proven.
AUCTION_AREA_FIELDS = [(0x00, "u16", "price"), (0x02, "u8", "tokens_4"), (0x03, "u8", "tokens_3"),
                       (0x04, "u8", "tokens_2"), (0x05, "u8", "tokens_1"), (0x06, "u8", "rival")]
AUCTION_AREA_FIELDS += [(0x0A + _i, "u8", "mark_%d_percent" % (_i + 1)) for _i in range(8)]
AUCTION_AREA_FIELDS += [(0x12 + _i, "u8", "mark_%d_number" % (_i + 1)) for _i in range(8)]
AUCTION_RIVAL_FIELDS = [(0x00, "u16", "min_story_progress"), (0x02, "u16", "required_quest"),
                        (0x04, "u8", "required_area"), (0x2A, "u16", "absent_if_flag")]
AUCTION_RIVAL_FIELDS += [(0x05 + _i, "u8", "chance_region_%d" % _region)
                         for _i, _region in enumerate((2, 5, 9, 10, 17))]
AUCTION_REGION_FIELDS = [(0x00, "u8", "region"), (0x02, "u16", "min_story_progress"),
                         (0x06, "u8", "min_bidders"), (0x07, "u8", "max_bidders")]
AUCTION_REGION_FIELDS += [(0x08 + _i, "u8", "area_%d" % (_i + 1)) for _i in range(5)]
AUCTION_PRIZE_FIELDS = []
for _i in range(8):
    AUCTION_PRIZE_FIELDS += [(4 * _i, "u16", "item_%d" % (_i + 1)), (4 * _i + 2, "u16", "required_flag_%d" % (_i + 1))]

# Schema keys: pak, member (index, or "odd"/"even" for every odd/even member),
# record, fields, names (JD_message group used for the CSV 'name' column),
# name_offset (row + offset = name index) or label_field (a field whose value
# is the name index). The 'name' column is a label only; pack ignores it.
SCHEMAS = {
    "jobs": {"pak": SYSDATA, "member": 1, "record": 72, "names": 1, "fields": JOB_FIELDS},
    "ability_sets": {"pak": SYSDATA, "member": 2, "record": 12, "names": 2,
                     "fields": [(0x00, "u16", "first_member_row"), (0x02, "u16", "last_member_row"),
                                (0x04, "u32", "item_categories_low"), (0x08, "u16", "item_categories_high")]},
    "ability_set_members": {"pak": SYSDATA, "member": 3, "record": 12, "names": 3, "label_field": "ability",
                            "fields": [(0x00, "u16", "ability"), (0x09, "u8", "ap_cost")]},
    "items": {"pak": SYSDATA, "member": 16, "record": 40, "names": 11,
              "fields": ITEM_FIELDS},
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
                  "fields": ACTION_FIELDS},
    "abilities_b": {"pak": SYSDATA, "member": 5, "record": 24, "names": 3, "fields": []},
    "quests": {"pak": SYSDATA, "member": 11, "record": 100, "names": 6,
               "fields": QUEST_FIELDS},
    "quests_b": {"pak": SYSDATA, "member": 39, "record": 100, "names": 6, "fields": []},
    # entrydata: member 2k is battle k's 68-byte header, member 2k+1 its unit list.
    "battle_headers": {"pak": ENTRYDATA, "member": "even", "record": 68, "names": None,
                       "fields": BATTLE_HEADER_FIELDS},
    "battle_units": {"pak": ENTRYDATA, "member": "odd", "record": 60, "names": 0, "label_field": "name_id",
                     "fields": BATTLE_UNIT_FIELDS},
    # Layouts below come from the game's own accessors (count and size are proven);
    # field notes and confidence: docs/MODDING_DATA_TABLES_01.md section 6e.
    "named_characters": {"pak": SYSDATA, "member": 0, "record": 28, "names": 0, "label_field": "name_id",
                         "fields": [(0x10, "u16", "name_id"), (0x12, "u8", "job"),
                                    (0x14, "u16", "job_name_text"), (0x16, "u16", "job_description_text")]},
    "reactions": {"pak": SYSDATA, "member": 6, "record": 4, "names": 3, "name_offset": 822,
                  "fields": [(0x00, "u8", "ap_cost"), (0x01, "u8", "ap_slot")]},
    "passives": {"pak": SYSDATA, "member": 7, "record": 4, "names": 3, "name_offset": 851,
                 "fields": [(0x00, "u8", "ap_cost"), (0x01, "u8", "ap_slot")]},
    "regions": {"pak": SYSDATA, "member": 8, "record": 8, "names": 4,
                "fields": [(0x01, "u8", "first_location"), (0x02, "u8", "last_location")]},
    "locations": {"pak": SYSDATA, "member": 9, "record": 24, "names": 5,
                  "fields": [(0x12, "u8", "hidden_at_start")]},
    "quest_events": {"pak": SYSDATA, "member": 10, "record": 8, "names": 6,
                     "fields": [(0x00, "u16", "battle"), (0x02, "u16", "battle_script"),
                                (0x04, "u16", "battle_event"), (0x06, "u16", "event_before")]},
    "clan_titles": {"pak": SYSDATA, "member": 12, "record": 20, "names": None,
                    "fields": [(0x09, "u8", "quest_fee_discount"), (0x0A, "u8", "shop_discount")]
                    + [(0x0B + 2 * i + k, "u8", "talent_%d_%s" % (i + 1, n))
                       for i in range(4) for k, n in enumerate(["mode", "value"])]},
    "rumors": {"pak": SYSDATA, "member": 13, "record": 12, "names": 8,
               "fields": [(0x02, "u16", "set_variable"), (0x04, "u8", "set_value"),
                          (0x06, "u16", "min_story_progress"), (0x08, "u16", "required_variable"),
                          (0x0A, "u8", "required_variable_min")]},
    "notices": {"pak": SYSDATA, "member": 14, "record": 16, "names": 10,
                "fields": [(0x00, "u16", "required_flag"), (0x06, "u16", "min_story_progress"),
                           (0x08, "u16", "required_variable"), (0x0A, "u8", "required_variable_min"),
                           (0x0B, "u8", "month"), (0x0C, "u8", "day")]},
    "job_changes": {"pak": SYSDATA, "member": 19, "record": 12, "names": 1, "label_field": "job",
                    "fields": [(0x03, "u8", "job"), (0x04, "u8", "only_character_1"),
                               (0x05, "u8", "only_character_2")]},
    "status_rules": {"pak": SYSDATA, "member": 20, "record": 20, "names": None, "fields": []},
    "statuses": {"pak": SYSDATA, "member": 21, "record": 8, "names": 12, "fields": []},
    "random_loot": {"pak": SYSDATA, "member": 24, "record": 8, "names": None,
                    "fields": [(2 * i, "u16", "item_%d" % (i + 1)) for i in range(4)]},
    "bazaar_packs": {"pak": SYSDATA, "member": 25, "record": 44, "names": 53,
                     "fields": [(0x00, "u16", "min_story_progress"), (0x02, "u16", "required_flag")]
                     + [(0x04 + 4 * i, "u16", "item_%d" % (i + 1)) for i in range(10)]},
    "auction_areas": {"pak": SYSDATA, "member": 27, "record": 28, "names": None, "fields": AUCTION_AREA_FIELDS},
    "auction_rivals": {"pak": SYSDATA, "member": 28, "record": 48, "names": None, "fields": AUCTION_RIVAL_FIELDS},
    "auction_awards": {"pak": SYSDATA, "member": 29, "record": 4, "names": None,
                       "fields": [(0x00, "u8", "count_needed"), (0x01, "u8", "award_kind"), (0x02, "u16", "award")]},
    "auction_rival_chances": {"pak": SYSDATA, "member": 30, "record": 4, "names": None,
                              "fields": [(0x00, "u8", "extra_chance")]},
    "auction_tokens": {"pak": SYSDATA, "member": 31, "record": 4, "names": None,
                       "fields": [(0x00, "u8", "strength"), (0x01, "u8", "max_count"), (0x02, "u16", "price")]},
    "auction_regions": {"pak": SYSDATA, "member": 32, "record": 16, "names": None, "fields": AUCTION_REGION_FIELDS},
    "auction_prizes": {"pak": SYSDATA, "member": 33, "record": 32, "names": None, "fields": AUCTION_PRIZE_FIELDS},
    "auction_prizes_b": {"pak": SYSDATA, "member": 34, "record": 32, "names": None, "fields": AUCTION_PRIZE_FIELDS},
    "privileges": {"pak": SYSDATA, "member": 35, "record": 4, "names": 15,
                   "fields": [(0x00, "u16", "marker"), (0x02, "u16", "owned_flag")]},
    "learn_jobs": {"pak": SYSDATA, "member": 36, "record": 4, "names": None,
                   "fields": [(i, "u8", "job_%d" % (i + 1)) for i in range(4)]},
    "start_clans": {"pak": SYSDATA, "member": 44, "record": 16, "names": None,
                    "fields": [(0x00, "u8", "answers"), (0x01, "u8", "talent_3"), (0x02, "u8", "talent_4"),
                               (0x03, "u8", "talent_1"), (0x04, "u8", "talent_2")]
                    + [(0x06 + 2 * i, "u16", "set_flag_%d" % (i + 1)) for i in range(5)]},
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
