"""Battle-event triggers from event/rom/ev_all.pak (read-only).

Plain-language summary
----------------------
Each story quest's battle has an *event script* in ``event/rom/ev_all.pak``
whose text sits in the same-numbered member of ``event/rom/ev_msg<lang>.pak``.
Message 0 of that text is the battle objective shown on screen ("Defeat
Klesta!", "Defeat all foes!"). Which event member a quest uses is stored in
sysdata member 10 ("quest_events"); corrected 2026-12-21: the old rule
"101 + 2 x quest" is wrong for most quests.

A trigger is two script commands, one after the other (the whole script
language is in tools/ffta2_event_scripts.py):
      51 00  <type u8>  <subject u16>          ask for a value
      65 00  <value u32>  <compare u8>  <s16>  jump when the comparison is true
The jump goes PAST the actions. So the actions run when the comparison is
false: "HP % >= 40, then jump" means the actions run below 40, not at 40.
(Read from the game's code at ARM9 0x0211344C. Until 2026-12-29 this tool
said "HP <= 40" and showed "==" for "is not equal".)
    type 5  = a unit's HP percentage; subject 0xC0 + n = enemy unit n of the
              battle's unit list;
    type 17 = is this unit the acting unit (the tutorial's per-unit lessons);
    type 0  = a variable (subject = variable number);
    type 4  = a unit's HP.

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

TRIGGER = re.compile(rb"\x51\x00(.)(..)\x65\x00(....)(.)..", re.S)
TYPES = {0: "variable", 1: "story progress", 4: "unit HP", 5: "unit HP %", 13: "constant", 14: "unit's battle flag",
         17: "is the acting unit", 20: "variable", 25: "items owned", 27: "quest state"}
# The script jumps over the actions when "value == n", "value >= n" and so on is true.
# These are the opposites: what must hold for the actions to run.
ACTIONS_RUN_WHEN = {0: "==", 1: "!=", 2: "<=", 3: "<", 4: ">=", 5: ">"}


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
                    "value": value, "compare": op, "compare_reading": ACTIONS_RUN_WHEN.get(op, "?"),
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
        if battles and "quest" not in battles[0]:
            raise SystemExit("this battles.json comes from an older tool version; write a new one with ffta2_battles.py")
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
        member = b.get("event_member")
        if member is None or member >= len(events.members) or events.members[member].empty:
            continue
        trig = triggers(events.members[member].data)
        b["objective"] = objective(member)
        b["triggers"] = [dict(t, reading=describe(t, b["units"])) for t in trig]
    if args.update_battles:
        Path(args.update_battles).write_text(json.dumps(battles, ensure_ascii=False, indent=1), encoding="utf-8")
    by_quest = {b["quest"]: b for b in battles if b.get("quest")}
    for q in args.quest:
        if q not in by_quest:
            print("quest %d: no battle" % q)
            continue
        b = by_quest[q]
        print("quest %d, battle %d: objective %r (event member %s)" % (
            q, b["battle"], b.get("objective"), b.get("event_member")))
        for t in b.get("triggers", []):
            print("   @%04x %s   [actions: %s]" % (t["offset"], t["reading"], t["action_bytes"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
