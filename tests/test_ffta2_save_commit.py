"""Author-generated slot directories and scratch EEPROM pages."""
from pathlib import Path
from struct import pack_into
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from ffta2_save_commit import has_lost_last_save, holds_no_save, only_uncommitted_changes


def directory(sequence, entries):
    block = bytearray(220)
    pack_into('<I', block, 4, sequence)
    seed = 5
    for i in range(12, 44):
        seed = (seed * 5 + 1) & 255
        block[i] = seed
    for i, (used, spare, kind, annex) in enumerate(entries, 1):
        pack_into('<IBBBB', block, 44 * i, 0x12345678, used, spare, kind, annex)
    checksum = sum(len(block) - i + int.from_bytes([b], 'little', signed=True)
                   for i, b in enumerate(block))
    pack_into('<I', block, 0, checksum)
    return block


REGULAR = 440
QUICK = 440 + 4 * 0x3408
ENTRIES = [(1, 0, 0, 255), (1, 0, 1, 255), (0, 1, 255, 255), (1, 0, 2, 0)]


def authored(seq0=10, seq1=11, entries=ENTRIES):
    data = bytearray([0x37]) * 65536
    data[:220] = directory(seq0, entries)
    data[220:440] = directory(seq1, entries)
    return data


def formatted():
    """What the game writes to an untouched chip a few seconds after it starts: no save yet."""
    data = bytearray(b'\xff') * 65536
    block = bytearray(220)
    block[:4] = bytes.fromhex('46630000')
    for i in range(44, 220, 44):
        pack_into('<I', block, i, 0x12345678)
    data[:220] = data[220:440] = block
    data[65467:65472] = b'12345'
    return data


class SaveCommitTest(unittest.TestCase):
    def test_only_unpublished_physical_record_is_rejected(self):
        before = authored()
        for i in (REGULAR + 2 * 0x3408, REGULAR + 3 * 0x3408 - 1):
            with self.subTest(offset=i):
                after = before.copy()
                after[i] ^= 1
                self.assertTrue(only_uncommitted_changes(before, after))

    def test_quick_annex_is_rejected_only_if_available_to_writer(self):
        for seq0, seq1, owned, scratch in [(10, 11, 0, 1), (11, 10, 1, 0), (10, 10, 0, 1)]:
            entries = ENTRIES[:3] + [(1, 0, 2, owned)]
            before = authored(seq0, seq1, entries)
            for i in (0, 1):
                with self.subTest(seq0=seq0, seq1=seq1, annex=i):
                    after = before.copy()
                    after[QUICK + i * 0x1608] ^= 0x40
                    self.assertEqual(only_uncommitted_changes(before, after), i == scratch)

    def test_malformed_or_legacy_source_is_preserved(self):
        before = authored()
        after = before.copy()
        after[REGULAR + 2 * 0x3408] ^= 1
        for offset in (44, 220, 232):
            with self.subTest(offset=offset):
                old = before.copy()
                new = after.copy()
                old[offset] ^= 1
                new[offset] ^= 1
                self.assertFalse(only_uncommitted_changes(old, new))
        self.assertFalse(only_uncommitted_changes(b'A' * 65536, b'B' * 65536))
        self.assertFalse(only_uncommitted_changes(before[:-1], after))
        self.assertFalse(only_uncommitted_changes(before, after[:-1]))
        self.assertFalse(only_uncommitted_changes(before, before))

    def test_in_place_data_changes_outside_writer_are_preserved(self):
        before = authored()
        for offset in (REGULAR, REGULAR + 0x3408, REGULAR + 3 * 0x3408, QUICK, 65535):
            with self.subTest(offset=offset):
                after = before.copy()
                after[REGULAR + 2 * 0x3408] ^= 1
                after[offset] ^= 1
                self.assertFalse(only_uncommitted_changes(before, after))

    def test_ambiguous_spare_records_preserve_previous_launcher_behavior(self):
        before = authored(entries=[(0, 1, 255, 255), *ENTRIES[1:]])
        after = before.copy()
        after[REGULAR + 4] ^= 1
        self.assertFalse(only_uncommitted_changes(before, after))

    def test_torn_directory_rejected_and_committed_directory_accepted(self):
        before = authored()
        after = before.copy()
        after[REGULAR + 2 * 0x3408] ^= 1
        entries = [ENTRIES[0], (0, 1, 255, 255), (1, 0, 1, 255), ENTRIES[3]]
        new = directory(12, entries)
        after[:128] = new[:128]
        self.assertTrue(only_uncommitted_changes(before, after))
        after[:220] = new
        self.assertFalse(only_uncommitted_changes(before, after))
        # A subsequent incomplete payload must not throw away the first commit.
        after[REGULAR + 0x3408] ^= 1
        self.assertFalse(only_uncommitted_changes(before, after))

    def test_quick_continue_with_unchanged_sequence_is_accepted(self):
        before = authored()
        after = before.copy()
        entries = ENTRIES[:3] + [(1, 0, 2, 255)]
        after[220:440] = directory(11, entries)
        self.assertFalse(only_uncommitted_changes(before, after))

    def test_unknown_entry_fields_keep_legacy_behavior(self):
        for entry in [(2, 0, 1, 255), (1, 2, 1, 255), (1, 0, 3, 255), (1, 0, 2, 3)]:
            before = authored(entries=[entry, *ENTRIES[1:]])
            after = before.copy()
            after[REGULAR + 2 * 0x3408] ^= 1
            self.assertFalse(only_uncommitted_changes(before, after))

    def test_a_lost_last_save_is_proven_by_a_copy_that_still_has_it(self):
        first_list, second_list, record = 100, 220 + 100, REGULAR + 5
        for newer, older, copy in ((second_list, first_list, authored(10, 11)), (first_list, second_list, authored(12, 11)),
                                   (second_list, first_list, authored(11, 11))):
            with self.subTest(newer=newer):
                damaged = copy.copy()
                damaged[newer] ^= 1
                damaged[record] ^= 1
                self.assertTrue(has_lost_last_save(bytes(damaged), bytes(copy)))
                damaged = copy.copy()
                damaged[older] ^= 1  # what a save that was cut off leaves behind: the last whole one still counts
                self.assertFalse(has_lost_last_save(bytes(damaged), bytes(copy)))
                self.assertFalse(has_lost_last_save(bytes(copy), bytes(copy)))

    def test_a_copy_from_another_game_proves_nothing(self):
        damaged = authored(10, 11)
        damaged[220 + 100] ^= 1
        for copy in (authored(20, 21), authored(9, 11), formatted(), bytearray(65536), authored()[:-1]):
            self.assertFalse(has_lost_last_save(bytes(damaged), bytes(copy)))
        torn = formatted()  # the first save of a new game was cut off, and the copy is the empty chip before it
        torn[220 + 12:256] = authored()[220 + 12:256]
        self.assertFalse(has_lost_last_save(bytes(torn), bytes(formatted())))

    def test_formatted_chip_holds_no_save(self):
        self.assertTrue(holds_no_save(bytes(formatted())))
        for other in (authored(), authored(seq0=0, seq1=0), bytearray(b'\xff') * 65536, bytearray(65536), b'short'):
            self.assertFalse(holds_no_save(bytes(other)))
        deleted = formatted()  # the game has written slots before: not an untouched chip
        deleted[:220] = directory(1, [(0, 1, 255, 255)] * 4)
        self.assertFalse(holds_no_save(bytes(deleted)))

    def test_first_save_of_a_new_game_counts_only_when_its_directory_is_written(self):
        before = bytes(formatted())
        after = bytearray(before)
        after[REGULAR:REGULAR + 0x3408] = b'\x37' * 0x3408
        self.assertTrue(only_uncommitted_changes(before, bytes(after)))
        after[:128] = directory(1, [(1, 0, 0, 255)] + [(0, 1, 255, 255)] * 3)[:128]
        self.assertTrue(only_uncommitted_changes(before, bytes(after)))
        after[:220] = directory(1, [(1, 0, 0, 255)] + [(0, 1, 255, 255)] * 3)
        self.assertFalse(only_uncommitted_changes(before, bytes(after)))


if __name__ == '__main__':
    unittest.main()
