"""Exercise the launcher's decisions when a first save crosses an EEPROM page boundary.
The player test suite provides invented directories and an empty formatted chip.
"""
import hashlib
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import play
from ffta2_save_commit import DIRECTORY_SIZE, REGULAR_BASE, REGULAR_SIZE
from test_ffta2_save_commit import authored, directory, formatted


PAGE_BYTES = 128  # One aligned EEPROM write.
FIRST_ENTRIES = [(1, 0, 0, 255)] + [(0, 1, 255, 255)] * 3


def first_write(base, count, entries=FIRST_ENTRIES):
    chip = formatted()
    chip[REGULAR_BASE:REGULAR_BASE + REGULAR_SIZE] = b'\x37' * REGULAR_SIZE
    chip[base:base + count] = directory(1, entries)[:count]
    return bytes(chip)


class FirstSave(unittest.TestCase):
    def test_interrupted_first_directory_is_never_published_or_offered_for_review(self):
        for boundary in range(PAGE_BYTES, REGULAR_BASE, PAGE_BYTES):
            base = boundary // DIRECTORY_SIZE * DIRECTORY_SIZE
            partial = first_write(base, boundary - base)
            for closing in (True, False):
                with self.subTest(boundary=boundary, closing=closing):
                    self.assertEqual(play.commit_decision(None, None, partial, closing), 'interrupted')
                    self.assertEqual(play.commit_decision(None, authored(), partial, closing), 'interrupted')
                    for old in (bytes(play.SAVE_BYTES), b'\xff' * play.SAVE_BYTES):
                        start = hashlib.sha256(old).hexdigest()
                        self.assertEqual(play.commit_decision(start, old, partial, closing), 'interrupted')

    def test_recovering_first_save_does_not_announce_a_backup(self):
        with tempfile.TemporaryDirectory() as temp:
            package = Path(temp)
            saves = package / 'saves'
            saves.mkdir()
            current = saves / 'current.bin'
            run = package / 'run-20261221-130000'
            run.mkdir()
            chip = first_write(0, DIRECTORY_SIZE)
            (run / 'save-memory.bin').write_bytes(chip)
            play.write_marker(package, run, current, None)
            message = play.recover(package, saves, current)
            self.assertEqual(current.read_bytes(), chip)
            self.assertNotIn('backup', message)

    def test_complete_first_save_in_either_directory_can_be_kept(self):
        for base in (0, DIRECTORY_SIZE):
            complete = first_write(base, DIRECTORY_SIZE)
            for closing in (True, False):
                self.assertEqual(play.commit_decision(None, None, complete, closing), 'promote')
                self.assertEqual(play.commit_decision(None, authored(), complete, closing), 'conflict')

    def test_unusual_checksums_and_foreign_formats_keep_previous_behavior(self):
        # No scratch entry, with a formatted tail that also resembles a partial page.
        unusual = first_write(0, DIRECTORY_SIZE, [(1, 0, 0, 255)] + [(0, 0, 0, 0)] * 3)
        unfamiliar = bytearray(first_write(0, PAGE_BYTES))
        unfamiliar[12] ^= 1  # Different signature.
        foreign = b'EMULATOR' + bytes(play.SAVE_BYTES - len(b'EMULATOR'))
        for output in (unusual, bytes(unfamiliar), foreign, authored()):
            self.assertEqual(play.commit_decision(None, None, output), 'promote')

    def test_complete_save_survives_a_torn_write_to_the_other_directory(self):
        chip = bytearray(first_write(DIRECTORY_SIZE, DIRECTORY_SIZE))
        chip[:PAGE_BYTES] = directory(2, FIRST_ENTRIES)[:PAGE_BYTES]
        self.assertEqual(play.commit_decision(None, None, bytes(chip)), 'promote')


if __name__ == '__main__':
    unittest.main()
