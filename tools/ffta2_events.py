"""Battle-event triggers from event/rom/ev_all.pak (read-only, partly decoded).

Plain-language summary
----------------------
Each story quest's battle has an *event script* in ``event/rom/ev_all.pak``
whose text sits in the same-numbered member of ``event/rom/ev_msg<lang>.pak``.
Message 0 of that text is the battle objective shown on screen ("Defeat
Klesta!", "Defeat all foes!"). Quest k uses event member 101 + 2k (checked on
story quests 1-11: each objective matches the quest's target).

Layout found so far (from the loader at ARM9 0x02093738 and the data):
  u32 x4 section offsets; sections 0-2 hold a small table of u32 block
  offsets followed by trigger blocks, section 3 (from offset[3]) holds the
  cut-scene and dialogue code. A trigger starts with
      51 00  <type u8>  <subject u16>  65 00  <value u32>  <compare u8>
  followed by its actions (not decoded). Reading of the fields (medium):
    type 5  = a unit's HP percentage; subject 0xC0 + n = enemy unit n of the
              battle's unit list; values seen 90, 75, ..., 5 (the final boss's
              phases) and 40 for the tutorial bird Klesta;
    type 17 = a unit's turn (the tutorial's per-unit lessons);
    type 0  = a counter/variable compare (subject = variable id);
    type 4  = a unit-group count (subject 0x80; "== 0" ends quest 8);
    compare 1 = equal, 0 = any/not-equal, 3 = at or below (inferred).
What the actions after a trigger do (flee, spawn, end the battle) is not
decoded; this tool prints their first bytes.

usage: python -B tools/ffta2_events.py ROM.nds --quest 1 --quest 8 [--update-battles PRIVATE/battles.json]
Output is game data: keep it in the private folder.
"""
from __future__ import annotations

import argparse
import json
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ffta2_pak  # noqa: E402
import ffta2_tables as ft  # noqa: E402
import ffta2_text  # noqa: E402

TRIGGER = re.compile(rb"\x51\x00(.)(..)\x65\x00(....)(.)", re.S)
TYPES = {5: "unit HP %", 17: "unit's turn", 0: "variable", 4: "unit-group count", 18: "flag", 9: "counter",
         14: "flag", 1: "timer?", 6: "?", 8: "?", 16: "?", 30: "?", 25: "?", 2: "?"}
COMPARE = {1: "==", 0: "(any)", 3: "<=", 5: "?", 2: "?"}


def event_member(quest: int) -> int:
    return 101 + 2 * quest


def triggers(data: bytes) -> list:
    if len(data) < 16:
        return []
    code_end = struct.unpack_from("<I", data, 12)[0]
    out = []
    for m in TRIGGER.finditer(data[:code_end]):
        t, subject = m.group(1)[0], struct.unpack("<H", m.group(2))[0]
        value, op = struct.unpack("<I", m.group(3))[0], m.group(4)[0]
        nxt = data.find(b"\x51\x00", m.end())
        nxt = code_end if nxt < 0 else min(nxt, code_end)
        out.append({"offset": m.start(), "type": t, "type_reading": TYPES.get(t, "?"), "subject": subject,
                    "value": value, "compare": op, "compare_reading": COMPARE.get(op, "?"),
                    "action_bytes": data[m.end():min(nxt, m.end() + 24)].hex(" ")})
    return out


def describe(trig: dict, units: list) -> str:
    s = trig["subject"]
    who = "subject 0x%x" % s
    # Only the HP trigger is known to name a battle unit (0xC0 + index).
    if trig["type"] == 5 and 0xC0 <= s < 0xC0 + len(units):
        u = units[s - 0xC0]
        who = "enemy unit %d (%s%s)" % (s - 0xC0, u["job_name"], (" " + u["name"]) if u["name"] else "")
    if trig["type"] == 5:
        return "%s HP %s %d%%" % (who, trig["compare_reading"], trig["value"])
    return "%s: %s %s %d" % (trig["type_reading"], who, trig["compare_reading"], trig["value"])


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="Battle-event triggers per quest (private output only).")
    ap.add_argument("image")
    ap.add_argument("--quest", type=int, action="append", default=[])
    ap.add_argument("--update-battles", help="battles.json from ffta2_battles.py: add objective and triggers")
    args = ap.parse_args(argv)
    src, get = ft._getter(args.image)
    try:
        charset = ffta2_text.Charset(get("menu/font/UseMoji_table.bin"))
        events = ffta2_pak.Pak.from_files(get("event/rom/ev_all_rom.idx"), get("event/rom/ev_all.pak"))
        texts = ffta2_pak.Pak.from_files(get("event/rom/ev_msg0_rom.idx"), get("event/rom/ev_msg0.pak"))
        battles = json.loads(Path(args.update_battles).read_text(encoding="utf-8")) if args.update_battles else None
        if battles is None:
            import ffta2_battles
            battles = ffta2_battles.battles(get)
    finally:
        src.close()

    def objective(member):
        try:
            msg = ffta2_text.dump_group(texts.members[member].data, charset)["messages"][0]["text"] or ""
            return msg.split("{")[0]
        except (ValueError, IndexError):
            return ""
    for b in battles:
        k = b["battle"]
        member = event_member(k)
        if member >= len(events.members) or events.members[member].empty:
            continue
        trig = triggers(events.members[member].data)
        b["event_member"] = member
        b["objective"] = objective(member)
        b["triggers"] = [dict(t, reading=describe(t, b["units"])) for t in trig]
    if args.update_battles:
        Path(args.update_battles).write_text(json.dumps(battles, ensure_ascii=False, indent=1), encoding="utf-8")
    for q in args.quest:
        b = battles[q]
        print("quest/battle %d: objective %r (event member %s)" % (q, b.get("objective"), b.get("event_member")))
        for t in b.get("triggers", []):
            print("   @%04x %s   [actions: %s]" % (t["offset"], t["reading"], t["action_bytes"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
