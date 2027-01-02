"""After an update the new version finds what an unexpected close left in the old folder. No game is started."""
import contextlib
import errno
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import play
from test_ffta2_save_commit import authored, formatted

OLD_RUN = 'run-20260103-000000-' + 'a' * 32
KIT = 'Project Ivalice Playtest'


class OtherInstallation(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = (Path(temp.name) / 'games/here').resolve()
        self.base.mkdir(parents=True)
        self.saves = self.base / 'user/saves'
        self.saves.mkdir(parents=True)
        self.current = self.saves / 'current.bin'
        self.first = bytes(authored())
        self.newer = bytes(authored(seq1=12))
        self.current.write_bytes(self.first)
        self.notices = []

    def install(self, folder):
        """An installed game in this folder. Returns the folder that holds its sessions."""
        package = self.base / folder / 'build/DevBoot/startup-20260101-001'
        native = package / 'native-build-01'
        native.mkdir(parents=True)
        (native / ('ivalice_dev_boot.exe' if os.name == 'nt' else 'ivalice_dev_boot')).touch(mode=0o700)
        return package

    def leave_session(self, package, output, name=OLD_RUN, **changes):
        run = package / name
        run.mkdir()
        (run / 'save-source.bin').write_bytes(self.first)
        (run / 'save-memory.bin').write_bytes(output)
        record = {'run': name, 'pid': 0, 'started_ns': 1, 'profile': play.profile_key(self.current),
                  'source_sha256': play.hashlib.sha256(self.first).hexdigest(), **changes}
        marker = play.marker_path(package, run)
        marker.write_text(json.dumps({key: value for key, value in record.items() if value is not None}))
        marker.with_suffix('.lock').touch()
        return marker

    def play_without_saving(self, argv, **options):
        folder = Path(argv[argv.index('--out') + 1])
        folder.mkdir()
        (folder / 'save-memory.bin').write_bytes(Path(argv[argv.index('--save-source') + 1]).read_bytes())
        self.notices.append(options['env'].get('IVALICE_DEV_START_NOTICE'))
        return subprocess.CompletedProcess(argv, 0)

    def start(self, folder, *more):
        said = io.StringIO()
        with patch.object(play, 'data_home', return_value=self.base / 'user'), \
             patch.object(play.subprocess, 'run', side_effect=self.play_without_saving), \
             contextlib.redirect_stdout(said), contextlib.redirect_stderr(said):
            code = play.main(['--build', str(self.base / folder / 'build'), '--saves', str(self.saves), *more])
        return code, said.getvalue()

    def check_taken_over(self, old, new):
        marker = self.leave_session(self.install(old), self.newer)
        self.install(new)
        self.assertEqual(self.start(new)[0], 0)
        self.assertEqual(self.current.read_bytes(), self.newer)
        self.assertEqual([path.read_bytes() for path in (self.saves / 'backups').iterdir()], [self.first])
        self.assertEqual(self.notices, [play.RECOVERED_NOTICE])
        self.assertFalse(marker.exists())
        self.assertEqual(self.start(new)[0], 0)
        self.assertEqual(self.notices[1:], [None])

    def test_progress_in_a_neighbour_folder_is_taken_over_once(self):
        self.check_taken_over('Ivalice 0.4.9', 'Ivalice 0.4.10')

    @unittest.skipUnless(sys.platform == 'linux', 'Linux execute permissions')
    def test_moved_player_needs_execute_permission_before_recovery(self):
        marker = self.leave_session(self.install('old'), self.newer)
        exe = self.install('new') / 'native-build-01/ivalice_dev_boot'
        exe.chmod(0o600)
        self.assertEqual(self.start('new', '--check')[0], 0)
        code, text = self.start('new')
        self.assertEqual(code, play.LOCKED_EXIT, text)
        self.assertIn('cannot be executed here', text)
        self.assertTrue(marker.exists())
        self.assertEqual(self.current.read_bytes(), self.first)
        self.assertEqual(list(self.saves.iterdir()), [self.current])
        self.assertEqual(self.notices, [])

        exe.chmod(0o700)
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), self.newer)
        self.assertFalse(marker.exists())

    def test_progress_in_a_zip_folder_beside_this_one_is_taken_over_once(self):
        self.check_taken_over('Playtest-v0.4.9/' + KIT, 'Playtest-v0.4.10/' + KIT)

    def test_upgrade_keeps_an_unchanged_session_when_the_main_save_is_damaged(self):
        # The old session stopped before another save. Its output still matches
        # the save it started from. Only the shared main file was later damaged.
        old = self.install('old')
        self.leave_session(old, self.first)
        self.install('new')
        damaged = bytes(len(self.first))
        self.current.write_bytes(damaged)
        backups = self.saves / 'backups'

        for attempt in range(2):
            with self.subTest(attempt=attempt):
                code, said = self.start('new')
                self.assertEqual(code, play.DAMAGED_EXIT, said)
                self.assertIn(str(backups), said)
                self.assertEqual(self.current.read_bytes(), damaged)
                self.assertEqual([p.read_bytes() for p in backups.glob('*.bin')], [self.first])
                self.assertEqual(self.notices, [])

    def test_unchanged_old_session_does_not_restore_a_deleted_or_fresh_save(self):
        for index, current in enumerate((None, play.UNTOUCHED_CHIP, bytes(formatted()), self.newer)):
            with self.subTest(case=index):
                self.leave_session(self.install('old%d' % index), self.first)
                if current is None:
                    self.current.unlink()
                else:
                    self.current.write_bytes(current)
                build = self.install('new%d' % index)
                play.recover_everywhere(build.parent.parent, build, self.saves, self.current)
                self.assertEqual(self.current.read_bytes() if self.current.exists() else None, current)
                self.assertFalse((self.saves / 'backups').exists())

    def test_zero_save_does_not_claim_an_unknown_or_foreign_unchanged_session(self):
        self.current.write_bytes(bytes(len(self.first)))
        self.install('new')
        for i, profile in enumerate((None, 'other')):
            self.leave_session(self.install('old%d' % i), self.first, profile=profile)
        code, said = self.start('new')
        self.assertEqual(code, 0, said)
        self.assertFalse((self.saves / 'backups').exists())
        self.assertFalse((self.saves / 'review').exists())

    def test_zero_save_check_keeps_the_old_marker_and_writes_nothing(self):
        self.current.write_bytes(bytes(len(self.first)))
        marker = self.leave_session(self.install('old'), self.first)
        self.install('new')
        code, said = self.start('new', '--check')
        self.assertEqual(code, 0, said)
        self.assertTrue(marker.exists())
        self.assertFalse((self.saves / 'backups').exists())
        self.assertFalse((self.saves / 'review').exists())

    def test_old_unchanged_session_does_not_displace_known_good_backup(self):
        self.current.write_bytes(bytes(len(self.first)))
        self.leave_session(self.install('old'), self.first)
        self.install('new')
        play.preserve_copy(self.saves / 'backups', self.newer, 'save-')
        code, said = self.start('new')
        self.assertEqual(code, play.DAMAGED_EXIT, said)
        self.assertEqual([p.read_bytes() for p in (self.saves / 'backups').glob('*.bin')], [self.newer])
        self.assertFalse((self.saves / 'review').exists())

    def test_old_unchanged_session_is_not_preferred_to_existing_review_progress(self):
        self.current.write_bytes(bytes(len(self.first)))
        self.leave_session(self.install('old'), self.first)
        self.install('new')
        play.keep_for_review(self.saves, self.newer)
        code, said = self.start('new')
        self.assertEqual(code, play.DAMAGED_EXIT, said)
        self.assertEqual([p.read_bytes() for p in (self.saves / 'backups').glob('*.bin')], [self.newer])
        self.assertEqual([p.read_bytes() for p in (self.saves / 'review').glob('*.bin')], [self.newer])

    def test_busy_old_unchanged_session_is_left_alone_when_main_save_is_zero(self):
        self.current.write_bytes(bytes(len(self.first)))
        marker = self.leave_session(self.install('old'), self.first)
        self.install('new')
        held = play.hold_session(marker.with_suffix('.lock'))
        self.addCleanup(play.release_session, held)
        code, said = self.start('new')
        self.assertEqual(code, 0, said)
        self.assertTrue(marker.exists())
        self.assertFalse((self.saves / 'backups').exists())
        self.assertFalse((self.saves / 'review').exists())

    def test_both_lists_damaged_nonzero_still_protects_the_unchanged_copy(self):
        self.leave_session(self.install('old'), self.first)
        self.install('new')
        damaged = bytearray(self.first)
        damaged[0] ^= 1
        damaged[220] ^= 1
        self.current.write_bytes(damaged)
        code, said = self.start('new')
        self.assertEqual(code, play.DAMAGED_EXIT, said)
        self.assertEqual(self.current.read_bytes(), damaged)
        self.assertEqual([p.read_bytes() for p in (self.saves / 'backups').glob('*.bin')], [self.first])
        self.assertEqual(self.notices, [])

    def test_one_valid_list_does_not_trigger_full_damage_recovery(self):
        self.leave_session(self.install('old'), self.first)
        self.install('new')
        damaged = bytearray(self.first)
        damaged[0] ^= 1
        self.current.write_bytes(damaged)
        code, said = self.start('new')
        self.assertEqual(code, 0, said)
        self.assertEqual(self.current.read_bytes(), damaged)
        self.assertFalse((self.saves / 'backups').exists())
        self.assertFalse((self.saves / 'review').exists())

    def check_changed_session_before_unchanged_copy(self, changed_first):
        # Both start from the same save. The unchanged copy may have a later folder
        # stamp than the changed one when the clock moves back.
        later = 'run-20260104-000000-' + 'b' * 32
        unchanged, changed = (OLD_RUN, later) if changed_first else (later, OLD_RUN)
        self.leave_session(self.install('old'), self.first, name=unchanged, started_ns=1)
        self.leave_session(self.install('recent'), self.newer, name=changed, started_ns=2)
        self.install('new')
        damaged = bytes(len(self.first))
        self.current.write_bytes(damaged)
        code, said = self.start('new')
        self.assertEqual(code, play.DAMAGED_EXIT, said)
        self.assertEqual(self.current.read_bytes(), damaged)
        self.assertEqual([p.read_bytes() for p in (self.saves / 'backups').glob('*.bin')], [self.newer])
        self.assertEqual([p.read_bytes() for p in (self.saves / 'review').glob('*.bin')], [self.newer])

    def test_changed_session_scanned_first(self):
        self.check_changed_session_before_unchanged_copy(True)

    def test_changed_session_scanned_last(self):
        self.check_changed_session_before_unchanged_copy(False)

    def test_failed_fallback_copy_can_be_retried(self):
        marker = self.leave_session(self.install('old'), self.first)
        self.install('new')
        self.current.write_bytes(bytes(len(self.first)))
        with patch.object(play, 'keep_for_review', side_effect=OSError(errno.ENOSPC, 'no space')):
            code, said = self.start('new')
        self.assertNotEqual(code, 0, said)
        self.assertTrue(marker.exists())
        self.assertEqual(self.notices, [])
        code, said = self.start('new')
        self.assertEqual(code, play.DAMAGED_EXIT, said)
        self.assertEqual([p.read_bytes() for p in (self.saves / 'backups').glob('*.bin')], [self.first])

    def test_unchanged_damaged_output_is_not_offered(self):
        self.first = bytes(range(256)) * 256
        self.leave_session(self.install('old'), self.first)
        self.install('new')
        self.current.write_bytes(bytes(len(self.first)))
        code, said = self.start('new')
        self.assertEqual(code, 0, said)
        self.assertFalse((self.saves / 'review').exists())
        self.assertFalse((self.saves / 'backups').exists())

    def recovery_copies(self, folder):
        return [p.read_bytes() for p in sorted((self.saves / folder).glob('*.bin'))]

    def check_read_only_retirement(self, existing):
        marker = self.leave_session(self.install('old'), self.first)
        self.install('new')
        damaged = bytes(len(self.first))
        self.current.write_bytes(damaged)
        if existing:
            play.preserve_copy(self.saves / 'backups', self.newer, 'save-')

        def refuse_marker(operation):
            def handle(path, *args, **kwargs):
                if path == marker:
                    raise PermissionError(errno.EACCES, 'read-only old installation', str(marker))
                return operation(path, *args, **kwargs)
            return handle

        # Refuse both ways retire() can close the old record. A complete backup must still be offered.
        with patch.object(Path, 'unlink', refuse_marker(Path.unlink)), \
             patch.object(Path, 'write_text', refuse_marker(Path.write_text)):
            for _ in range(2):
                code, said = self.start('new')
                self.assertEqual(code, play.DAMAGED_EXIT, said)
                self.assertIn(str(self.saves / 'backups'), said)
                self.assertEqual(self.current.read_bytes(), damaged)
                self.assertEqual(self.recovery_copies('backups'), [self.newer if existing else self.first])
                self.assertEqual(self.recovery_copies('review'), [] if existing else [self.first])
                self.assertTrue(marker.exists())
                self.assertEqual(self.notices, [])

    def test_old_install_read_only_after_review_copy(self):
        self.check_read_only_retirement(False)

    def test_old_install_read_only_with_good_backup(self):
        self.check_read_only_retirement(True)

    def test_restart_after_copy_before_retirement(self):
        marker = self.leave_session(self.install('old'), self.first)
        self.install('new')
        damaged = bytes(len(self.first))
        self.current.write_bytes(damaged)
        with patch.object(play, 'retire', side_effect=RuntimeError('simulated interruption')):
            with self.assertRaisesRegex(RuntimeError, 'simulated interruption'):
                self.start('new')
        self.assertTrue(marker.exists())
        self.assertEqual(self.recovery_copies('review'), [self.first])
        self.assertEqual(self.recovery_copies('backups'), [])
        self.assertEqual(self.current.read_bytes(), damaged)
        code, said = self.start('new')
        self.assertEqual(code, play.DAMAGED_EXIT, said)
        self.assertEqual(self.recovery_copies('review'), [self.first])
        self.assertEqual(self.recovery_copies('backups'), [self.first])
        self.assertEqual(self.current.read_bytes(), damaged)
        self.assertFalse(marker.exists())

    def test_restart_after_retirement_before_backup(self):
        marker = self.leave_session(self.install('old'), self.first)
        self.install('new')
        damaged = bytes(len(self.first))
        self.current.write_bytes(damaged)
        with patch.object(play, 'add_missing_backup', side_effect=RuntimeError('simulated interruption')):
            with self.assertRaisesRegex(RuntimeError, 'simulated interruption'):
                self.start('new')
        self.assertFalse(marker.exists())
        self.assertEqual(self.recovery_copies('review'), [self.first])
        self.assertEqual(self.recovery_copies('backups'), [])
        code, said = self.start('new')
        self.assertEqual(code, play.DAMAGED_EXIT, said)
        self.assertEqual(self.recovery_copies('review'), [self.first])
        self.assertEqual(self.recovery_copies('backups'), [self.first])
        self.assertEqual(self.current.read_bytes(), damaged)

    def test_deleted_main_file_with_known_start_stays_deleted(self):
        self.leave_session(self.install('old'), self.first)
        new = self.install('new')
        self.current.unlink()
        play.recover_everywhere(new.parent.parent, new, self.saves, self.current)
        self.assertFalse(self.current.exists())
        self.assertEqual(self.recovery_copies('backups'), [])
        self.assertEqual(self.recovery_copies('review'), [self.first])

    def test_a_save_that_has_moved_on_is_never_replaced(self):
        self.leave_session(self.install('old'), self.newer)
        self.install('new')
        moved_on = bytes(authored(seq1=20))
        self.current.write_bytes(moved_on)
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), moved_on)
        self.assertEqual([path.read_bytes() for path in (self.saves / 'review').iterdir()], [self.newer])
        self.assertEqual(self.notices, [play.REVIEW_NOTICE])

    def test_the_progress_of_this_installation_comes_first(self):
        own = bytes(authored(seq1=15))
        self.leave_session(self.install('old'), self.newer)
        self.leave_session(self.install('new'), own)
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), own)
        self.assertEqual([path.read_bytes() for path in (self.saves / 'review').iterdir()], [self.newer])

    def test_of_two_old_folders_the_one_played_last_comes_first(self):
        last = bytes(authored(seq1=15))
        self.leave_session(self.install('Ivalice 0.4.8'), self.newer)
        self.leave_session(self.install('Ivalice 0.4.9'), last, name='run-20260104-000000-' + 'b' * 32)
        self.install('Ivalice 0.4.10')
        self.assertEqual(self.start('Ivalice 0.4.10')[0], 0)
        self.assertEqual(self.current.read_bytes(), last)
        self.assertEqual([path.read_bytes() for path in (self.saves / 'review').iterdir()], [self.newer])

    def test_another_profile_and_an_unnamed_one_are_left_alone(self):
        self.install('new')
        for number, profile in enumerate((None, 'someone else')):
            marker = self.leave_session(self.install('old %d' % number), self.newer, profile=profile)
            self.assertEqual(self.start('new')[0], 0)
            self.assertTrue(marker.exists())
        self.assertEqual(self.current.read_bytes(), self.first)
        self.assertFalse((self.saves / 'review').exists())

    def test_an_open_window_of_the_old_version_is_left_alone(self):
        marker = self.leave_session(self.install('old'), self.newer)
        self.install('new')
        held = play.hold_session(marker.with_suffix('.lock'))
        self.addCleanup(play.release_session, held)
        self.assertEqual(self.start('new')[0], 0)
        self.assertTrue(marker.exists())
        self.assertEqual(self.current.read_bytes(), self.first)

    def test_an_old_folder_that_cannot_be_read_does_not_stop_the_game(self):
        marker = self.leave_session(self.install('old'), self.newer)
        self.install('new')
        (marker.with_name(OLD_RUN) / 'save-memory.bin').unlink()
        (marker.with_name(OLD_RUN) / 'save-memory.bin').mkdir()
        code, said = self.start('new')
        self.assertEqual(code, 0)
        self.assertIn('Keep that folder', said)
        self.assertTrue(marker.exists())

    def test_an_old_file_that_opens_but_cannot_be_read_does_not_stop_the_game(self):
        # An old folder in a cloud folder without a connection, or on a bad disk. Python names no file then.
        marker = self.leave_session(self.install('old'), self.newer)
        self.install('new')
        read = Path.read_bytes
        for unreadable in ('save-memory.bin', marker.name):
            def fail(path):
                if path.name == unreadable and 'old' in path.parts:
                    raise OSError(errno.EINVAL, 'Invalid argument')
                return read(path)

            with self.subTest(file=unreadable), patch.object(Path, 'read_bytes', fail):
                code, said = self.start('new')
                self.assertEqual(code, 0, said)
                self.assertIn('Keep that folder', said)
                self.assertTrue(marker.exists())

    def test_a_neighbour_that_never_answers_does_not_hold_up_the_start(self):
        """As with a link to a network drive that is gone. No real one is used: the question itself waits here."""
        marker = self.leave_session(self.install('old'), self.newer)
        unreachable = self.leave_session(self.install('network drive'), self.newer)
        self.install('new')
        is_folder, answer = os.path.isdir, threading.Event()
        self.addCleanup(answer.set)

        def wait_for_network(path):
            if 'network drive' in str(path):
                answer.wait(20)
            return is_folder(path)

        with patch.object(play.os.path, 'isdir', wait_for_network), patch.object(play, 'NEIGHBOUR_SECONDS', 0.5):
            began = time.monotonic()
            code, said = self.start('new')
            self.assertLess(time.monotonic() - began, 10)
        self.assertEqual(code, 0)
        self.assertIn('did not answer', said)
        self.assertIn(str(self.base / 'network drive'), said)
        self.assertEqual(self.current.read_bytes(), self.newer)  # the folder that does answer is not passed over
        self.assertFalse(marker.exists())
        self.assertTrue(unreachable.exists())

    def test_progress_in_a_neighbour_that_did_not_answer_is_found_by_a_later_start(self):
        marker = self.leave_session(self.install('old'), self.newer)
        self.install('new')
        with patch.object(play, 'answers_in_time', return_value={}):
            self.assertIn('did not answer', self.start('new')[1])
        self.assertTrue(marker.exists())
        self.assertEqual(self.current.read_bytes(), self.first)
        self.assertNotIn('did not answer', self.start('new')[1])
        self.assertEqual(self.current.read_bytes(), self.newer)

    def test_a_check_changes_nothing_in_the_old_folder(self):
        marker = self.leave_session(self.install('old'), self.newer)
        self.install('new')
        code, said = self.start('new', '--check')
        self.assertEqual(code, 0)
        self.assertIn('has newer progress; it will be kept', said)
        self.assertTrue(marker.exists())
        self.assertEqual(self.current.read_bytes(), self.first)

    def prepare_chain(self, own):
        # An older session began at B and ended at C. The player later restored
        # A and the recent session produced B again. C is separate progress.
        new = self.install('new')
        recent = new if own else self.install('recent')
        older = self.install('older')
        winner = self.leave_session(recent, self.newer, name='run-20260104-000000-' + 'b' * 32, started_ns=20)
        alternate = bytes(authored(seq1=13))
        with patch.object(self, 'first', self.newer):
            stale = self.leave_session(older, alternate, started_ns=10)
        return winner, stale, alternate

    def check_single_promotion(self, own):
        winner, stale, alternate = self.prepare_chain(own)
        code, preview = self.start('new', '--check')
        self.assertEqual(code, 0, preview)
        self.assertEqual(preview.count('has newer progress'), 1)
        self.assertIn('review folder', preview)
        self.assertEqual(self.current.read_bytes(), self.first)
        self.assertTrue(winner.exists() and stale.exists())
        self.assertFalse((self.saves / 'review').exists())
        for _ in range(2):
            code, said = self.start('new')
            self.assertEqual(code, 0, said)
            self.assertEqual(self.current.read_bytes(), self.newer)
            self.assertEqual([p.read_bytes() for p in (self.saves / 'backups').glob('*.bin')], [self.first])
            self.assertEqual([p.read_bytes() for p in (self.saves / 'review').glob('*.bin')], [alternate])
            self.assertFalse(winner.exists() or stale.exists())

    def test_previous_installation_cannot_overwrite_just_recovered_progress(self):
        self.check_single_promotion(own=True)

    def test_two_neighbours_cannot_chain_recoveries(self):
        self.check_single_promotion(own=False)

    def test_returning_installation_cannot_continue_a_recovery(self):
        winner, stale, alternate = self.prepare_chain(own=True)
        with patch.object(play, 'answers_in_time', return_value={}):
            self.assertEqual(self.start('new')[0], 0)
        self.assertFalse(winner.exists())
        self.assertTrue(stale.exists())
        self.assertEqual(self.current.read_bytes(), self.newer)
        self.assertNotIn('has newer progress', self.start('new', '--check')[1])
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), self.newer)
        self.assertEqual(self.recovery_copies('review'), [alternate])

    def test_read_only_recovered_session_cannot_undo_a_manual_restore(self):
        marker = self.leave_session(self.install('old'), self.newer, started_ns=None)
        self.install('new')
        retire = play.retire

        def deny_old(path):
            if path == marker:
                raise PermissionError(errno.EACCES, 'Read only', str(marker))
            return retire(path)

        with patch.object(play, 'retire', side_effect=deny_old):
            self.assertEqual(self.start('new')[0], 0)
            self.assertEqual(self.current.read_bytes(), self.newer)
            self.current.write_bytes(self.first)
            self.assertEqual(self.start('new')[0], 0)
            self.assertEqual(self.current.read_bytes(), self.first)
            self.assertEqual(self.recovery_copies('review'), [self.newer])
            self.assertTrue(marker.exists())

    def test_neighbour_order_uses_matches_instead_of_the_newest_filename(self):
        self.install('new')
        old = self.install('old')
        self.leave_session(old, self.newer, started_ns=None)
        other = bytes(authored(seq1=13))
        self.leave_session(self.install('recent'), other, name='run-20260104-000000', started_ns=None)
        self.leave_session(old, self.first, name='run-20260105-000000', started_ns=None)
        foreign = self.leave_session(old, other, name='run-20260106-000000', profile='elsewhere', started_ns=None)
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), other)
        self.assertEqual(self.recovery_copies('review'), [self.newer])
        self.assertTrue(foreign.exists())

    def test_new_session_observes_recovery_even_if_the_clock_runs_back(self):
        self.install('new')
        self.leave_session(self.install('old'), self.newer, started_ns=20)
        self.assertEqual(self.start('new')[0], 0)
        later = self.install('later')
        run = later / 'run-20260101-000000'
        run.mkdir()
        (run / 'save-source.bin').write_bytes(self.newer)
        successor = bytes(authored(seq1=13))
        (run / 'save-memory.bin').write_bytes(successor)
        with patch.object(play.time, 'time_ns', return_value=10):
            marker = play.write_marker(later, run, self.current, play.digest(self.current))
        marker.with_suffix('.lock').touch()
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), successor)
        self.assertFalse(marker.exists())

    def test_failed_recovery_record_leaves_the_original_and_marker_untouched(self):
        self.install('new')
        marker = self.leave_session(self.install('old'), self.newer)
        failure = PermissionError(errno.EACCES, 'Write denied', str(self.saves))
        with patch.object(play, 'write_recovery_record', side_effect=failure):
            self.assertEqual(self.start('new')[0], play.BLOCKED_EXIT)
        self.assertEqual(self.current.read_bytes(), self.first)
        self.assertTrue(marker.exists())
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), self.newer)

    def assert_bad_receipt_blocks_recovery(self, marker):
        for args in (('--check',), ()):
            code, text = self.start('new', *args)
            self.assertNotEqual(code, 0, text)
            self.assertTrue(marker.exists())
            self.assertEqual(self.current.read_bytes(), self.first)
            self.assertEqual(self.notices, [])

    def test_invalid_or_oversized_receipt_cannot_restart_recovery(self):
        self.install('new')
        marker = self.leave_session(self.install('old'), self.newer)
        record = play.recovery_file(self.current)
        for content in (b'null', b'{', b'{"generation":null,"started_ns":0}',
                        b'{"generation":1,"generation":0,"started_ns":0}',
                        b'{"generation":0,"started_ns":0}' + b' ' * 1024):
            with self.subTest(size=len(content)):
                record.write_bytes(content)
                self.assert_bad_receipt_blocks_recovery(marker)
                self.assertEqual(record.read_bytes(), content)

    def test_linked_receipt_cannot_look_like_a_fresh_profile(self):
        self.install('new')
        marker = self.leave_session(self.install('old'), self.newer)
        record = play.recovery_file(self.current)
        target = self.saves / 'unrelated'
        try:
            record.symlink_to(target)
        except OSError as error:
            if os.name == 'nt' and error.winerror in (5, 1314):
                self.skipTest('Windows denied symbolic link creation')
            raise
        self.assert_bad_receipt_blocks_recovery(marker)
        target.write_bytes(b'{"generation":0,"started_ns":0}')
        self.assert_bad_receipt_blocks_recovery(marker)
        self.assertTrue(record.is_symlink())
        self.assertEqual(target.read_bytes(), b'{"generation":0,"started_ns":0}')

    def test_windows_reparse_attribute_blocks_a_regular_looking_receipt(self):
        self.install('new')
        marker = self.leave_session(self.install('old'), self.newer)
        record = play.recovery_file(self.current)
        record.write_bytes(b'{"generation":0,"started_ns":0}')
        lstat = Path.lstat

        def reparse(path):
            info = lstat(path)
            if path != record:
                return info
            from types import SimpleNamespace
            return SimpleNamespace(st_mode=info.st_mode, st_size=info.st_size,
                                   st_file_attributes=play.stat.FILE_ATTRIBUTE_REPARSE_POINT)

        with patch.object(Path, 'lstat', reparse):
            self.assert_bad_receipt_blocks_recovery(marker)

    def test_failed_replace_and_rollback_allow_read_only_preview(self):
        self.install('new')
        marker = self.leave_session(self.install('old'), self.newer)
        record = play.recovery_file(self.current)
        replace = os.replace

        def deny(source, destination):
            if destination == self.current or (destination == record and record.exists()):
                raise PermissionError(errno.EACCES, 'Write denied', str(destination))
            return replace(source, destination)

        with patch.object(os, 'replace', side_effect=deny):
            self.assertEqual(self.start('new')[0], play.BLOCKED_EXIT)
        receipt = record.read_bytes()
        with patch.object(os, 'replace', side_effect=AssertionError('preview wrote a file')):
            code, text = self.start('new', '--check')
        self.assertEqual(code, 0, text)
        self.assertIn('review folder', text)
        self.assertEqual(record.read_bytes(), receipt)
        self.assertEqual(self.current.read_bytes(), self.first)
        self.assertTrue(marker.exists())
        self.assertFalse((self.saves / 'review').exists())

    def test_valid_local_legacy_record_still_recovers_after_an_upgrade(self):
        package = self.install('new')
        self.leave_session(self.install('old'), self.newer)
        self.assertEqual(self.start('new')[0], 0)
        later = bytes(authored(seq1=13))
        with patch.object(self, 'first', self.newer):
            self.leave_session(package, later, started_ns=None)
        self.assertIn('has newer progress', self.start('new', '--check')[1])
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), later)

    def test_legacy_local_exit_before_retirement_cannot_undo_a_restore(self):
        package = self.install('new')
        marker = self.leave_session(package, self.newer, started_ns=None)
        with patch.object(play, 'retire', side_effect=RuntimeError('Interrupted before retirement')):
            with self.assertRaisesRegex(RuntimeError, 'Interrupted before retirement'):
                self.start('new')
        self.assertEqual(self.current.read_bytes(), self.newer)
        self.current.write_bytes(self.first)
        self.assertIn('review folder', self.start('new', '--check')[1])
        self.assertTrue(marker.exists())
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), self.first)
        self.assertEqual(self.recovery_copies('review'), [self.newer])

    def test_read_only_legacy_donor_cannot_win_when_launched_locally(self):
        marker = self.leave_session(self.install('old'), self.newer, started_ns=None)
        self.install('new')
        retire = play.retire

        def deny_old(path):
            if path == marker:
                raise PermissionError(errno.EACCES, 'Read only', str(path))
            return retire(path)

        with patch.object(play, 'retire', side_effect=deny_old):
            self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), self.newer)
        self.assertTrue(marker.exists())
        self.current.write_bytes(self.first)
        self.assertIn('review folder', self.start('old', '--check')[1])
        self.assertEqual(self.start('old')[0], 0)
        self.assertEqual(self.current.read_bytes(), self.first)
        self.assertEqual(self.recovery_copies('review'), [self.newer])

    def test_retired_legacy_record_does_not_disable_new_local_fallback(self):
        package = self.install('new')
        self.leave_session(self.install('old'), self.newer, started_ns=None)
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(play.recovery_record(self.current), (1, 0, False))
        successor = bytes(authored(seq1=15))
        with patch.object(self, 'first', self.newer):
            self.leave_session(package, successor, started_ns=None)
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), successor)

    def test_failed_review_copy_leaves_both_candidates_for_retry(self):
        winner, stale, alternate = self.prepare_chain(own=True)
        error = PermissionError(errno.EACCES, 'Review denied', str(self.saves / 'review'))
        with patch.object(play, 'keep_for_review', side_effect=error):
            code, said = self.start('new')
        self.assertEqual(code, play.BLOCKED_EXIT, said)
        self.assertEqual(self.current.read_bytes(), self.first)
        self.assertTrue(winner.exists() and stale.exists())
        self.assertFalse((self.saves / 'backups').exists())
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), self.newer)
        self.assertEqual([p.read_bytes() for p in (self.saves / 'review').glob('*.bin')], [alternate])

    def test_read_only_older_record_cannot_win_on_retry(self):
        winner, stale, alternate = self.prepare_chain(own=True)
        retire = play.retire

        def deny_old(marker):
            if marker == stale:
                raise PermissionError(errno.EACCES, 'Read-only old folder', str(marker))
            return retire(marker)

        with patch.object(play, 'retire', side_effect=deny_old):
            code, said = self.start('new')
        self.assertEqual(code, 0, said)
        self.assertIn('Keep that folder', said)
        self.assertFalse(winner.exists())
        self.assertTrue(stale.exists())
        self.assertEqual(self.current.read_bytes(), self.newer)
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), self.newer)
        self.assertEqual(self.recovery_copies('review'), [alternate])
        self.assertFalse(stale.exists())

    def test_an_old_folder_of_another_account_does_not_stop_every_recovery(self):
        # v0.4.9 left a record there without new progress. This account may read it, but not remove it.
        old = self.leave_session(self.install('old'), self.first, started_ns=None)
        package = self.install('new')
        retire = play.retire

        def deny_old(marker):
            if marker == old:
                raise PermissionError(errno.EACCES, 'Folder of another account', str(marker))
            return retire(marker)

        with patch.object(play, 'retire', side_effect=deny_old):
            for sequence in (12, 13):
                progress = bytes(authored(seq1=sequence))
                with patch.object(self, 'first', self.current.read_bytes()):
                    self.leave_session(package, progress, name='run-202601%d-000000' % sequence,
                                       started_ns=sequence, generation=play.recovery_record(self.current)[0])
                self.assertEqual(self.start('new')[0], 0)
                self.assertEqual(self.current.read_bytes(), progress)
            self.current.write_bytes(self.first)  # a restored backup stays restored
            self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), self.first)
        self.assertTrue(old.exists())

    def test_unreadable_older_result_cannot_win_on_retry(self):
        winner, stale, alternate = self.prepare_chain(own=False)
        read = Path.read_bytes

        def unavailable(path):
            if path.name == 'save-memory.bin' and path.parent.parent == stale.parent:
                raise OSError(errno.EIO, 'Old disk unavailable')
            return read(path)

        with patch.object(Path, 'read_bytes', unavailable):
            code, said = self.start('new')
        self.assertEqual(code, 0, said)
        self.assertIn('Recovery deferred', said)
        self.assertEqual(self.current.read_bytes(), self.first)
        self.assertTrue(winner.exists() and stale.exists())
        self.assertEqual([p.read_bytes() for p in (self.saves / 'review').glob('*.bin')], [self.newer])
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), self.newer)
        self.assertFalse(winner.exists() or stale.exists())
        self.assertCountEqual([p.read_bytes() for p in (self.saves / 'review').glob('*.bin')], [self.newer, alternate])

    def test_a_later_launch_can_recover_an_actual_successor(self):
        self.install('new')
        self.leave_session(self.install('old'), self.newer)
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), self.newer)
        after = bytes(authored(seq1=13))
        with patch.object(self, 'first', self.newer):
            self.leave_session(self.install('later'), after, started_ns=30)
        self.assertEqual(self.start('new')[0], 0)
        self.assertEqual(self.current.read_bytes(), after)
        self.assertFalse((self.saves / 'review').exists())

    def test_external_restore_during_scan_is_not_overwritten(self):
        winner, stale, alternate = self.prepare_chain(own=True)
        restored = bytes(authored(seq1=20))
        retire = play.retire

        def restore_while_scanning(marker):
            retire(marker)
            if marker == stale:
                self.current.write_bytes(restored)

        with patch.object(play, 'retire', side_effect=restore_while_scanning):
            code, said = self.start('new')
        self.assertEqual(code, 0, said)
        self.assertEqual(self.current.read_bytes(), restored)
        self.assertTrue(winner.exists())
        self.assertFalse(stale.exists())
        self.assertCountEqual([p.read_bytes() for p in (self.saves / 'review').glob('*.bin')], [self.newer, alternate])


if __name__ == '__main__':
    unittest.main()
