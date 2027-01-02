"""Read the event scripts of event/rom/ev_all.pak: scenes, dialogue and battle hooks (read-only).

Every quest event is one member of that pak: a list of small commands such as "say line 12",
"set flag 700" or "jump if this unit is out of action". This tool splits a member into its scripts
and prints them, one command on a line. It changes nothing.

How sure we are of each command: docs/MODDING_EVENT_AND_AI_SCRIPTS_01.md

usage:
  python -B tools/ffta2_event_scripts.py ROM.nds check               split every member, print the totals
  python -B tools/ffta2_event_scripts.py ROM.nds list --quest 1      the scripts of quest 1's battle
  python -B tools/ffta2_event_scripts.py ROM.nds list --member 103   the scripts of one member
A listing is game data: keep it in the private folder.
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ffta2_pak  # noqa: E402

# ARM9 address of the command table: {u32 length, u32 function} for each command number. The game's
# interpreter at 0x0209C888 looks every command up here, so the lengths are the game's own.
COMMAND_TABLE = 0x0211A33C
COMMAND_COUNT = 185

HEADER_SIZE = 16
HOOKS, SCENES = 2, 3                 # section numbers: 0 and 1 hold text
FILLER = 0xFF

# Command number: (name, fields after the u16 command number as struct letters, field names).
# Only commands whose function was read; every other one is printed as bytes.
COMMANDS = {
    0x00: ("load_scene_map", "HBB", "map variant effect"),
    0x01: ("begin_scene", "", ""),
    0x02: ("start_thread", "Bi", "thread jump"),
    0x03: ("start_side_thread", "i", "jump"),
    0x04: ("end_thread", "", ""),
    0x08: ("say", "HBB", "line speaker options"),
    0x09: ("wait", "B", "pictures"),
    0x0A: ("wait", "H", "pictures"),
    0x0B: ("wait", "I", "pictures"),
    0x0D: ("ask", "BHH", "query subject extra"),
    0x12: ("battle_music", "H", "music"),
    0x1D: ("ask", "BHHH", "query subject extra extra_2"),
    0x1E: ("end_script", "", ""),
    0x1F: ("jump", "i", "jump"),
    0x20: ("set_flag", "HB", "flag value"),
    0x21: ("set_variable", "HB", "variable value"),
    0x22: ("queue_scene", "h", "scene"),
    0x23: ("next_game_mode", "B", "mode"),
    0x29: ("walk_path", "i", "jump"),
    0x31: ("does_nothing", "H", "unused"),
    0x32: ("does_nothing", "H", "unused"),
    0x35: ("set_story_progress", "H", "value"),
    0x42: ("remove_unit", "B", "unit"),
    0x51: ("ask", "BH", "query subject"),
    0x64: ("jump_if_flag", "Hh", "flag_and_state jump"),
    0x65: ("jump_if_result", "IBh", "value compare jump"),
    0x66: ("jump_if_unit", "HHBh", "unit extra test jump"),
    0x7F: ("set_unit_ai", "BH", "unit ai_script"),
    0x87: ("check_win_or_loss", "", ""),
    0x97: ("jump_if_value", "BBHh", "a b c jump"),
}

COMPARE = ("!=", "==", ">", ">=", "<", "<=")
QUERIES = {0x00: "variable", 0x01: "story progress", 0x04: "unit HP", 0x05: "unit HP %", 0x0D: "constant",
           0x0E: "unit's battle flag", 0x11: "is the acting unit", 0x13: "unit in a rectangle of tiles",
           0x14: "variable for text", 0x15: "unit's AI script", 0x19: "items owned", 0x1B: "quest state"}
UNIT_TESTS = {0: "is out of action", 5: "battle is won", 6: "side has nobody left"}


class EventFormatError(ValueError):
    """The bytes are not an event member as the game expects it."""


def command_lengths(arm9: bytes, arm9_address: int) -> list:
    """The length of every command, command number included, from the user's own game file."""
    start = COMMAND_TABLE - arm9_address
    if start < 0 or start + 8 * COMMAND_COUNT > len(arm9):
        raise EventFormatError("the command table is outside this ARM9 file")
    lengths = [struct.unpack_from("<I", arm9, start + 8 * number)[0] for number in range(COMMAND_COUNT)]
    if not all(2 <= length <= 64 for length in lengths):
        raise EventFormatError("no command table at %#x: another game version?" % COMMAND_TABLE)
    return lengths


def section_bounds(member: bytes) -> list:
    """Start and end of the four sections."""
    if len(member) < HEADER_SIZE:
        raise EventFormatError("too short for an event member")
    starts = list(struct.unpack_from("<4I", member, 0))
    ends = starts[1:] + [len(member)]
    if starts[0] < HEADER_SIZE or any(start > end for start, end in zip(starts, ends)):
        raise EventFormatError("the section offsets are not in order")
    return list(zip(starts, ends))


def script_starts(member: bytes, start: int, end: int) -> list:
    """The offset table at the head of a script section, as offsets in the member.

    The table has no count. It ends where the first script begins, or earlier: some scene
    sections keep walking paths in between. Read as an offset, a path points outside the section."""
    offsets, first_script = [], end - start
    while 4 * (len(offsets) + 1) <= first_script:
        offset = struct.unpack_from("<I", member, start + 4 * len(offsets))[0]
        if offset >= end - start:
            break
        offsets.append(offset)
        first_script = min(first_script, offset)
    return [start + offset for offset in offsets]


def read_commands(member: bytes, start: int, end: int, lengths: list) -> list:
    """Every command from start to end as (offset, number, bytes after the number)."""
    commands = []
    position = start
    while position + 2 <= end:
        number = struct.unpack_from("<H", member, position)[0]
        if number >= len(lengths) or position + lengths[number] > end:
            break
        commands.append((position, number, member[position + 2:position + lengths[number]]))
        position += lengths[number]
    if len(member[position:end].strip(bytes([FILLER]))) or end - position >= 4:
        raise EventFormatError("no known command at %#x" % position)
    return commands


def read_section(member: bytes, section: int, lengths: list) -> dict:
    """The scripts of one section: where each begins and all commands in order."""
    start, end = section_bounds(member)[section]
    if end - start < 4:
        return {"scripts": [], "commands": []}
    scripts = script_starts(member, start, end)
    if not scripts:
        return {"scripts": [], "commands": []}
    return {"scripts": scripts, "commands": read_commands(member, min(scripts), end, lengths)}


def fields_of(number: int, operands: bytes) -> dict | None:
    """The named fields of a command, or None when we have no name for it."""
    if number not in COMMANDS:
        return None
    _, letters, names = COMMANDS[number]
    return dict(zip(names.split(), struct.unpack("<" + letters, operands)))


def jump_target(offset: int, number: int, operands: bytes) -> int | None:
    """Where a command jumps to: the jump counts from the end of the command."""
    fields = fields_of(number, operands)
    if fields is None or "jump" not in fields:
        return None
    return offset + 2 + len(operands) + fields["jump"]


def describe(offset: int, number: int, operands: bytes) -> str:
    """One command in words."""
    fields = fields_of(number, operands)
    if fields is None:
        return ("command %02X  %s" % (number, operands.hex(" "))).rstrip()
    name = COMMANDS[number][0]
    if number == 0x64:
        state = "set" if fields["flag_and_state"] & 0x8000 else "not set"
        text = "jump if flag %d is %s" % (fields["flag_and_state"] & 0x7FFF, state)
    elif number == 0x65:
        compare = COMPARE[fields["compare"]] if fields["compare"] < len(COMPARE) else "?"
        text = "jump if result %s %d" % (compare, fields["value"])
    elif number == 0x66:
        test = UNIT_TESTS.get(fields["test"], "passes test %d" % fields["test"])
        text = "jump if unit %#x %s (extra %d)" % (fields["unit"], test, fields["extra"])
    elif name == "ask":
        query = QUERIES.get(fields.pop("query"), "query %#x" % operands[0])
        text = "ask %s: %s" % (query, " ".join("%s=%#x" % item for item in fields.items()))
    else:
        text = " ".join([name] + ["%s=%d" % item for item in fields.items() if item[0] != "jump"])
    target = jump_target(offset, number, operands)
    return text if target is None else text + " -> %04x" % target


def list_member(member: bytes, lengths: list) -> list:
    """The whole member as lines of text."""
    lines = []
    for section, title in ((HOOKS, "hook"), (SCENES, "scene")):
        found = read_section(member, section, lengths)
        for offset, number, operands in found["commands"]:
            for index, start in enumerate(found["scripts"]):
                if start == offset:
                    # Hook 1 is the first script: the game takes "hook number - 1".
                    lines.append("%s %d:" % (title, index + 1 if section == HOOKS else index))
            lines.append("  %04x  %s" % (offset, describe(offset, number, operands)))
    return lines


def check_members(members: list, lengths: list) -> dict:
    """Split every member and test that every jump lands on a command."""
    totals = {"members": 0, "scripts": 0, "commands": 0, "jumps": 0, "jumps_off": 0, "unreadable": 0}
    for member in members:
        totals["members"] += 1
        for section in (HOOKS, SCENES):
            try:
                found = read_section(member, section, lengths)
            except EventFormatError:
                totals["unreadable"] += 1
                continue
            starts = {offset for offset, _, _ in found["commands"]}
            # A walking path (0x29) is data in front of the scripts, not a command to jump to.
            targets = [jump_target(*command) for command in found["commands"] if command[1] != 0x29]
            targets = [target for target in targets if target is not None]
            totals["scripts"] += len(found["scripts"])
            totals["commands"] += len(found["commands"])
            totals["jumps"] += len(targets)
            totals["jumps_off"] += sum(target not in starts for target in targets)
    return totals


def open_events(image: str):
    """The event pak and the command lengths of the user's game file."""
    import ffta2_tables
    import nitrofs_list
    source, get = ffta2_tables._getter(image)
    try:
        header = nitrofs_list.parse_header(source.read(0, 0x200))
        arm9 = source.read(header["arm9_rom_offset"], header["arm9_size"])
        lengths = command_lengths(arm9, header["arm9_ram_address"])
        events = ffta2_pak.Pak.from_files(get("event/rom/ev_all_rom.idx"), get("event/rom/ev_all.pak"))
        quests = ffta2_tables.load_pak(get, ffta2_tables.SYSDATA).members[10].data
    finally:
        source.close()
    return events, lengths, quests


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="FFTA2 event scripts, read-only (private output only).")
    parser.add_argument("image")
    parser.add_argument("action", choices=["check", "list"])
    parser.add_argument("--member", type=int, help="member of ev_all.pak")
    parser.add_argument("--quest", type=int, help="quest number: its battle event")
    args = parser.parse_args(argv)
    events, lengths, quests = open_events(args.image)
    if args.action == "check":
        # Unused places in the pak are shorter than the header of a real member.
        totals = check_members([m.data for m in events.members if len(m.data) >= HEADER_SIZE], lengths)
        print(", ".join("%s %d" % item for item in totals.items()))
        return 1 if totals["unreadable"] or totals["jumps_off"] else 0
    member = args.member
    if args.quest is not None:
        # sysdata table "quest_events": 8 bytes for each quest, +4 = the battle's event member.
        member = struct.unpack_from("<H", quests, 8 * args.quest + 4)[0]
    if member is None:
        parser.error("list needs --member or --quest")
    print("event member %d" % member)
    print("\n".join(list_member(events.members[member].data, lengths)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
