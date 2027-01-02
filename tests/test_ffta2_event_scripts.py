"""The event script reader (tools/ffta2_event_scripts.py) on made-up scripts: no game data in here."""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import ffta2_event_scripts as scripts  # noqa: E402

ARM9_ADDRESS = 0x02000000
END_SCRIPT = struct.pack("<H", 0x1E)


def make_lengths():
    """A command table as the game has it: named commands get their real size, others 3 bytes."""
    return [2 + struct.calcsize("<" + scripts.COMMANDS[number][1]) if number in scripts.COMMANDS else 3
            for number in range(scripts.COMMAND_COUNT)]


def make_section(script_list, between=b""):
    """An offset table, bytes that belong to no script, and the scripts."""
    table, body, position = b"", b"", 4 * len(script_list) + len(between)
    for script in script_list:
        table += struct.pack("<I", position + len(body))
        body += script
    return table + between + body


def make_member(hooks, scenes, between=b""):
    first, second = make_section(hooks), make_section(scenes, between)
    return struct.pack("<4I", 16, 16, 16, 16 + len(first)) + first + second


class EventScriptTests(unittest.TestCase):
    def setUp(self):
        self.lengths = make_lengths()

    def test_the_lengths_come_from_the_game_file(self):
        table = b"".join(struct.pack("<II", length, 0x02090000) for length in self.lengths)
        arm9 = bytes(scripts.COMMAND_TABLE - ARM9_ADDRESS) + table
        self.assertEqual(scripts.command_lengths(arm9, ARM9_ADDRESS), self.lengths)
        with self.assertRaises(scripts.EventFormatError):
            scripts.command_lengths(bytes(len(arm9)), ARM9_ADDRESS)     # another game version
        with self.assertRaises(scripts.EventFormatError):
            scripts.command_lengths(arm9[:-1], ARM9_ADDRESS)

    def test_hooks_and_scenes_are_split_and_named(self):
        hook = (struct.pack("<HBH", 0x51, 5, 0xC0) + struct.pack("<HIBh", 0x65, 70, 3, 5)
                + struct.pack("<HHB", 0x20, 7, 1) + END_SCRIPT)
        scene = struct.pack("<HHBB", 0x08, 12, 3, 0) + struct.pack("<HB", 0x05, 9) + END_SCRIPT
        lines = scripts.list_member(make_member([hook, END_SCRIPT], [scene]), self.lengths)
        self.assertEqual([line.split("  ")[-1] for line in lines], [
            "hook 1:", "ask unit HP %: subject=0xc0", "jump if result >= 70 -> 002b", "set_flag flag=7 value=1",
            "end_script", "hook 2:", "end_script", "scene 0:", "say line=12 speaker=3 options=0", "09",
            "end_script"])

    def test_walking_paths_between_table_and_scripts_are_no_script(self):
        path = bytes([1, 0x23, 0x24, 1, 0x24, 0x34, 0xFF, 0xFF])
        walk = struct.pack("<Hi", 0x29, -14) + END_SCRIPT
        member = make_member([END_SCRIPT], [walk], between=path)
        scene_section = scripts.read_section(member, scripts.SCENES, self.lengths)
        self.assertEqual(len(scene_section["scripts"]), 1)
        self.assertEqual([number for _, number, _ in scene_section["commands"]], [0x29, 0x1E])

    def test_a_jump_into_the_middle_of_a_command_is_counted(self):
        good = make_member([struct.pack("<Hi", 0x1F, 5) + struct.pack("<HHB", 0x20, 7, 1) + END_SCRIPT], [END_SCRIPT])
        bad = make_member([struct.pack("<Hi", 0x1F, 4) + struct.pack("<HHB", 0x20, 7, 1) + END_SCRIPT], [END_SCRIPT])
        self.assertEqual(scripts.check_members([good], self.lengths)["jumps_off"], 0)
        totals = scripts.check_members([good, bad], self.lengths)
        self.assertEqual((totals["jumps"], totals["jumps_off"], totals["unreadable"]), (2, 1, 0))

    def test_unknown_commands_are_refused_but_filler_is_not(self):
        filled = make_member([END_SCRIPT], [END_SCRIPT + b"\xFF\xFF\xFF"])
        self.assertEqual(scripts.check_members([filled], self.lengths)["unreadable"], 0)
        broken = make_member([END_SCRIPT], [struct.pack("<H", 500) + END_SCRIPT])
        self.assertEqual(scripts.check_members([broken], self.lengths)["unreadable"], 1)

    def test_every_named_command_has_a_name_for_each_field(self):
        for number, (_, letters, names) in scripts.COMMANDS.items():
            self.assertEqual(len(struct.unpack("<" + letters, bytes(struct.calcsize("<" + letters)))),
                             len(names.split()), "command %#x" % number)


if __name__ == "__main__":
    unittest.main()
