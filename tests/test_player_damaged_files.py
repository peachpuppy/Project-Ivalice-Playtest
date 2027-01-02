"""Damaged, misplaced and read-only files of the launcher (tools/play.py). No game is started.

A start may refuse, but it must name the file, and no complete save may disappear."""
import contextlib
import errno
import io
import itertools
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import play
from ffta2_save_commit import DIRECTORY_SIZE
from test_ffta2_save_commit import authored

EARLIER_RUN = 'run-20260103-000000-' + 'a' * 32


class DamagedFiles(unittest.TestCase):
    """A profile with one save, and a session that saved in the game and then ended without the launcher."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = (Path(temp.name) / 'games/here')
        self.base.mkdir(parents=True)
        self.saves = self.base / 'saves'
        self.saves.mkdir()
        self.current = self.saves / 'current.bin'
        self.first = bytes(authored())
        self.newer = bytes(authored(seq1=12))
        self.current.write_bytes(self.first)
        self.package = self.base / 'build/DevBoot/startup-20260101-001'
        native = self.package / 'native-build-01'
        native.mkdir(parents=True)
        (native / ('ivalice_dev_boot.exe' if os.name == 'nt' else 'ivalice_dev_boot')).touch(mode=0o700)
        self.addCleanup(self.make_everything_writable)
        self.run = self.package / EARLIER_RUN
        self.run.mkdir()
        (self.run / 'save-source.bin').write_bytes(self.first)
        (self.run / 'save-memory.bin').write_bytes(self.newer)
        self.marker = play.marker_path(self.package, self.run)
        self.marker.write_text(json.dumps({
            'run': EARLIER_RUN, 'pid': 0, 'started_ns': 1, 'profile': play.profile_key(self.current),
            'source_sha256': play.digest(self.current)}), encoding='utf-8')
        self.lock = self.marker.with_suffix('.lock')
        self.lock.touch()
        self.played_from = []
        self.leave = None  # what the game leaves as its save; without it, the save that it started from
        self.notices = []

    def make_everything_writable(self):
        for path in self.base.rglob('*'):
            path.chmod(0o700 if path.is_dir() else 0o600)

    def play_without_saving(self, argv, **options):
        folder = Path(argv[argv.index('--out') + 1])
        folder.mkdir()
        save = Path(argv[argv.index('--save-source') + 1]).read_bytes() if '--save-source' in argv else None
        self.played_from.append(save)
        self.notices.append(options['env'].get('IVALICE_DEV_START_NOTICE'))
        if save is not None:
            (folder / 'save-source.bin').write_bytes(save)  # as dev_save_source.py does
            (folder / 'save-memory.bin').write_bytes(self.leave or save)
        return subprocess.CompletedProcess(argv, 0)

    def start(self, *more):
        """One start of the launcher: its exit code and everything it printed."""
        said = io.StringIO()
        with patch.object(play, 'data_home', return_value=self.base), \
             patch.object(play.subprocess, 'run', side_effect=self.play_without_saving), \
             contextlib.redirect_stdout(said), contextlib.redirect_stderr(said):
            code = play.main(['--build', str(self.base / 'build'), '--saves', str(self.saves), *more])
        return code, said.getvalue()

    def kept(self, folder):
        """The saves in backups/ or review/."""
        folder = self.saves / folder
        return [path.read_bytes() for path in sorted(folder.iterdir())] if folder.is_dir() else []

    def record_profile(self, profile, finished=True):
        """Say which save folder the session in self.run used: in its folder, or in the marker until it is over."""
        self.marker.unlink(missing_ok=True)
        place = self.run / play.SESSION_RECORD if finished else self.marker
        place.write_text(json.dumps({'run': EARLIER_RUN, 'source_sha256': 'any', 'profile': profile}), encoding='utf-8')

    def test_a_folder_in_the_place_of_a_session_file_is_named(self):
        for path in (self.lock, self.run / 'save-memory.bin'):
            with self.subTest(path=path.name):
                old = path.read_bytes()
                path.unlink()
                path.mkdir()
                code, said = self.start()
                self.assertEqual(code, play.UNREAD_EXIT, said)
                self.assertIn(path.name, said)
                self.assertNotIn('Could not write to the save folder', said)
                self.assertEqual(self.current.read_bytes(), self.first)
                path.rmdir()
                path.write_bytes(old)
        self.assertEqual(self.start()[0], 0)
        self.assertEqual(self.current.read_bytes(), self.newer)

    def test_a_session_file_that_opens_but_cannot_be_read_is_named(self):
        read = Path.read_bytes

        def fail(path):
            if path == self.run / 'save-memory.bin':
                raise OSError(errno.EINVAL, 'Invalid argument')  # Python names no file when only the reading fails
            return read(path)

        with patch.object(Path, 'read_bytes', fail):
            code, said = self.start()
        self.assertEqual(code, play.UNREAD_EXIT, said)
        self.assertIn('save-memory.bin', said)
        self.assertEqual(self.start()[0], 0)
        self.assertEqual(self.current.read_bytes(), self.newer)

    def test_a_missing_save_is_not_passed_over_in_silence(self):
        self.marker.unlink()  # no earlier session: only the save itself is gone
        backups = self.saves / 'backups'
        backups.mkdir()
        self.current.unlink()
        code, said = self.start()
        self.assertEqual((code, self.notices[-1]), (0, None), said)  # nothing to tell: there never was a save
        (backups / 'save-20260102-030405.bin').write_bytes(self.first)
        code, said = self.start()
        self.assertEqual((code, self.notices[-1]), (0, play.missing_notice(['backups'])))
        self.assertIn(str(backups), said)
        self.assertEqual(self.played_from, [None, None])
        self.current.write_bytes(self.newer)
        self.start()
        self.assertEqual((self.played_from[-1], self.notices[-1]), (self.newer, None))

    def test_a_missing_save_is_told_even_when_other_progress_goes_to_the_review_folder(self):
        self.current.unlink()
        for _ in range(2):  # the second start finds nothing new, but the save is still missing
            code, said = self.start()
            self.assertEqual((code, self.notices[-1]), (0, play.missing_notice(['review'])), said)
            self.assertEqual(self.kept('review'), [self.newer])
        (self.saves / 'backups').mkdir()
        (self.saves / 'backups/save-20260102-030405.bin').write_bytes(self.first)
        self.start()
        self.assertEqual(self.notices[-1], 'Your save was not found, so a new game starts. '
                                           'Copies of earlier saves are in the backups and review folders.')

    def test_read_only_files_do_not_stop_the_next_starts(self):
        # Before, the progress was taken over, but the record of the session stayed and every start ended with code 8.
        (self.saves / '.save.lock').touch()
        for path in (self.marker, self.lock, self.current, self.saves / '.save.lock'):
            path.chmod(stat.S_IREAD)
        self.assertEqual([self.start()[0], self.start()[0]], [0, 0])
        self.assertEqual(self.played_from, [self.newer, self.newer])
        self.assertEqual(self.kept('backups'), [self.first])
        self.assertFalse(self.marker.exists() or self.lock.exists())

    def test_a_check_changes_nothing_not_even_a_read_only_mark(self):
        def everything():
            return {path: (path.stat().st_mode, path.stat().st_mtime_ns, path.is_file() and path.read_bytes())
                    for path in self.base.rglob('*')}

        for path in (self.marker, self.lock, self.current):
            path.chmod(stat.S_IREAD)
        before = everything()
        code, said = self.start('--check')
        self.assertEqual(code, 0, said)
        self.assertIn('has newer progress; it will be kept', said)
        self.assertEqual(everything(), before)

    def test_an_open_window_is_left_alone_even_with_a_read_only_lock(self):
        held = play.hold_session(self.lock)
        self.addCleanup(play.release_session, held)
        self.lock.chmod(stat.S_IREAD)
        for more in ((), ('--check',)):
            code, said = self.start(*more)
            self.assertEqual(code, 0, said)
            self.assertNotIn('did not close normally', said)
        self.assertEqual(self.current.read_bytes(), self.first)
        self.assertTrue(self.marker.exists() and self.lock.exists())

    def test_a_session_that_ends_during_a_check_is_not_an_error(self):
        look = play.hold_session

        def end_first(path, only_to_look=False):
            path.unlink()  # its launcher removes the file after the check has seen it
            return look(path, only_to_look)

        with patch.object(play, 'hold_session', end_first):
            code, said = self.start('--check')
        self.assertEqual(code, 0, said)
        self.assertNotIn('Cannot start', said)
        self.lock.touch()
        with patch.object(play, 'hold_session', side_effect=PermissionError(13, 'Permission denied', str(self.lock))):
            code, said = self.start('--check')
        self.assertEqual(code, 1, said)  # any other error may hide an open window
        self.assertIn('Cannot start', said)

    def test_a_damaged_session_record_does_not_hide_its_progress(self):
        whole = self.marker.read_bytes()
        for damaged in (b'', whole[:40], bytes(len(whole)), b'\xff\xfe' + whole):
            with self.subTest(damaged=damaged[:8]):
                self.marker.write_bytes(damaged)
                self.current.write_bytes(self.first)
                self.assertEqual(self.start()[0], 0)
                self.assertEqual(self.current.read_bytes(), self.newer)
                self.assertEqual(self.notices[-1], play.RECOVERED_NOTICE)
                self.assertFalse(self.marker.exists())

    def test_a_damaged_record_never_replaces_a_save_that_it_did_not_start_from(self):
        moved_on = bytes(authored(seq1=20))
        for begin in (self.first, None):
            with self.subTest(begin=begin and len(begin)):
                self.marker.write_bytes(b'')
                self.current.write_bytes(moved_on)
                if begin is None:
                    (self.run / 'save-source.bin').unlink()
                self.assertEqual(self.start()[0], 0)
                self.assertEqual(self.current.read_bytes(), moved_on)
                self.assertEqual(self.kept('review'), [self.newer])
                self.assertEqual(self.notices[-1], play.REVIEW_NOTICE)

    def test_a_damaged_result_of_an_earlier_session_never_replaces_the_save(self):
        for damaged in (bytes(range(256)) * 256, bytes(65536), self.newer[:-1]):
            with self.subTest(size=len(damaged)):
                (self.run / 'save-memory.bin').write_bytes(damaged)
                record = self.marker.read_bytes()
                code, said = self.start()
                self.assertEqual(code, 0)
                self.assertEqual(self.current.read_bytes(), self.first)
                self.assertIn('Your current save was not changed. The damaged file is ', said)
                self.assertEqual(self.notices[-1], play.DAMAGED_NOTICE)
                self.assertFalse(self.marker.exists())
                self.marker.write_bytes(record)

    def test_a_damaged_result_without_any_current_save_does_not_stop_the_start(self):
        (self.run / 'save-memory.bin').write_bytes(b'short')
        self.current.unlink()
        self.assertEqual(self.start()[0], 0)
        self.assertEqual(self.played_from, [None])

    def test_a_damaged_save_of_the_right_size_does_not_begin_a_new_game_over_good_backups(self):
        self.marker.unlink()
        backup = self.saves / 'backups/save-20260101-000000.bin'
        backup.parent.mkdir()
        for damaged in (bytes(65536), bytes(range(256)) * 256):
            with self.subTest(damaged=damaged[:2]):
                self.current.write_bytes(damaged)
                backup.write_bytes(self.first)
                code, said = self.start()
                self.assertEqual(code, play.DAMAGED_EXIT)
                self.assertIn(str(backup.parent), said)
                self.assertEqual(self.current.read_bytes(), damaged)
                backup.unlink()
                (self.run / 'save-memory.bin').unlink(missing_ok=True)
                self.assertEqual(self.start()[0], 0)  # nothing better is there: the game may try it

    def test_a_save_that_is_damaged_after_the_first_session_is_not_lost(self):
        # There is no backup yet: the first is made when a second session has saved.
        self.marker.unlink()
        backups = self.saves / 'backups'
        for damaged in (bytes(range(256)) * 256, bytes(65536), self.newer[:1000]):
            with self.subTest(size=len(damaged)):
                self.current.write_bytes(damaged)
                self.assertEqual(self.start('--check')[0], 0 if len(damaged) == 65536 else play.DAMAGED_EXIT)
                self.assertFalse(backups.exists())  # a check changes nothing
                for _ in range(2):
                    code, said = self.start()
                    self.assertEqual(code, play.DAMAGED_EXIT, said)
                    self.assertIn(str(backups), said)
                    self.assertEqual([path.read_bytes() for path in backups.glob('*.bin')], [self.newer])
                self.assertEqual(self.current.read_bytes(), damaged)
                self.assertEqual(self.played_from, [])
                shutil.rmtree(backups)

    def test_a_save_of_another_save_folder_never_becomes_a_backup_of_this_one(self):
        for finished in (True, False):
            with self.subTest(finished=finished):
                self.record_profile('another save folder', finished)
                self.current.write_bytes(bytes(65536))
                code, said = self.start()
                self.assertEqual((code, self.played_from[-1:]), (0, [bytes(65536)]), said)  # nothing better is there
                self.assertEqual(self.kept('backups'), [])

    def test_two_players_with_their_own_save_folders_get_their_own_saves_back(self):
        self.marker.unlink()
        shutil.rmtree(self.run)
        second = self.base / 'second player'
        second.mkdir()
        (second / 'current.bin').write_bytes(authored(seq1=30))
        times = ('20260201-0000%02d' % number for number in itertools.count())
        with patch.object(play.time, 'strftime', side_effect=lambda form: next(times)):
            self.leave = self.newer
            self.assertEqual(self.start()[0], 0)
            self.leave = bytes(authored(seq1=31))
            self.assertEqual(self.start('--saves', str(second))[0], 0)
            shutil.rmtree(self.saves / 'backups')
            self.current.write_bytes(bytes(65536))
            code, said = self.start()
        self.assertEqual(code, play.DAMAGED_EXIT, said)
        self.assertEqual(self.kept('backups'), [self.newer])  # and no note: it is known whose save this is
        self.assertNotIn('did not record its save folder', said)

    def test_a_save_that_may_belong_to_another_save_folder_is_offered_with_a_warning(self):
        """v0.4.9 and older left no record in the folder of a session. With one save folder it is the player's own."""
        self.marker.unlink()
        self.current.write_bytes(bytes(65536))
        for record in (None, b'', b'{}'):
            with self.subTest(record=record):
                if record is not None:
                    (self.run / play.SESSION_RECORD).write_bytes(record)
                code, said = self.start()
                self.assertEqual(code, play.DAMAGED_EXIT, said)
                self.assertIn('did not record its save folder', said)
                backup, note = sorted((self.saves / 'backups').iterdir())
                self.assertEqual((backup.read_bytes(), note.name), (self.newer, backup.stem + '.txt'))
                self.assertIn('did not record its save folder', note.read_text(encoding='utf-8'))
                play.prune(self.saves / 'backups', 0)
                self.assertEqual(self.kept('backups'), [])  # the note goes together with its save

    def test_the_record_of_a_session_stays_in_its_folder(self):
        self.start()  # handles the earlier session, which ended without the launcher, and then this one
        runs = list(self.package.glob('run-*'))
        self.assertEqual(len(runs), 2)
        for run in runs:
            self.assertEqual(play.recorded_profile(run), play.profile_key(self.current))
        self.assertEqual(list(self.package.glob('session-*')), [])

    def test_suggestions_skip_interrupted_first_saves_and_follow_copy_order(self):
        from test_player_first_save import PAGE_BYTES, first_write
        self.marker.unlink()
        backups = self.saves / 'backups'
        backups.mkdir()
        good = backups / 'save-20260101-000000.bin'
        partial = backups / 'save-20260102-000000.bin'
        good.write_bytes(self.first)
        partial.write_bytes(first_write(0, PAGE_BYTES))
        self.current.write_bytes(bytes(65536))
        code, said = self.start('--check')
        self.assertEqual(code, play.DAMAGED_EXIT, said)
        self.assertIn(str(good), said)
        self.assertNotIn(partial.name, said)
        self.assertIn('Read any note', said)

        self.current.unlink()
        review = self.saves / 'review'
        review.mkdir()
        earlier = review / 'review-20260103-000000.bin'
        later = review / 'review-20260103-000000-000001.bin'
        earlier.write_bytes(self.first)
        later.write_bytes(self.newer)
        code, said = self.start('--check')
        self.assertEqual(code, 0, said)
        self.assertIn(str(later), said)
        self.assertNotIn(earlier.name, said)
        self.assertFalse(self.current.exists())

    def test_only_interrupted_review_copy_is_not_recommended(self):
        from test_player_first_save import PAGE_BYTES, first_write
        self.marker.unlink()
        self.current.unlink()
        review = self.saves / 'review'
        review.mkdir()
        partial = review / 'review-20260103-000000.bin'
        partial.write_bytes(first_write(0, PAGE_BYTES))
        code, said = self.start('--check')
        self.assertEqual(code, 0, said)
        self.assertIn('If you have a known good copy', said)
        self.assertNotIn('Suggested copy:', said)
        self.assertNotIn(partial.name, said)
        self.assertFalse(self.current.exists())

    def test_recovery_advice_skips_a_newer_unusable_copy(self):
        self.marker.unlink()
        backups = self.saves / 'backups'
        backups.mkdir()
        good = backups / 'save-20260101-000000.bin'
        bad = backups / 'save-20260102-000000.bin'
        good.write_bytes(self.first)
        bad.write_bytes(bytes(65536))
        self.current.write_bytes(bytes(65536))
        code, said = self.start()
        self.assertEqual(code, play.DAMAGED_EXIT, said)
        self.assertIn(str(good), said)
        self.assertNotIn(bad.name, said)
        self.assertEqual(self.current.read_bytes(), bytes(65536))
        self.assertEqual(self.played_from, [])

        self.current.unlink()
        code, said = self.start('--check')
        self.assertEqual(code, 0, said)
        self.assertIn(str(good), said)
        self.assertNotIn(bad.name, said)
        self.assertFalse(self.current.exists())
        self.assertEqual(good.read_bytes(), self.first)
        self.assertEqual(bad.read_bytes(), bytes(65536))

    def test_a_backup_that_cannot_be_opened_does_not_hide_the_others(self):
        self.marker.unlink()
        (self.saves / 'backups').mkdir()
        for name in ('save-20260101-000000.bin', 'save-20260102-000000.bin', 'save-20260103-000000.bin'):
            (self.saves / 'backups' / name).write_bytes(self.first)
        read = Path.read_bytes

        def refuse(path):
            if path.name in ('save-20260101-000000.bin', 'save-20260103-000000.bin'):
                raise PermissionError(13, 'Permission denied', str(path))
            return read(path)

        with patch.object(Path, 'read_bytes', refuse):
            self.current.write_bytes(bytes(65536))
            code, said = self.start()
            self.assertEqual(code, play.DAMAGED_EXIT, said)
            self.assertIn('save-20260102-000000.bin', said)
            self.assertNotIn('save-20260103-000000.bin', said)
            self.current.unlink()
            self.assertEqual(self.start()[0], 0)
            self.assertEqual(self.notices, [play.missing_notice(['backups'])])

    def check_copy_that_stays_shut(self, unreadable, expected_current):
        """A bad sector under one old copy. The session has new progress, and the player has to get on."""
        read = Path.read_bytes

        def fail(path):
            if path == unreadable:
                raise OSError(errno.EIO, 'Input/output error', str(path))
            return read(path)

        with patch.object(Path, 'read_bytes', fail):
            code, said = self.start()
            self.assertEqual(code, 0, said)
        self.assertEqual(self.current.read_bytes(), expected_current)
        self.assertTrue(unreadable.exists())

    def test_the_newest_backup_that_cannot_be_read_does_not_stop_every_start(self):
        unreadable = play.preserve_copy(self.saves / 'backups', bytes(authored(seq1=30)), 'save-')
        self.check_copy_that_stays_shut(unreadable, self.newer)
        copies = [path for path in play.backup_files(self.saves / 'backups') if path != unreadable]
        self.assertEqual([path.read_bytes() for path in copies], [self.first])

    def test_a_review_copy_that_cannot_be_read_does_not_stop_every_start(self):
        later = bytes(authored(seq1=40))
        self.current.write_bytes(later)
        unreadable = play.preserve_copy(self.saves / 'review', bytes(authored(seq1=30)), 'review-')
        self.check_copy_that_stays_shut(unreadable, later)
        copies = [path for path in (self.saves / 'review').iterdir() if path != unreadable]
        self.assertEqual([path.read_bytes() for path in copies], [self.newer])

    def test_an_untouched_chip_with_backups_is_still_a_new_game(self):
        self.marker.unlink()
        (self.saves / 'backups').mkdir()
        (self.saves / 'backups/save-20260101-000000.bin').write_bytes(self.first)
        self.current.write_bytes(b'\xff' * 65536)
        self.assertEqual(self.start()[0], 0)

    def test_a_full_disk_of_the_game_folder_is_named_too(self):
        self.marker.unlink()
        with patch.object(play.shutil, 'copyfile', side_effect=OSError(28, 'No space left on device')):
            code, said = self.start()
        self.assertEqual(code, play.BLOCKED_EXIT)
        self.assertIn('the disk of the game folder is full', said)
        self.assertEqual(self.played_from, [])
        self.assertEqual(self.current.read_bytes(), self.first)

    def test_controls_and_old_runs_that_cannot_be_looked_at_do_not_stop_the_game(self):
        look, search = Path.stat, Path.glob

        def refuse_controls(path, *args, **kwargs):
            if path.name == 'controls.ini':
                raise PermissionError(13, 'Access is denied', str(path))
            return look(path, *args, **kwargs)

        def refuse_runs(path, pattern, *args, **kwargs):
            if pattern == 'run-*':
                raise PermissionError(13, 'Access is denied', str(path))
            return search(path, pattern, *args, **kwargs)

        for name, refuse in (('stat', refuse_controls), ('glob', refuse_runs)):
            with self.subTest(name=name), patch.object(Path, name, refuse):
                self.assertEqual(self.start()[0], 0)

    def test_a_damaged_result_at_the_end_is_not_a_quiet_success(self):
        self.marker.unlink()
        self.leave = bytes(range(256)) * 256
        code, said = self.start()
        self.assertEqual(code, 1)
        self.assertIn('The save of this session is damaged, so your main save was not changed.', said)
        self.assertEqual(self.current.read_bytes(), self.first)
        self.assertEqual(self.kept('review'), [])

    def test_a_result_that_lost_the_last_save_never_replaces_the_whole_one(self):
        """One of the two lists is right, so it passes for a save. But the game would go back to the save before."""
        damaged = bytearray(self.first)
        damaged[DIRECTORY_SIZE:] = bytes(len(damaged) - DIRECTORY_SIZE)
        self.assertTrue(play.is_whole_save(bytes(damaged)))
        (self.run / 'save-memory.bin').write_bytes(damaged)
        self.leave = bytes(damaged)
        code, said = self.start()  # once from the session before, once from this one
        self.assertEqual(code, 1)
        self.assertEqual(said.count('The damaged file is '), 2, said)
        self.assertEqual(self.notices, [play.DAMAGED_NOTICE])
        self.assertEqual(self.current.read_bytes(), self.first)
        self.assertEqual(self.kept('backups'), [])

    def lose_last_save(self, place=DIRECTORY_SIZE + 100):
        """A disk fault in one of the two lists of current.bin. The newer list is the second one here."""
        self.marker.unlink()
        damaged = bytearray(self.first)
        damaged[place] ^= 1
        self.current.write_bytes(damaged)
        return bytes(damaged)

    def test_a_lost_last_save_is_told_with_the_place_of_a_whole_copy(self):
        damaged = self.lose_last_save()  # the newer session in self.run went on from the same save in another window
        backup = self.saves / 'backups/save-20260101-000000.bin'
        backup.parent.mkdir()
        session = self.package / 'run-20250101-000000/save-memory.bin'  # the oldest one, so its turn to be deleted
        for number in range(play.KEEP_RUNS):
            (self.package / ('run-2025020%d-000000' % (number + 1))).mkdir()
        for copy in (session, backup):
            with self.subTest(copy=copy.name):
                copy.parent.mkdir(exist_ok=True)
                copy.write_bytes(self.first)
                code, said = self.start()
                self.assertEqual(code, 0, said)
                self.assertIn('There is a whole copy of it in the backups folder next to your save.', self.notices[-1])
                named = Path(said.split('The copy is ')[1].splitlines()[0])
                self.assertEqual((named.parent, named.read_bytes()), (backup.parent.resolve(), self.first))
                self.assertEqual((self.played_from[-1], self.current.read_bytes()), (damaged, damaged))  # only told
                self.assertEqual(self.start()[0], 0)
                self.assertEqual(len(list(backup.parent.glob('*.bin'))), 1)  # one copy is enough
                shutil.rmtree(backup.parent)
                backup.parent.mkdir()
        self.assertFalse((self.saves / 'review').exists())

    def test_a_lost_last_save_is_told_even_when_nothing_can_be_copied(self):
        self.lose_last_save()
        (self.run / 'save-memory.bin').write_bytes(self.first)
        place = 'There is a whole copy of it in the folder %s of the game.' % self.run.name
        code, said = self.start('--check')
        self.assertEqual(code, 0, said)
        self.assertIn(place, said)
        self.assertFalse((self.saves / 'backups').exists())  # a check changes nothing
        with patch.object(play, 'preserve_copy', side_effect=OSError(28, 'No space left on device')):
            code, said = self.start()
        self.assertEqual(code, 0, said)
        self.assertIn(place, self.notices[-1])
        self.assertLessEqual(len(self.notices[-1]), 240)  # ivalice_dev_boot.c shows no longer ones
        self.assertTrue((self.run / 'save-memory.bin').is_file())

    def test_the_last_save_of_another_save_folder_is_not_offered(self):
        """A second save folder that began as a copy of the first one has the same older list of saves."""
        self.lose_last_save()
        self.record_profile('another save folder')
        (self.run / 'save-memory.bin').write_bytes(self.first)
        self.assertEqual((self.start()[0], self.notices[-1]), (0, None))

    def test_a_damaged_list_without_a_newer_copy_is_no_reason_for_a_message(self):
        (self.saves / 'backups').mkdir()
        (self.saves / 'backups/save-20260101-000000.bin').write_bytes(authored(9, 10))
        (self.run / 'save-memory.bin').unlink()
        self.lose_last_save()
        self.assertEqual((self.start()[0], self.notices[-1]), (0, None))  # nothing better is there
        (self.run / 'save-memory.bin').write_bytes(self.first)
        self.marker.touch()
        self.lose_last_save(100)
        self.assertEqual((self.start()[0], self.notices[-1]), (0, None))  # the older list: the game does not need it

    def test_a_damaged_result_that_was_named_is_still_there_after_many_starts(self):
        self.marker.unlink()
        self.leave = bytes(range(256)) * 256
        named = []
        seconds = ('20260201-0000%02d' % second for second in itertools.count())
        with patch.object(play.time, 'strftime', side_effect=lambda form: next(seconds)):
            for _ in range(play.KEEP_RUNS + 2):
                said = self.start()[1]
                named.append(Path(said.split('The damaged file is ')[1].splitlines()[0]))
            self.leave = None
            for _ in range(play.KEEP_RUNS + 2):
                self.assertEqual(self.start()[0], 0)
        # The newest ones stay, and the folder still does not grow without end.
        self.assertEqual([path.is_file() for path in named], [False] * 2 + [True] * play.KEEP_RUNS)
        self.assertEqual(len(list(self.package.glob('run-*'))), 2 * play.KEEP_RUNS + 1)


if __name__ == '__main__':
    unittest.main()
