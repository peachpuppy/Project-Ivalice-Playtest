"""Test closing a window after its original save was replaced or removed.
The player test suite supplies synthetic chips. No game or launcher process runs.
"""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import play
from ffta2_save_commit import REGULAR_BASE, REGULAR_SIZE
from test_ffta2_save_commit import authored, formatted


class InterruptedClose(unittest.TestCase):
    def setUp(self):
        self.start = bytes(authored())
        partial = bytearray(self.start)
        spare_record = 2  # The synthetic directory reserves its third record for the next write.
        partial[REGULAR_BASE + spare_record * REGULAR_SIZE] ^= 1
        self.partial = bytes(partial)
        self.newer = bytes(authored(seq1=15))
        self.complete = bytes(authored(seq1=12))

    def close_window(self, current_data, output, *, other_source=False):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        saves = Path(temporary.name)
        run = saves / 'run'
        run.mkdir()
        current = saves / 'current.bin'
        if current_data is not None:
            current.write_bytes(current_data)
        source = run / 'save-source.bin'
        source.write_bytes(self.start)
        start_digest = play.digest(source)
        if other_source:
            unrelated = bytearray(self.complete)
            unrelated[REGULAR_BASE:] = self.partial[REGULAR_BASE:]
            source.write_bytes(unrelated)
        (run / 'save-memory.bin').write_bytes(output)
        session = dict(saves=saves, current=current, out=run, start_digest=start_digest)
        result = play.finish(session, 0)
        review = [path.read_bytes() for path in (saves / 'review').glob('*.bin')]
        return result, current.read_bytes() if current.exists() else None, review

    def test_newer_save_gets_only_completed_alternate_progress_in_review(self):
        self.assertEqual(self.close_window(self.newer, self.partial), (0, self.newer, []))
        self.assertEqual(self.close_window(self.newer, self.complete),
                         (play.REVIEW_EXIT, self.newer, [self.complete]))

    def test_empty_profile_accepts_completed_save_but_never_a_spare_record_write(self):
        profiles = {'removed': None, 'erased': bytes(play.SAVE_BYTES), 'formatted': bytes(formatted())}
        for name, data in profiles.items():
            with self.subTest(profile=name):
                self.assertEqual(self.close_window(data, self.partial), (0, data, []))
                self.assertEqual(self.close_window(data, self.complete), (0, self.complete, []))

    def test_unverified_starting_copy_cannot_discard_progress(self):
        # The output differs from the unrelated snapshot only in its spare record.
        result = self.close_window(self.newer, self.complete, other_source=True)
        self.assertEqual(result, (play.REVIEW_EXIT, self.newer, [self.complete]))


if __name__ == '__main__':
    unittest.main()
