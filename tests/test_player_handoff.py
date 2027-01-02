"""Exercise the staged player launcher with isolated files and a fake runner."""
import contextlib
import io
import os
import shutil
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import play
from test_ffta2_save_commit import authored, formatted, REGULAR


class PlayerHandoff(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = Path(temp.name)
        self.saves = self.base / 'save folder'
        self.saves.mkdir()
        self.current = self.saves / 'current.bin'
        self.current.write_bytes(authored())
        self.build = self.base / 'build'
        self.package = self.build / 'DevBoot/startup-20260101-001'
        native = self.package / 'native-build-01'
        native.mkdir(parents=True)
        (native / ('ivalice_dev_boot.exe' if os.name == 'nt' else 'ivalice_dev_boot')).touch(mode=0o700)
        self.args = ['--build', str(self.build), '--saves', str(self.saves)]
        self.new = bytes(authored(seq1=12))
        self.before = self.current.read_bytes()
        self.paths = []

    def fake(self, argv, **options):
        out = Path(argv[argv.index('--out') + 1])
        source = Path(argv[argv.index('--save-source') + 1])
        self.assertNotEqual(source, self.current)
        self.assertTrue(play.marker_path(self.package, out).is_file())
        self.assertEqual(source.read_bytes(), self.current.read_bytes())
        out.mkdir()
        self.paths.append(out)
        (out / 'save-memory.bin').write_bytes(self.new)
        return subprocess.CompletedProcess(argv, 0)

    def start(self, runner):
        with patch.object(play, 'data_home', return_value=self.base), \
             patch.object(play.subprocess, 'run', side_effect=runner), \
             contextlib.redirect_stdout(io.StringIO()):
            return play.main(self.args)

    @contextlib.contextmanager
    def deny_metadata(self, filename):
        # Reproduce the newer pathlib behaviour on every supported Python version.
        # The convenience checks hide the error, but an explicit stat reports it.
        original_stat = Path.stat
        original_is_file = Path.is_file

        def denied(path, *args, **kwargs):
            if path.name == filename and kwargs.get('follow_symlinks', True):
                raise PermissionError('Temporary metadata failure')
            return original_stat(path, *args, **kwargs)

        def hidden(path, *args, **kwargs):
            if path.name == filename:
                return False
            return original_is_file(path, *args, **kwargs)

        with patch.object(Path, 'stat', denied), patch.object(Path, 'is_file', hidden):
            yield

    def test_inaccessible_output_survives_both_close_and_recovery(self):
        with self.deny_metadata('save-memory.bin'), contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(self.start(self.fake), play.BLOCKED_EXIT)
            marker = play.marker_path(self.package, self.paths[0])
            self.assertTrue(marker.is_file())
            self.assertEqual(self.start(self.fake), play.BLOCKED_EXIT)
            self.assertEqual(len(self.paths), 1)
            self.assertTrue(marker.is_file())
            self.assertEqual(self.current.read_bytes(), self.before)
        self.assertTrue(play.recover(self.package, self.saves, self.current))
        self.assertEqual(self.current.read_bytes(), self.new)
        self.assertFalse(marker.exists())

    def test_missing_output_before_game_start_leaves_no_pending_session(self):
        def no_game(command, **options):
            return subprocess.CompletedProcess(command, 1)

        self.assertEqual(self.start(no_game), 1)
        self.assertEqual(self.current.read_bytes(), self.before)
        self.assertFalse(list(self.package.glob('session-*')))

    def test_inaccessible_current_cannot_skip_the_backup(self):
        with self.deny_metadata('current.bin'), self.assertRaises(PermissionError):
            play.replace_current(self.saves, self.current, self.new)
        self.assertEqual(self.current.read_bytes(), self.before)
        play.replace_current(self.saves, self.current, self.new)
        copies = play.backup_files(self.saves / 'backups')
        self.assertEqual([path.read_bytes() for path in copies], [self.before])

    def test_marker_access_failure_protects_the_run_from_cleanup(self):
        oldest = self.package / 'run-20250101-120000'
        oldest.mkdir()
        for day in range(2, play.KEEP_RUNS + 3):
            (self.package / f'run-202501{day:02d}-120000').mkdir()
        marker = play.marker_path(self.package, oldest)
        marker.write_text('{}')
        original_lstat = Path.lstat
        original_exists = Path.exists

        def denied(path, *args, **kwargs):
            if path == marker:
                raise PermissionError('Temporary marker failure')
            return original_lstat(path, *args, **kwargs)

        def hidden(path, *args, **kwargs):
            return False if path == marker else original_exists(path, *args, **kwargs)

        # During recovery the launcher cannot know whether this marker holds pending progress.
        with patch.object(Path, 'lstat', denied), contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(self.start(self.fake), play.BLOCKED_EXIT)
        self.assertEqual(self.paths, [])
        self.assertEqual(self.current.read_bytes(), self.before)

        # Once recovery has read the marker, a later access error only prevents deletion.
        can_prune = play.can_prune_run

        def check_during_cleanup(package, run):
            with patch.object(Path, 'lstat', denied), patch.object(Path, 'exists', hidden):
                return can_prune(package, run)

        with patch.object(play, 'can_prune_run', check_during_cleanup):
            self.assertEqual(self.start(self.fake), 0)
        self.assertTrue(oldest.is_dir())
        self.assertFalse((self.package / 'run-20250102-120000').exists())

    def test_cleanup_skips_inaccessible_runs_without_blocking_another_profile(self):
        pending = self.package / 'run-20250101-120000'
        finished = self.package / 'run-20250101-120001'
        pending.mkdir()
        finished.mkdir()
        other = self.base / 'other' / 'current.bin'
        marker = play.write_marker(self.package, pending, other, None)
        original = Path.resolve

        def denied(path, *args, **kwargs):
            if path == pending:
                self.fail('Cleanup inspected a run with a pending session')
            if path == finished:
                raise PermissionError('Temporary run folder failure')
            return original(path, *args, **kwargs)

        with patch.object(Path, 'resolve', denied):
            self.assertEqual(self.start(self.fake), 0)
            self.assertFalse(play.can_prune_run(self.package, finished))
        self.assertEqual(self.current.read_bytes(), self.new)
        self.assertTrue(marker.exists() and pending.exists() and finished.exists())

    def test_two_opens_same_second_stale_progress_goes_to_review(self):
        def stale(argv, **kw):
            result = self.fake(argv, **kw)
            self.current.write_bytes(authored(seq1=14))
            return result
        with patch.object(play.time, 'strftime', return_value='20261220-123000'):
            self.assertEqual(self.start(stale), play.REVIEW_EXIT)
            self.assertEqual(self.current.read_bytes(), authored(seq1=14))
            self.assertEqual([p.read_bytes() for p in (self.saves/'review').iterdir()], [self.new])
            self.new = bytes(authored(seq1=15))
            self.assertEqual(self.start(self.fake), 0)
        self.assertEqual(self.current.read_bytes(), self.new)
        self.assertEqual(len(set(self.paths)), 2)
        self.assertFalse(list(self.package.glob('session-*')))
        self.assertFalse(list(self.package.glob('save-in-*')))

    def test_recovery_is_profile_scoped_and_check_is_read_only(self):
        def crash(argv, **kw):
            self.fake(argv, **kw)
            raise InterruptedError('synthetic loss of launcher')
        with self.assertRaises(InterruptedError):
            self.start(crash)
        self.assertEqual(self.current.read_bytes(), self.before)
        other = self.base / 'another profile'
        other.mkdir()
        (other/'current.bin').write_bytes(self.before)
        self.assertIsNone(play.recover(self.package, other, other/'current.bin'))
        self.args.append('--check')
        self.assertEqual(self.start(lambda *a, **kw: self.fail('launched in check mode')), 0)
        self.assertEqual(self.current.read_bytes(), self.before)
        self.assertTrue(list(self.package.glob('session-*')))
        self.assertTrue(play.recover(self.package, self.saves, self.current))
        self.assertEqual(self.current.read_bytes(), self.new)
        self.assertIsNone(play.recover(self.package, self.saves, self.current))

    def test_uncommitted_or_blank_writes_never_replace_save(self):
        partial = authored()
        partial[REGULAR + 2 * 0x3408] ^= 1
        # A write that was cut off is normal. A result that is no save at all is reported (code 1).
        for candidate, code in [(partial, 0), (bytes(65536), 1), (bytes([255])*65536, 1), (bytes(12), 1)]:
            self.new = candidate
            self.assertEqual(self.start(self.fake), code)
            self.assertEqual(self.current.read_bytes(), self.before)
        self.assertFalse((self.saves/'backups').exists())

    def test_two_process_exclusion(self):
        # One helper only. It must see the parent's pending commit after release.
        script = """
import sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import play
folder = Path(sys.argv[2])
print('ready', flush=True)
with play.save_transaction(folder):
    print((folder/'current.bin').read_bytes()[0], flush=True)
"""
        with play.save_transaction(self.saves):
            proc = subprocess.Popen([sys.executable, '-B', '-c', script,
                                     str(Path(play.__file__).parent), str(self.saves)],
                                    stdout=subprocess.PIPE, text=True)
            self.addCleanup(proc.stdout.close)
            self.assertEqual(proc.stdout.readline().strip(), 'ready')
            with self.assertRaises(subprocess.TimeoutExpired):
                proc.wait(timeout=0.25)
            self.current.write_bytes(b'K' * 65536)
        self.assertEqual(proc.wait(timeout=12), 0)
        self.assertEqual(proc.stdout.readline().strip(), '75')

    def test_replace_failure_keeps_old_save_and_recovers_after_retry(self):
        replace = os.replace
        def deny_current(src, dst):
            if Path(dst) == self.current:
                raise PermissionError('synthetic sharing violation')
            return replace(src, dst)
        with patch.object(play.os, 'replace', side_effect=deny_current):
            with contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(self.start(self.fake), play.BLOCKED_EXIT)
        self.assertEqual(self.current.read_bytes(), self.before)
        self.assertFalse(list(self.saves.glob('.saving-*')))
        self.assertTrue(play.recover(self.package, self.saves, self.current))
        self.assertEqual(self.current.read_bytes(), self.new)

    def test_a_new_save_reaches_the_disk_before_its_session_is_forgotten(self):
        # The save folder and the game can be on two disks. Each writes its changes when it likes.
        steps = []

        def note(name, action):
            def noted(*args, **kwargs):
                result = action(*args, **kwargs)
                steps.append((name, str(args[-1])))
                return result
            return noted

        for run, newer_current, folder in (('run-20261221-120000', None, self.saves),
                                           ('run-20261221-130000', bytes(authored(seq1=40)), self.saves / 'review')):
            self.dead_session(run, self.before, self.new)
            self.current.write_bytes(newer_current or self.before)
            steps.clear()
            with patch.object(play.os, 'replace', note('name', os.replace)), \
                 patch.object(play.os, 'rename', note('name', os.rename)), \
                 patch.object(play.os, 'fsync', note('to disk', os.fsync)), \
                 patch.object(play, 'retire', note('forget', play.retire)):
                self.assertTrue(play.recover(self.package, self.saves, self.current))
            names = [name for name, _ in steps]
            forgotten = names.index('forget')
            self.assertEqual(names[forgotten - 2:forgotten], ['name', 'to disk'])
            self.assertEqual(Path(steps[forgotten - 2][1]).parent, folder)

    def test_repeated_failures_do_not_push_out_older_backups(self):
        # Found with the real game: every start with a read-only current.bin added one more
        # identical backup, and only the newest 20 are kept.
        backups = self.saves / 'backups'
        backups.mkdir()
        (backups / 'save-20250101-120000.bin').write_bytes(b'O' * 65536)
        with patch.object(play.os, 'replace', side_effect=PermissionError('read-only')):
            for _ in range(25):
                with self.assertRaises(PermissionError):
                    play.replace_current(self.saves, self.current, self.new)
        self.assertEqual(len(list(backups.iterdir())), 2)
        play.replace_current(self.saves, self.current, self.new)
        self.assertEqual(self.current.read_bytes(), self.new)
        self.assertEqual(len(list(backups.iterdir())), 2)

    def test_locked_save_retries_after_clock_rollback_do_not_evict_distinct_backups(self):
        backups = self.saves / 'backups'
        backups.mkdir()
        history = [bytes(authored(seq1=20 + index)) for index in range(play.KEEP_BACKUPS)]
        for index, data in enumerate(history[:-3]):
            (backups / f'save-20250101-1200{index:02d}.bin').write_bytes(data)
        (backups / 'save-20261227-140000.bin').write_bytes(history[-3])
        (backups / 'save-20261227-140000-000003.bin').write_bytes(history[-2])
        (backups / 'save-20990101-120000-999999.bin').write_bytes(history[-1])
        self.dead_session('run-20261221-120000', self.before, self.new)
        with patch.object(play.time, 'strftime', return_value='20261227-140000'):
            with patch.object(play.os, 'replace', side_effect=PermissionError('locked')):
                for _ in range(3):
                    with self.assertRaises(PermissionError):
                        play.recover(self.package, self.saves, self.current)
            self.assertEqual(self.current.read_bytes(), self.before)
            self.assertEqual(len(play.backup_files(backups)), play.KEEP_BACKUPS + 1)
            self.assertTrue(play.recover(self.package, self.saves, self.current))
        self.assertEqual(self.current.read_bytes(), self.new)
        self.assertEqual((backups / 'save-20261227-140000-000004.bin').read_bytes(), self.before)
        copies = [path.read_bytes() for path in play.backup_files(backups)]
        self.assertEqual(len(copies), play.KEEP_BACKUPS)
        self.assertTrue(set(copies) == set(history[1:] + [self.before]))

    def test_restored_oldest_survives_two_saves_with_one_future_backup(self):
        backups = self.saves / 'backups'
        backups.mkdir()
        for index in range(play.KEEP_BACKUPS):
            year = 2099 if index == play.KEEP_BACKUPS - 1 else 2025
            (backups / f'save-{year}0101-1200{index:02d}.bin').write_bytes(authored(seq1=20 + index))
        restored = play.backup_files(backups)[0].read_bytes()
        self.current.write_bytes(restored)
        later = bytes(authored(seq1=51))
        with patch.object(play.time, 'strftime', return_value='20261227-140000'):
            play.replace_current(self.saves, self.current, self.new)
        with patch.object(play.time, 'strftime', return_value='20261227-140001'):
            play.replace_current(self.saves, self.current, later)
        self.assertEqual(self.current.read_bytes(), later)
        copies = [path.read_bytes() for path in play.backup_files(backups)]
        self.assertEqual(len(copies), play.KEEP_BACKUPS)
        self.assertTrue(restored in copies)
        self.assertTrue(self.new in copies)

    def test_locked_retries_reuse_the_copy_even_when_all_history_is_in_the_future(self):
        backups = self.saves / 'backups'
        backups.mkdir()
        history = [bytes(authored(seq1=20 + index)) for index in range(play.KEEP_BACKUPS)]
        for index, data in enumerate(history):
            (backups / f'save-20990101-1200{index:02d}.bin').write_bytes(data)
        with patch.object(play.os, 'replace', side_effect=PermissionError('locked')):
            for index in range(play.KEEP_BACKUPS + 1):
                with patch.object(play.time, 'strftime', return_value=f'20261227-1400{index:02d}'):
                    with self.assertRaises(PermissionError):
                        play.replace_current(self.saves, self.current, self.new)
        self.assertEqual(self.current.read_bytes(), self.before)
        self.assertEqual(len(play.backup_files(backups)), play.KEEP_BACKUPS + 1)
        with patch.object(play.time, 'strftime', return_value='20261227-140100'):
            play.replace_current(self.saves, self.current, self.new)
        self.assertEqual(self.current.read_bytes(), self.new)
        copies = [path.read_bytes() for path in play.backup_files(backups)]
        self.assertEqual(len(copies), play.KEEP_BACKUPS)
        self.assertTrue(set(copies) == set(history[1:] + [self.before]))

    def test_clock_moving_forward_keeps_a_fresh_copy_of_restored_progress(self):
        backups = self.saves / 'backups'
        backups.mkdir()
        (backups / 'save-20250101-120000.bin').write_bytes(self.before)
        (backups / 'save-20250101-120001.bin').write_bytes(authored(seq1=15))
        with patch.object(play.time, 'strftime', return_value='20261227-140000'):
            play.replace_current(self.saves, self.current, self.new)
        self.assertEqual((backups / 'save-20261227-140000.bin').read_bytes(), self.before)

    def test_recovery_during_close_does_not_recreate_the_marker(self):
        def other_launcher_recovers(lock):
            with play.save_transaction(self.saves):
                self.assertTrue(play.recover(self.package, self.saves, self.current))

        with patch.object(play, 'wait_for_game', other_launcher_recovers):
            self.assertEqual(self.start(self.fake), 0)
        self.assertEqual(self.current.read_bytes(), self.new)
        self.assertEqual(len(play.backup_files(self.saves / 'backups')), 1)
        self.assertFalse(list(self.package.glob('session-*')))
        self.assertTrue(play.can_prune_run(self.package, self.paths[0]))

    def test_legacy_recovery_keeps_an_older_release_compatible(self):
        import json
        folder = self.package / 'run-20261220-120000'
        folder.mkdir()
        (folder / 'save-memory.bin').write_bytes(self.new)
        play.marker_path(self.package, folder).write_text(json.dumps({
            'run': folder.name, 'pid': 0, 'source_sha256': play.digest(self.current)
        }), encoding='utf-8')
        self.assertTrue(play.recover(self.package, self.saves, self.current))
        self.assertEqual(self.current.read_bytes(), self.new)

    def dead_session(self, name, start, output):
        """What a session leaves behind when it dies: its run folder and its marker."""
        import json
        folder = self.package / name
        folder.mkdir()
        (folder / 'save-source.bin').write_bytes(start)
        (folder / 'save-memory.bin').write_bytes(output)
        play.marker_path(self.package, folder).write_text(json.dumps({
            'run': name, 'pid': 0, 'source_sha256': play.hashlib.sha256(start).hexdigest(),
            'profile': play.profile_key(self.current)}), encoding='utf-8')

    def review(self):
        folder = self.saves / 'review'
        return sorted(p.read_bytes() for p in folder.iterdir()) if folder.is_dir() else []

    def test_dead_session_behind_a_newer_save_goes_to_review(self):
        # Found with the real game: A saved and was ended by force while B was open; B saved
        # and closed. The next start said nothing about A and left it in the build folder.
        self.dead_session('run-20261221-120000-' + 'a' * 32, self.before, self.new)
        newer = bytes(authored(seq1=20))
        self.current.write_bytes(newer)
        self.assertIn('review', str(play.recover(self.package, self.saves, self.current, apply=False)))
        self.assertEqual(self.review(), [])
        self.assertIn('review', str(play.recover(self.package, self.saves, self.current)))
        self.assertEqual(self.current.read_bytes(), newer)
        self.assertEqual(self.review(), [self.new])
        self.assertFalse(list(self.package.glob('session-*')))
        self.assertIsNone(play.recover(self.package, self.saves, self.current))
        self.assertEqual(self.review(), [self.new])

    def test_two_dead_sessions_from_one_save_are_both_kept(self):
        older = bytes(authored(seq1=16))
        self.dead_session('run-20261221-120000-' + 'a' * 32, self.before, older)
        self.dead_session('run-20261221-130000-' + 'b' * 32, self.before, self.new)
        self.assertTrue(play.recover(self.package, self.saves, self.current))
        self.assertEqual(self.current.read_bytes(), self.new)
        self.assertEqual(self.review(), [older])
        self.assertFalse(list(self.package.glob('session-*')))

    def assert_same_second_recovery(self, *, legacy):
        # Both windows start from the same save. The older one's random suffix sorts first in reverse order.
        older = bytes(authored(seq1=16))
        earlier_name = 'run-20261221-120000-' + 'f' * 32
        later_name = 'run-20261221-120000-' + '0' * 32
        earlier_ns = 1_800_000_000_100_000_000
        later_ns = earlier_ns + 500_000_000
        times = []
        for name, output, started in [(earlier_name, older, earlier_ns), (later_name, self.new, later_ns)]:
            self.dead_session(name, self.before, output)
            run = self.package / name
            marker = play.marker_path(self.package, run)
            if not legacy:
                with patch.object(play.time, 'time_ns', return_value=started):
                    play.write_marker(self.package, run, self.current, play.digest(self.current))
                # A restored folder can have file times in the opposite order.
                started = later_ns if started == earlier_ns else earlier_ns
            os.utime(marker, ns=(started, started))
            times.append(marker.stat().st_mtime_ns)
        if legacy and times[0] == times[1]:
            self.skipTest('The filesystem cannot distinguish these legacy marker times')

        preview = play.recover(self.package, self.saves, self.current, apply=False)
        self.assertIn('(%s) has newer progress' % later_name, preview)
        self.assertEqual(self.current.read_bytes(), self.before)
        self.assertEqual(self.review(), [])
        self.assertEqual(len(list(self.package.glob('session-*.json'))), 2)
        play.recover(self.package, self.saves, self.current)
        self.assertEqual(self.current.read_bytes(), self.new)
        self.assertEqual(self.review(), [older])
        self.assertIsNone(play.recover(self.package, self.saves, self.current))

    def test_same_second_recovery_uses_recorded_start_before_random_suffix_or_file_time(self):
        self.assert_same_second_recovery(legacy=False)

    def test_same_second_legacy_recovery_uses_marker_time_before_random_suffix(self):
        self.assert_same_second_recovery(legacy=True)

    def test_scratch_copy_of_a_dead_session_is_removed(self):
        name = 'run-20261221-120000-' + 'a' * 32
        self.dead_session(name, self.before, self.new)
        staged = self.package / ('save-in-' + name[len('run-'):] + '.bin')
        staged.write_bytes(self.before)
        other = self.package / 'save-in-20261221-120001.bin'  # no record of its own: not touched
        other.write_bytes(b'x')
        self.assertTrue(play.recover(self.package, self.saves, self.current))
        self.assertFalse(staged.exists())
        self.assertTrue(other.exists())

    def test_messages_reach_the_log_with_any_folder_name(self):
        # The launcher sends the messages to a file; a user name outside the Windows code page
        # must not stop the game from starting.
        saves = self.base / 'Jos\u00e9 \u30a4\u30f4\u30a1\u30ea\u30fc\u30b9'
        saves.mkdir()
        (saves / 'current.bin').write_bytes(self.before)
        log = self.base / 'last-session.txt'
        with log.open('wb') as out:
            done = subprocess.run([sys.executable, '-B', str(Path(play.__file__)), '--build', str(self.build),
                                   '--saves', str(saves), '--check'], stdout=out, stderr=subprocess.STDOUT,
                                  env=dict(os.environ, PYTHONIOENCODING='cp1252'))
        self.assertEqual(done.returncode, 0, log.read_bytes()[-300:])
        self.assertIn(b'Check only', log.read_bytes())

    def test_a_session_kept_in_review_has_its_own_exit_code(self):
        def stale(argv, **kw):
            result = self.fake(argv, **kw)
            self.current.write_bytes(authored(seq1=14))
            return result
        self.assertEqual(self.start(stale), play.REVIEW_EXIT)
        self.assertNotIn(play.REVIEW_EXIT, (0, 1, 2, play.BLOCKED_EXIT))
        c = (Path(play.__file__).parent / 'launcher/ivalice_launcher.c').read_text(encoding='utf-8')
        self.assertIn('code == %d) { /* play.py REVIEW_EXIT */' % play.REVIEW_EXIT, c)
        for name in ('BLOCKED_EXIT', 'KEPT_EXIT', 'DAMAGED_EXIT', 'LOCKED_EXIT', 'UNREAD_EXIT', 'SETUP_EXIT',
                     'TRADE_EXIT'):
            self.assertIn('code == %d) { /* play.py %s */' % (getattr(play, name), name), c)

    def test_blocked_save_folder_is_explained_and_picked_up_later(self):
        # Found with the real game: a read-only current.bin gave a Python traceback.
        for error in (PermissionError(13, 'Permission denied'), OSError(28, 'No space left on device')):
            with self.subTest(error=error):
                self.current.write_bytes(self.before)
                text = io.StringIO()
                with patch.object(play, 'replace_current', side_effect=error), \
                     contextlib.redirect_stderr(text):
                    self.assertEqual(self.start(self.fake), play.BLOCKED_EXIT)
                    self.assertEqual(self.current.read_bytes(), self.before)
                    self.assertIn('start the game again', text.getvalue())
                    self.assertTrue(list(self.package.glob('session-*')))
                    # Still blocked at the next start: the game must not open and hide the problem.
                    never = lambda *a, **k: self.fail('the game was started')
                    self.assertEqual(self.start(never), play.BLOCKED_EXIT)
                self.assertTrue(play.recover(self.package, self.saves, self.current))
                self.assertEqual(self.current.read_bytes(), self.new)
                self.assertFalse(list(self.package.glob('session-*')))

    def test_blank_save_left_by_an_older_version_does_not_block_progress(self):
        # v0.4.6 stored the untouched save chip as current.bin when it was closed at the title.
        for blank in (b'\xff' * 65536, bytes(65536)):
            with self.subTest(blank=blank[:1]):
                for earlier in self.package.glob('run-*'):
                    shutil.rmtree(earlier)  # with a whole save in there, a blank current one would be a damaged one
                self.current.write_bytes(blank)
                self.assertEqual(self.start(self.fake), 0)
                self.assertEqual(self.current.read_bytes(), self.new)
                self.assertEqual(self.review(), [])
                self.current.write_bytes(blank)
                self.dead_session('run-20261221-12000%d-' % blank[0].__and__(1) + 'a' * 32, blank, self.new)
                self.assertTrue(play.recover(self.package, self.saves, self.current))
                self.assertEqual(self.current.read_bytes(), self.new)

    def test_window_without_any_save_is_not_other_progress(self):
        # Measured with the real game: a window closed at the title leaves a formatted chip.
        empty = bytes(formatted())
        played, self.new = self.new, empty
        self.assertEqual(self.start(self.fake), 0)                 # over a real save: nothing to keep
        self.assertEqual(self.current.read_bytes(), self.before)
        self.dead_session('run-20261221-120000-' + 'a' * 32, self.new, empty)
        self.current.write_bytes(bytes(authored(seq1=20)))
        self.assertIsNone(play.recover(self.package, self.saves, self.current))
        self.assertEqual(self.review(), [])
        # The other way round: the first real save of a new game may replace an empty chip.
        self.new = played
        def other_window_closed_at_title(argv, **kw):
            result = self.fake(argv, **kw)
            self.current.write_bytes(empty)
            return result
        self.assertEqual(self.start(other_window_closed_at_title), 0)
        self.assertEqual(self.current.read_bytes(), played)
        self.assertEqual(self.review(), [])

    def test_missing_save_at_close_is_filled_but_a_dead_session_does_not_undo_it(self):
        def removed(argv, **kw):
            result = self.fake(argv, **kw)
            self.current.unlink()
            return result
        self.assertEqual(self.start(removed), 0)
        self.assertEqual(self.current.read_bytes(), self.new)
        self.dead_session('run-20261221-120000-' + 'a' * 32, self.before, bytes(authored(seq1=16)))
        self.current.unlink()
        self.assertIn('review', str(play.recover(self.package, self.saves, self.current)))
        self.assertFalse(self.current.exists())
        self.assertEqual(self.review(), [bytes(authored(seq1=16))])

    def test_a_stop_in_trade_is_told_apart_from_other_errors(self):
        stops = {
            'reason=missing native code cpu=1 pc=027f0fdc': play.TRADE_EXIT,
            'reason=missing native code cpu=1 pc=037f92dc': play.TRADE_EXIT,
            'reason=missing native code cpu=1 pc=02000000': play.KEPT_EXIT,
            'reason=missing native code cpu=0 pc=027f0fdc': play.KEPT_EXIT,
            'reason=another error cpu=1 pc=027f0fdc': play.KEPT_EXIT,
        }
        for number, (stop, expected) in enumerate(stops.items()):
            with self.subTest(stop=stop):
                self.new = authored(seq1=14 + number)
                def stopped(argv, **kw):
                    self.fake(argv, **kw)
                    (self.paths[-1] / 'stderr.log').write_text('DEV_BOOT_STOP %s mode=Thumb instructions=5\n' % stop)
                    return subprocess.CompletedProcess(argv, 1)
                self.assertEqual(self.start(stopped), expected)
                self.assertEqual(self.current.read_bytes(), self.new)
        def unsaved(argv, **kw):
            self.fake(argv, **kw)
            (self.paths[-1] / 'save-memory.bin').write_bytes(self.new)
            (self.paths[-1] / 'stderr.log').write_text(
                'DEV_BOOT_STOP reason=missing native code cpu=1 pc=027f0fdc mode=Thumb instructions=5\n')
            return subprocess.CompletedProcess(argv, 1)
        self.assertEqual(self.start(unsaved), play.TRADE_EXIT)

    def test_the_game_is_told_where_its_file_is_now(self):
        seen = []
        def look(argv, **kw):
            seen.append(kw['env'].get('IVALICE_GAME_FILE'))
            return self.fake(argv, **kw)
        with patch.dict(play.os.environ):
            play.os.environ.pop('IVALICE_GAME_FILE', None)
            self.start(look)
            roms = self.package.parent.parent / 'ROMs'
            roms.mkdir(exist_ok=True)
            (roms / 'FFTA2_USA.nds').write_bytes(b'authored')
            self.new = authored(seq1=20)
            self.start(look)
        self.assertEqual(seen, [None, str((roms / 'FFTA2_USA.nds').resolve())])

    def test_helper_error_keeps_the_progress_and_is_still_reported(self):
        def failed(argv, **kw):
            self.fake(argv, **kw)
            return subprocess.CompletedProcess(argv, 1)
        self.assertEqual(self.start(failed), play.KEPT_EXIT)
        self.assertEqual(self.current.read_bytes(), self.new)
        self.assertEqual(self.review(), [])
        def failed_unsaved(argv, **kw):
            self.fake(argv, **kw)
            return subprocess.CompletedProcess(argv, play.REVIEW_EXIT)
        self.assertEqual(self.start(failed_unsaved), 1)  # nothing new, and not mistaken for a review copy

    def test_failed_helper_never_replaces_a_newer_save(self):
        newer = bytes(authored(seq1=20))
        def failed(argv, **kw):
            self.fake(argv, **kw)
            self.current.write_bytes(newer)
            return subprocess.CompletedProcess(argv, 1)
        self.assertEqual(self.start(failed), play.REVIEW_EXIT)
        self.assertEqual(self.current.read_bytes(), newer)
        self.assertEqual(self.review(), [self.new])

    def test_backup_that_cannot_be_deleted_does_not_block_saving(self):
        backups = self.saves / 'backups'
        backups.mkdir()
        for n in range(play.KEEP_BACKUPS):
            (backups / ('save-20250101-1200%02d.bin' % n)).write_bytes(bytes([n + 1]) * 65536)
        unlink = Path.unlink
        def held(path, *a, **k):
            if path.name == 'save-20250101-120000.bin':
                raise PermissionError('held by another program')
            return unlink(path, *a, **k)
        with patch.object(play.Path, 'unlink', held):
            self.assertEqual(self.start(self.fake), 0)
        self.assertEqual(self.current.read_bytes(), self.new)
        self.assertIn(self.before, [p.read_bytes() for p in backups.iterdir()])

    def test_new_backup_survives_a_clock_set_back(self):
        backups = self.saves / 'backups'
        backups.mkdir()
        for n in range(play.KEEP_BACKUPS):
            (backups / ('save-20990101-1200%02d.bin' % n)).write_bytes(bytes([n + 1]) * 65536)
        self.assertEqual(self.start(self.fake), 0)
        kept = [p.read_bytes() for p in backups.iterdir()]
        self.assertIn(self.before, kept)
        self.assertEqual(len(kept), play.KEEP_BACKUPS)

    def test_old_run_folder_in_use_does_not_stop_the_game(self):
        for n in range(play.KEEP_RUNS + 2):
            (self.package / ('run-2025010%d-120000' % (n + 1))).mkdir()
        with patch.object(play.shutil, 'rmtree', side_effect=PermissionError('log file open')):
            self.assertEqual(self.start(self.fake), 0)
        self.assertEqual(self.current.read_bytes(), self.new)

    def test_read_only_save_is_replaced(self):
        os.chmod(self.current, 0o444)
        self.assertEqual(self.start(self.fake), 0)
        self.assertEqual(self.current.read_bytes(), self.new)
        self.assertFalse(list(self.package.glob('save-in-*')))

    def test_cut_off_copy_never_keeps_a_normal_name(self):
        with patch.object(play.os, 'fsync', side_effect=OSError(28, 'No space left on device')):
            with self.assertRaises(OSError):
                play.preserve_copy(self.saves / 'review', self.new, 'review-')
        self.assertEqual(list((self.saves / 'review').iterdir()), [])

    def test_restored_backup_stays_restored(self):
        # The session's save was already made current, but its record could not be removed.
        self.dead_session('run-20261221-120000-' + 'a' * 32, self.before, self.new)
        self.current.write_bytes(self.new)
        self.assertIsNone(play.recover(self.package, self.saves, self.current))
        self.assertFalse(list(self.package.glob('session-*')))
        self.current.write_bytes(self.before)  # the player restores the older backup
        self.assertIsNone(play.recover(self.package, self.saves, self.current))
        self.assertEqual(self.current.read_bytes(), self.before)

    def test_progress_that_is_already_in_backups_or_review_is_not_copied_again(self):
        newer = bytes(authored(seq1=20))
        self.current.write_bytes(newer)
        for place, prefix in (('backups', 'save-'), ('review', 'review-')):
            play.preserve_copy(self.saves / place, self.new, prefix)
            self.dead_session('run-20261221-12000%d-' % len(place) + 'a' * 32, self.before, self.new)
            play.recover(self.package, self.saves, self.current)
            self.assertFalse(list(self.package.glob('session-*')))
            self.assertLessEqual(len(self.review()), 1)
            for p in (self.saves / 'backups').iterdir():
                p.unlink()
        self.assertEqual(self.review(), [self.new])

    def test_reused_process_number_does_not_hide_a_dead_session(self):
        import json
        name = 'run-20261221-120000-' + 'a' * 32
        self.dead_session(name, self.before, self.new)
        marker = play.marker_path(self.package, self.package / name)
        data = json.loads(marker.read_text())
        data['pid'] = os.getppid()  # some other program that is running now
        marker.write_text(json.dumps(data))
        self.assertIsNone(play.recover(self.package, self.saves, self.current))  # older record: the number is all there is
        marker.with_suffix('.lock').touch()  # records of this version also have a lock, and nobody holds it
        self.assertTrue(play.recover(self.package, self.saves, self.current))
        self.assertEqual(self.current.read_bytes(), self.new)
        self.assertFalse(list(self.package.glob('session-*')))

    def test_game_that_outlives_its_launcher_is_not_taken_over(self):
        # Real processes: a launcher that is ended, and a "game" two levels down that stays open.
        import time
        name = 'run-20261221-120000-' + 'a' * 32
        self.dead_session(name, self.before, self.new)
        lock = play.marker_path(self.package, self.package / name).with_suffix('.lock')
        tools = str(Path(play.__file__).parent)
        game = "import sys,time; print('open', flush=True); sys.stdin.close(); time.sleep(60)"
        helper = ("import sys,subprocess; sys.path.insert(0, %r); import run_dev_boot as r\n"
                  "p = subprocess.Popen([sys.executable, '-c', %r], stdout=open(sys.argv[1], 'wb'), "
                  "stderr=subprocess.DEVNULL, stdin=subprocess.DEVNULL, **r.session_lock_options())\n"
                  "open(sys.argv[1] + '.pid', 'w').write(str(p.pid)); p.wait()" % (tools, "import time; time.sleep(60)"))
        launcher = ("import sys,subprocess,os; sys.path.insert(0, %r); import play; from pathlib import Path\n"
                    "held = play.hold_session(Path(sys.argv[1]))\n"
                    "subprocess.run([sys.executable, '-c', %r, sys.argv[2]], env=play.lock_environment(os.environ, held), "
                    "**play.lock_options(held))" % (tools, helper))
        note = self.base / 'game.txt'
        proc = subprocess.Popen([sys.executable, '-c', launcher, str(lock), str(note)])
        pidfile = Path(str(note) + '.pid')
        game_pid = None
        try:
            until = time.time() + 20
            while not (pidfile.is_file() and pidfile.read_text()) and time.time() < until:
                time.sleep(0.05)
            game_pid = int(pidfile.read_text())
            self.assertIsNone(play.recover(self.package, self.saves, self.current))
            proc.kill()
            proc.wait()
            helper_gone = time.time() + 0.5
            while time.time() < helper_gone:
                self.assertIsNone(play.recover(self.package, self.saves, self.current))
            self.assertEqual(self.current.read_bytes(), self.before)
        finally:
            proc.kill()
            proc.wait()
            if game_pid:
                import signal
                os.kill(game_pid, signal.SIGTERM)
        until = time.time() + 10
        while self.current.read_bytes() == self.before and time.time() < until:
            play.recover(self.package, self.saves, self.current)
            time.sleep(0.05)
        self.assertEqual(self.current.read_bytes(), self.new)
        self.assertFalse(list(self.package.glob('session-*')))

    def test_later_starts_mention_the_review_folder(self):
        out = io.StringIO()
        def run():
            with patch.object(play, 'data_home', return_value=self.base), \
                 patch.object(play.subprocess, 'run', side_effect=self.fake), contextlib.redirect_stdout(out):
                return play.main(self.args)
        run()
        self.assertNotIn('the review folder holds', out.getvalue())
        play.preserve_copy(self.saves / 'review', self.before, 'review-')
        run()
        self.assertIn(str(self.saves / 'review'), out.getvalue())

    def test_damaged_save_names_the_backups_folder(self):
        self.current.write_bytes(b'short')
        text = io.StringIO()
        with contextlib.redirect_stderr(text):
            self.assertEqual(self.start(self.fake), play.DAMAGED_EXIT)
        self.assertIn(str(self.saves / 'backups'), text.getvalue())
        self.assertFalse((self.saves / 'backups').exists())
        self.assertIn('If no backup exists, keep the damaged file', text.getvalue())
        self.assertNotIn('Copies of earlier saves are in', text.getvalue())
        self.assertEqual(self.current.read_bytes(), b'short')

    def test_four_launchers_at_once_keep_one_save_and_three_review_copies(self):
        # Real launcher processes; the "game" waits until all four are open, then saves something different.
        script = """
import sys, time, subprocess
from pathlib import Path
sys.path[:0] = [sys.argv[1], sys.argv[2]]
import play
from test_ffta2_save_commit import authored
n, meet = int(sys.argv[3]), Path(sys.argv[4])
def game(argv, **options):
    out = Path(argv[argv.index('--out') + 1]); out.mkdir()
    (out / 'save-memory.bin').write_bytes(authored(seq1=30 + n))
    (meet / str(n)).touch()
    until = time.time() + 30
    while len(list(meet.iterdir())) < 4 and time.time() < until: time.sleep(0.02)
    return subprocess.CompletedProcess(argv, 0)
play.subprocess.run = game
play.data_home = lambda: meet.parent
sys.exit(play.main(sys.argv[5:]))
"""
        meet = self.base / 'meet'
        meet.mkdir()
        here = Path(__file__).resolve().parent
        procs = [subprocess.Popen([sys.executable, '-B', '-c', script, str(here), str(here.parent / 'tools'), str(n),
                                   str(meet)] + self.args, stdout=subprocess.DEVNULL) for n in range(4)]
        codes = sorted(p.wait(timeout=60) for p in procs)
        self.assertEqual(codes, [0] + [play.REVIEW_EXIT] * 3)
        made = {bytes(authored(seq1=30 + n)) for n in range(4)}
        self.assertEqual(len(self.review()), 3)
        self.assertTrue(set(self.review()) | {self.current.read_bytes()} == made)
        self.assertTrue([p.read_bytes() for p in (self.saves / 'backups').iterdir()] == [self.before])
        self.assertFalse(list(self.package.glob('session-*')))

    def test_dead_session_without_new_progress_is_not_offered(self):
        partial = bytearray(self.before)
        partial[REGULAR + 2 * 0x3408] ^= 1
        for n, output in enumerate((self.before, bytes(partial), bytes(65536), b'short')):
            self.dead_session('run-20261221-12000%d-' % n + 'a' * 32, self.before, output)
        self.current.write_bytes(authored(seq1=20))
        self.assertIsNone(play.recover(self.package, self.saves, self.current))
        self.assertEqual(self.review(), [])
        self.assertFalse(list(self.package.glob('session-*')))


if __name__ == '__main__':
    unittest.main()
