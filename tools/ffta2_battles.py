"""List every battle's setup from system/rom/entrydata.pak (read-only).

Plain-language summary
----------------------
For each of the 400 battles this prints the header (map index, number of
units, deploy slots) and every placed unit: job (with its name), level
range, name, three abilities, position, and the raw bytes whose meaning is
not known yet but that look like per-unit flags (0x3A) or percentages
(0x32, 0x33). It is meant to help the campaign check a battle before using
an HP test aid.

Battle k belongs to quest k (checked on story quests 1-11: each battle's
units match its quest, e.g. 1 "Stranger in the Woods" = Klesta and two
Cockatrices, 8 "Pearls in the Deep" = the Flowsand Lord). Unit byte 0x3A
looks like flags (medium): 1 = the quest's named target (a "defeat X"
objective), 2 = an ally/guest slot (no job), 4 = a reinforcement that is
not on the field at the start (battle 8's run-111 formation dump holds 3 of
its 5 units: exactly those without flag 4).

What it does NOT know yet (see docs/MODDING_DATA_TABLES_01.md): which bytes,
if any, hold a battle's victory condition or scripted HP-threshold, turn or
flee triggers. Those are not in the per-unit or header fields named so far,
nor in event/rom/btscr_all.pak (its 22 scripts are developer debug
printouts). They are most likely in the event scripts (event/rom/ev_all.pak,
not decoded) or behind the battle scripts' native command IDs (not mapped).

usage: python -B tools/ffta2_battles.py ROM.nds --json OUT.json [--battle N ...] [--job-name NAME ...]
Output is game data: write it to the private folder only.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ffta2_tables as ft  # noqa: E402
import ffta2_text  # noqa: E402


def battles(get) -> list:
    charset = ffta2_text.Charset(get("menu/font/UseMoji_table.bin"))
    jd = ft.load_pak(get, ft.JD_MESSAGE)

    def names(group):
        return [m["text"] or "" for m in ffta2_text.dump_group(jd.members[group].data, charset)["messages"]]
    unit_names, job_names, ability_names = names(0), names(1), names(3)
    entry = ft.load_pak(get, ft.ENTRYDATA)
    out = []
    for k in range(len(entry.members) // 2):
        h = ft.decode_records(entry.members[2 * k].data, ft.SCHEMAS["battle_headers"])[0]
        raw = entry.members[2 * k + 1].data
        units = ft.decode_records(raw, ft.SCHEMAS["battle_units"]) if raw else []
        rows = []
        for i, u in enumerate(units):
            rec = raw[60 * i:60 * i + 60]
            pick = lambda table, n: table[n] if 0 <= n < len(table) else "?"  # noqa: E731
            rows.append({
                "job": u["job"], "job_name": pick(job_names, u["job"]),
                "level": [u["level_min"], u["level_max"]],
                "name_id": u["name_id"], "name": pick(unit_names, u["name_id"]) if u["name_id"] else "",
                "abilities": [[a, pick(ability_names, a)] for a in (u["ability_1"], u["ability_2"], u["ability_3"]) if a],
                "x": u["x"], "y": u["y"],
                "flags_3a": rec[0x3A], "b32": rec[0x32], "b33": rec[0x33],
                "roles": [r for bit, r in ((1, "target"), (2, "ally/guest"), (4, "reinforcement"))
                          if rec[0x3A] & bit],
            })
        deploy = [[h["deploy%d_x" % i], h["deploy%d_y" % i]] for i in range(16) if h["deploy%d_x" % i] != 0xFF]
        out.append({"battle": k, "map_index": h["map_index"], "unit_count": h["unit_count"],
                    "deploy_slots": h["deploy_slots"], "deploy_tiles": deploy, "units": rows})
    return out


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="List battle setups (private output only).")
    ap.add_argument("image")
    ap.add_argument("--json", help="write all battles here (private folder)")
    ap.add_argument("--battle", type=int, action="append", default=[], help="print this battle")
    ap.add_argument("--job-name", action="append", default=[], help="print battles with a unit of this job")
    args = ap.parse_args(argv)
    src, get = ft._getter(args.image)
    try:
        rows = battles(get)
    finally:
        src.close()
    if args.json:
        Path(args.json).write_text(json.dumps(rows, ensure_ascii=False, indent=1), encoding="utf-8")
    wanted = set(args.battle)
    for b in rows:
        jobs = {u["job_name"] for u in b["units"]}
        if b["battle"] in wanted or any(j in jobs for j in args.job_name):
            print("battle %d: map %d, %d units, %d deploy slots" % (b["battle"], b["map_index"], b["unit_count"],
                                                                     b["deploy_slots"]))
            for u in b["units"]:
                print("   %-16s lv %d-%d %-16s %-22s abilities=%s" % (
                    u["job_name"], u["level"][0], u["level"][1], u["name"], ",".join(u["roles"]) or "-",
                    [a[1] for a in u["abilities"]]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
