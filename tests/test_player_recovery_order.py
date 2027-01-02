"""Exercise interrupted launcher recovery using the save test suite's invented chips.
Run through unittest discovery with the other player tests.
"""
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import play
from test_ffta2_save_commit import authored


class RecoveryOrder(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.package = Path(temporary.name)
        self.saves = self.package / 'saves'
        self.saves.mkdir()
        self.current = self.saves / 'current.bin'
        self.original = bytes(authored())
        self.newest = bytes(authored(seq1=12))
        self.other = bytes(authored(seq1=13))
        # The player restored an earlier backup, then saved again. The resulting bytes
        # match the starting point of an older window that also died without closing.
        self.older = self.leave_session('run-20261221-120000', self.newest, self.other)
        self.newer = self.leave_session('run-20261221-130000', self.original, self.newest)

    def leave_session(self, name, start, output):
        self.current.write_bytes(start)
        run = self.package / name
        run.mkdir(exist_ok=True)
        (run / 'save-source.bin').write_bytes(start)
        (run / 'save-memory.bin').write_bytes(output)
        marker = play.write_marker(self.package, run, self.current, play.digest(self.current))
        marker.with_suffix('.lock').touch()
        return marker

    def share_starting_save(self):
        # Keep the older window's recorded start even when adjusting its source for this case.
        data = json.loads(self.older.read_text(encoding='utf-8'))
        data['source_sha256'] = play.digest(self.current)
        (self.package / data['run'] / 'save-source.bin').write_bytes(self.original)
        self.older.write_text(json.dumps(data), encoding='utf-8')

    def assert_recovery_waits(self, marker, stage):
        if marker == self.newer:
            # Both windows started from the current save. Skipping the newer one would publish the older one.
            self.share_starting_save()
        if stage == 'lock':
            target = marker.with_suffix('.lock')
            owner, method = play, 'hold_session'
        else:
            target = marker
            if stage == 'output':
                run = 'run-' + marker.stem[len('session-'):]
                target = self.package / run / 'save-memory.bin'
            owner, method = Path, 'open'
        original = getattr(owner, method)

        def unavailable(path, *args, **kwargs):
            if path == target:
                raise PermissionError('Temporary sharing violation')
            return original(path, *args, **kwargs)

        with patch.object(owner, method, unavailable), self.assertRaises(PermissionError):
            play.recover(self.package, self.saves, self.current)
        self.assertEqual(self.current.read_bytes(), self.original)
        self.assertTrue(self.older.is_file() and self.newer.is_file())
        self.assertFalse((self.saves / 'backups').exists())
        self.assertFalse((self.saves / 'review').exists())
        self.assert_correct_recovery()

    def test_repeated_local_hour_uses_the_actual_start_before_the_folder_name(self):
        # Two minutes apart across the autumn clock change. No host timezone change needed.
        first = 1_793_523_540_000_000_000
        with patch.object(play.time, 'time_ns', side_effect=[first, first + 120_000_000_000]):
            self.leave_session('run-20261101-015900', self.original, self.other)
            self.leave_session('run-20261101-010100', self.original, self.newest)
        self.older.unlink()
        self.newer.unlink()
        preview = play.recover(self.package, self.saves, self.current, apply=False)
        self.assertIn('(run-20261101-010100) has newer progress', preview)
        self.assertEqual(self.current.read_bytes(), self.original)
        self.assert_correct_recovery()

    def test_legacy_marker_copied_later_keeps_its_original_second(self):
        # Old launchers lacked started_ns. A restored older file may have a later write time.
        self.share_starting_save()
        for marker, modified in [(self.older, 1_800_000_010), (self.newer, 1_800_000_000)]:
            data = json.loads(marker.read_text(encoding='utf-8'))
            del data['started_ns']
            marker.write_text(json.dumps(data), encoding='utf-8')
            os.utime(marker, (modified, modified))
        self.assert_correct_recovery()

    def test_one_missing_or_invalid_start_preserves_folder_order_for_the_whole_batch(self):
        self.share_starting_save()
        # Two modern markers disagree with folder order. A third lacks a reliable start.
        for marker, started in [(self.older, 200), (self.newer, 100)]:
            data = json.loads(marker.read_text(encoding='utf-8'))
            data['started_ns'] = started
            marker.write_text(json.dumps(data), encoding='utf-8')
        legacy = self.leave_session('run-20261221-123000', self.original, self.original)
        data = json.loads(legacy.read_text(encoding='utf-8'))
        for invalid in [True, 0, '123', None]:
            if invalid is None:
                del data['started_ns']
            else:
                data['started_ns'] = invalid
            legacy.write_text(json.dumps(data), encoding='utf-8')
            preview = play.recover(self.package, self.saves, self.current, apply=False)
            self.assertIn('(run-20261221-130000) has newer progress', preview)
        # A failed read at 12:00 comes after handling the 12:30 legacy marker.
        # Retiring that marker too early would switch the retry to recorded
        # starts, promoting 12:00 instead of the 13:00 save promised above.
        self.assert_recovery_waits(self.older, 'output')

    def test_unreadable_older_marker_cannot_chain_a_second_recovery(self):
        self.assert_recovery_waits(self.older, 'marker')

    def test_unreadable_newer_marker_cannot_promote_the_wrong_save(self):
        self.assert_recovery_waits(self.newer, 'marker')

    def test_inaccessible_older_lock_cannot_chain_a_second_recovery(self):
        self.assert_recovery_waits(self.older, 'lock')

    def test_inaccessible_newer_lock_cannot_promote_the_wrong_save(self):
        self.assert_recovery_waits(self.newer, 'lock')

    def test_unreadable_older_output_cannot_chain_a_second_recovery(self):
        self.assert_recovery_waits(self.older, 'output')

    def test_unreadable_newer_output_cannot_promote_the_wrong_save(self):
        self.assert_recovery_waits(self.newer, 'output')

    def test_live_window_does_not_block_an_abandoned_session(self):
        handle = play.hold_session(self.older.with_suffix('.lock'))
        self.assertIsNotNone(handle)
        try:
            play.recover(self.package, self.saves, self.current)
            self.assertEqual(self.current.read_bytes(), self.newest)
            self.assertTrue(self.older.is_file())
            self.assertFalse(self.newer.exists())
        finally:
            play.release_session(handle)

    def test_another_profile_never_probes_these_locks(self):
        other = self.package / 'other'
        other.mkdir()
        with patch.object(play, 'hold_session', side_effect=PermissionError('Other profile')) as probe:
            self.assertIsNone(play.recover(self.package, other, other / 'current.bin'))
            probe.assert_not_called()

    def test_unreadable_marker_metadata_must_wait_for_retry(self):
        original = Path.lstat

        def denied(path, *args, **kwargs):
            if path == self.newer:
                raise PermissionError('Temporary metadata failure')
            return original(path, *args, **kwargs)

        with patch.object(Path, 'lstat', denied), self.assertRaises(PermissionError):
            play.recover(self.package, self.saves, self.current)
        self.assertEqual(self.current.read_bytes(), self.original)
        self.assertTrue(self.older.exists() and self.newer.exists())
        self.assert_correct_recovery()

    def test_another_profiles_inaccessible_run_does_not_block_recovery(self):
        run = self.package / 'run-20261221-140000'
        run.mkdir()
        other = self.package / 'other' / 'current.bin'
        marker = play.write_marker(self.package, run, other, None)
        original = Path.resolve

        def denied(path, *args, **kwargs):
            if path == run:
                raise PermissionError('Inaccessible run')
            return original(path, *args, **kwargs)

        with patch.object(Path, 'resolve', denied):
            self.assert_correct_recovery()
        self.assertTrue(marker.exists())

    def assert_entry_is_ignored(self, entry):
        original = Path.open

        def guarded(path, *args, **kwargs):
            # Never actually open a FIFO, including when checking the unfixed launcher.
            if path == entry:
                self.fail('Recovery opened an entry that cannot be a marker')
            return original(path, *args, **kwargs)

        with patch.object(Path, 'open', guarded):
            preview = play.recover(self.package, self.saves, self.current, apply=False)
            self.assertIn('review folder', preview)
            self.assertEqual(self.current.read_bytes(), self.original)
            self.assert_correct_recovery()
        self.assertTrue(entry.exists())

    def test_unrelated_json_is_not_opened(self):
        entry = self.package / 'session-notes.json'
        entry.write_text('{}', encoding='utf-8')
        self.assert_entry_is_ignored(entry)

    def test_directory_named_like_a_marker_is_not_opened(self):
        entry = self.package / 'session-20261221-140000.json'
        entry.mkdir()
        self.assert_entry_is_ignored(entry)

    @unittest.skipUnless(hasattr(os, 'mkfifo'), 'Named pipes require POSIX')
    def test_pipe_named_like_a_marker_is_not_opened(self):
        entry = self.package / 'session-20261221-140000.json'
        os.mkfifo(entry)
        self.assert_entry_is_ignored(entry)

    def test_symbolic_link_named_like_a_marker_is_not_followed(self):
        entry = self.package / 'session-20261221-140000.json'
        target = self.package / 'unrelated.json'
        target.write_bytes(self.newer.read_bytes())
        try:
            entry.symlink_to(target)
        except OSError as error:
            if os.name == 'nt' and error.winerror in (5, 1314):
                self.skipTest('Windows denied symbolic link creation')
            raise
        self.assert_entry_is_ignored(entry)

    def test_copy_with_the_wrong_name_cannot_replay_a_retired_marker(self):
        duplicate = self.package / 'session-20261221-140000.json'
        duplicate.write_bytes(self.older.read_bytes())
        self.assert_correct_recovery()
        self.assertTrue(duplicate.exists())
        self.assertEqual(self.current.read_bytes(), self.newest)

    def test_preview_offers_only_one_recovery_and_leaves_both_records(self):
        preview = play.recover(self.package, self.saves, self.current, apply=False)
        self.assertIn('review folder', preview)
        self.assertEqual(self.current.read_bytes(), self.original)
        self.assertEqual(len(list(self.package.glob('session-*.json'))), 2)
        self.assertFalse((self.saves / 'review').exists())

    def test_older_window_cannot_replace_newly_recovered_progress(self):
        self.assert_correct_recovery()

    def assert_correct_recovery(self):
        message = play.recover(self.package, self.saves, self.current)
        self.assertNotIn('was not replaced', message)
        self.assertIn('backups/', message)
        self.assertEqual(self.current.read_bytes(), self.newest)
        review = self.saves / 'review'
        self.assertEqual([path.read_bytes() for path in review.glob('*.bin')], [self.other])
        backups = play.backup_files(self.saves / 'backups')
        self.assertEqual([path.read_bytes() for path in backups], [self.original])
        self.assertIsNone(play.recover(self.package, self.saves, self.current))


if __name__ == '__main__':
    unittest.main()
