"""Headless step controller tests with authored replay rows and a fake child."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import redirect_stdout
import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import run_dev_boot as runner
import step_dev_boot as control


class StepTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve() / 'DevBoot'
        self.package = self.root / 'startup-20261114-1'
        self.package.mkdir(parents=True)
        (self.package / 'preparation.json').write_text('{}')
        self.run = self.package / 'run-01'
        self.step = self.run / 'step'
        self.settings = dict(at=50, wait_seconds=600, max_commands=256)

    def init(self, prefix=b'2 1\r\n4 0\r\n', at=50):
        self.settings['at'] = at
        (self.step / 'commands').mkdir(parents=True)
        (self.run / 'step-settings.json').write_text(json.dumps(self.settings))
        if prefix is not None:
            (self.run / 'input-replay.txt').write_bytes(prefix)
        self.ack(0, at)

    def ack(self, seq, frame, mask=0, hold=0, settle=0, start=None, release=None, reason=None):
        slot = None if reason in ('closed', 'wait_timeout') else 'snapshots/slot-%d' % (seq % 2)
        state = dict(seq=seq, frame=frame, status='closed' if reason else 'paused', mask=mask,
                     hold=hold, settle=settle, press_frame=start, release_frame=release,
                     capture_dir=slot, reason=reason)
        if seq == 0:
            state['supports_touch'] = True
        if slot:
            dest = self.step / slot
            dest.mkdir(parents=True, exist_ok=True)
            for name in ('top.bmp', 'bottom.bmp'):
                (dest / name).write_bytes(b'authored')
        control.publish(self.step / ('state-%04d.json' % seq), json.dumps(state).encode())

    def session(self):
        session = control.Session(self.run, self.root)
        session.refresh()
        return session

    def test_full_cold_prefix_absolute_gap_tap_idle_and_close(self):
        self.init()
        session = self.session()
        self.assertEqual(session.send('tap', control.button_mask('L+A'), 4, 60), 1)
        self.assertEqual((self.step/'commands/command-0001.txt').read_bytes(), b'1 513 4 60\n')
        self.assertEqual(self.session().summary()['pending_seq'], 1)
        with self.assertRaisesRegex(ValueError, 'already exists'):
            self.session().send('tap', 2, 1, 1)
        self.ack(1, 115, 513, 4, 60, 51, 55)
        self.assertEqual(self.session().send('idle', settle=40), 2)
        self.ack(2, 155, settle=40)
        self.assertEqual(self.session().send('tap', 1, 1, 2), 3)
        self.ack(3, 159, 1, 1, 2, 156, 157)
        self.session().send('close')
        self.assertEqual((self.step/'commands/command-0004.txt').read_bytes(), b'4 close\n')
        self.ack(4, 159, reason='closed')
        session = self.session()
        session.await_ack(4, 0)
        exported = Path(session.export())
        self.assertEqual(exported.read_bytes(), b'2 1\r\n4 0\r\n51 513\n55 0\n156 1\n157 0\n159 0\n')
        self.assertEqual(session.export(), str(exported))
        self.assertEqual(len(list((self.step/'snapshots').glob('slot-*/*.bmp'))), 4)
        self.assertTrue(all(Path(x).is_file() for x in session.summary()['screens']))
        with self.assertRaisesRegex(ValueError, 'live acknowledged pause'):
            session.send('idle', settle=1)

    def test_fast_concurrent_senders_cannot_replace_command(self):
        self.init()
        def send(mask):
            try:
                self.session().send('tap', mask, 1, 1)
                return mask
            except ValueError as error:
                self.assertIn('already exists', str(error))
        with ThreadPoolExecutor(max_workers=2) as pool:
            accepted = [key for key in pool.map(send, [1, 2]) if key]
        self.assertEqual(len(accepted), 1)
        self.assertEqual((self.step/'commands/command-0001.txt').read_text(), '1 %d 1 1\n' % accepted[0])

    def test_stylus_prefix_preserved_across_button_steps(self):
        prefix = b'0 1 0 0\r\n3 0 255 191\r\n7 0'
        self.init(prefix)
        self.ack(1, 56, 2, 3, 2, 51, 54)
        exported = Path(self.session().export()).read_bytes()
        self.assertEqual(exported, prefix + b'\n51 2\n54 0\n56 0\n')
        self.assertEqual(control.events(exported)[1], (3, 0, 255, 191))
        for row in (b'0 0 256 0', b'0 0 0 192', b'0 0 0', b'0 0 0 0 0', b'0 0 -1 0'):
            with self.subTest(row=row), self.assertRaises(ValueError):
                control.events(row + b'\n1 0\n')
        with self.assertRaises(ValueError):
            control.events(b'0 0 1 2\n')

    def test_end_marker_capacity_before_publish(self):
        self.settings['max_commands'] = 1
        prefix = ''.join('%d 0\n' % n for n in range(8191)).encode()
        self.init(prefix, at=8191)
        session = self.session()
        with self.assertRaisesRegex(ValueError, '8192'):
            session.send('tap', 1, 1, 1)
        with self.assertRaisesRegex(ValueError, '8192'):
            session.send('touch', hold=1, settle=1, contact=(0, 0))
        self.assertEqual(session.send('idle', settle=1), 1)
        self.ack(1, 8192, settle=1, reason='command_limit')
        exported = Path(self.session().export()).read_bytes()
        self.assertEqual(len(control.events(exported)), 8192)
        with self.assertRaises(ValueError):
            control.events(exported + b'8193 0\n')

    def test_session_rejects_out_of_range_recorded_cap(self):
        self.settings['max_commands'] = 2049
        self.init(None)
        with self.assertRaisesRegex(ValueError, 'max_commands'):
            self.session()

    def test_legacy_session_rejects_live_stylus_before_publish(self):
        self.init(b'1 0 10 10\n3 0\n')
        path = self.step / 'state-0000.json'
        initial = json.loads(path.read_bytes())
        del initial['supports_touch']
        path.write_text(json.dumps(initial))
        session = self.session()
        with self.assertRaisesRegex(ValueError, 'does not support live stylus'):
            session.send('touch', contact=(0, 0), hold=1, settle=1)
        self.assertFalse(list((self.step / 'commands').iterdir()))
        self.assertEqual(session.send('tap', 1, 1, 1), 1)

    def test_stylus_validation(self):
        self.init(None)
        session = self.session()
        for contact in ((256, 0), (0, 192), (-1, 0), (False, 0)):
            with self.subTest(contact=contact), self.assertRaises(ValueError):
                session.send('touch', hold=1, settle=1, contact=contact)
        self.assertFalse(list((self.step / 'commands').iterdir()))
        self.ack(1, 54, hold=1, settle=2, start=51, release=52)
        path = self.step / 'state-0001.json'
        base = json.loads(path.read_bytes())
        for fields in ({'x': 0}, {'x': 0, 'y': 192}, {'x': True, 'y': 0},
                       {'x': 0, 'y': 0, 'mask': 1}, {'x': 0, 'y': 0, 'release_frame': 55}):
            path.write_text(json.dumps(dict(base, **fields)))
            with self.subTest(fields=fields), self.assertRaises(ValueError):
                self.session()

    def test_frame_overflow(self):
        self.init(None, at=control.U64_MAX)
        with self.assertRaisesRegex(ValueError, 'overflow'):
            self.session().send('idle', settle=1)

    def test_prefix_equality_final_no_newline_and_rejected_state(self):
        self.init(b'3 1\n50 0', at=50)
        self.assertEqual(Path(self.session().export()).read_bytes(), b'3 1\n50 0')
        self.ack(1, 54, mask=1, hold=1, settle=2, start=51, release=52)
        self.assertEqual(Path(self.session().export()).read_bytes(), b'3 1\n50 0\n51 1\n52 0\n54 0\n')
        self.ack(2, 57, mask=1, hold=1, settle=1, start=55, release=58)
        with self.assertRaisesRegex(ValueError, 'inconsistent frame'):
            self.session()

    def test_long_session_acknowledges_last_command_and_exports_its_endpoint(self):
        self.settings['max_commands'] = 2048
        self.init(None)
        for seq in range(1, 2048):
            self.ack(seq, 50 + seq, settle=1)
        session = self.session()
        self.assertEqual(session.send('idle', settle=1), 2048)
        self.assertEqual((self.step/'commands/command-2048.txt').read_text(), '2048 0 0 1\n')
        self.ack(2048, 2098, settle=1, reason='command_limit')
        session.refresh()
        self.assertEqual((session.seq, session.last['reason']), (2048, 'command_limit'))
        self.assertEqual(Path(session.export()).read_text(), '2098 0\n')
        with self.assertRaisesRegex(ValueError, 'live acknowledged pause'):
            session.send('idle', settle=1)
        self.assertEqual(len(list((self.step/'snapshots').glob('slot-*/*.bmp'))), 4)

    def test_cli_private_root(self):
        self.init(None)

        def cli(*action, root=self.root):
            return subprocess.run(
                [sys.executable, control.__file__, '--private-root', str(root), str(self.run),
                 '--wait', '0', *action], capture_output=True, text=True, timeout=10)

        ready = cli('ready')
        self.assertEqual(ready.returncode, 0, ready.stderr)
        self.assertEqual(json.loads(ready.stdout)['state']['frame'], 50)
        other_root = self.root.parent / 'other' / 'DevBoot'
        other_root.mkdir(parents=True)
        refused = cli('tap', 'B', root=other_root)
        self.assertNotEqual(refused.returncode, 0)
        self.assertIn('outside explicit DevBoot root', refused.stderr)
        command = self.step / 'commands/command-0001.txt'
        self.assertFalse(command.exists())

        # The fake child acknowledges after the nonblocking send returns.
        sent = cli('tap', 'A', '--hold', '1', '--settle', '2')
        self.assertIn('awaiting acknowledgement', sent.stderr)
        self.assertEqual(command.read_bytes(), b'1 1 1 2\n')
        status = cli('status')
        self.assertEqual(status.returncode, 0, status.stderr)
        self.assertEqual(json.loads(status.stdout)['pending_seq'], 1)
        self.ack(1, 54, mask=1, hold=1, settle=2, start=51, release=52)
        exported = cli('export')
        self.assertEqual(exported.returncode, 0, exported.stderr)
        path = Path(json.loads(exported.stdout)['cold_replay'])
        self.assertEqual(path.parent, self.run)
        self.assertEqual(path.read_bytes(), b'51 1\n52 0\n54 0\n')
        self.ack(2, 80, settle=26)
        self.ack(3, 80, reason='closed')
        previous = cli('export','--at-step','1')
        self.assertEqual(previous.returncode,0,previous.stderr)
        self.assertEqual(json.loads(previous.stdout),dict(run=str(self.run),step=1,frame=54,cold_replay=str(path)))
        self.assertEqual(path.read_bytes(),b'51 1\n52 0\n54 0\n')
        original = cli('export','--at-step','0')
        self.assertEqual(original.returncode,0,original.stderr)
        self.assertEqual(Path(json.loads(original.stdout)['cold_replay']).read_bytes(),b'50 0\n')
        for missing in ('-1','4','1000000'):
            self.assertNotEqual(cli('export','--at-step',missing).returncode,0)
        latest = cli('export')
        self.assertEqual(latest.returncode,0,latest.stderr)
        self.assertEqual(Path(json.loads(latest.stdout)['cold_replay']).read_bytes(),b'51 1\n52 0\n80 0\n')

    def test_cli_ready_export_close_timeout_and_neutral_only(self):
        self.init(None)
        with patch.object(control, 'DEFAULT_ROOT', self.root), redirect_stdout(io.StringIO()) as result:
            control.main([str(self.run), '--wait', '0', 'ready'])
            self.assertEqual(json.loads(result.getvalue())['state']['frame'], 50)
        session = self.session()
        self.assertEqual(Path(session.export()).read_text(), '50 0\n')
        with self.assertRaisesRegex(ValueError, 'awaiting acknowledgement'):
            session.await_ack(1, 0)
        self.ack(1, 50, reason='wait_timeout')
        self.assertEqual(self.session().last['reason'], 'wait_timeout')
        (self.run/'process.json').write_text('{"exit":0}')
        with self.assertRaisesRegex(ValueError, 'ended before acknowledgement'):
            self.session().await_ack(2, 0)

    def test_overall_deadline_is_separate_from_idle_and_legacy_is_unknown(self):
        self.init()
        legacy = self.session().summary()['time_budget']
        self.assertIsNone(legacy['overall_remaining_seconds_estimate'])
        self.assertEqual(legacy['command_idle_limit_seconds'], 600)
        self.settings.update(overall_timeout_seconds=960, overall_deadline_unix_seconds=1960.75)
        (self.run/'step-settings.json').write_text(json.dumps(self.settings))
        with patch.object(control.time, 'time', return_value=1420.25):
            budget = self.session().summary()['time_budget']
        self.assertEqual(budget['overall_remaining_seconds_estimate'], 540)
        self.assertEqual(budget['overall_deadline_utc'], '1970-01-01T00:32:40+00:00')
        self.assertEqual(budget['commands_remaining'], 256)
        with patch.object(control.time, 'time', return_value=2000):
            self.assertEqual(self.session().summary()['time_budget']['overall_remaining_seconds_estimate'], 0)
        (self.run/'process.json').write_text('{"exit":0}')
        with patch.object(control.time, 'time', return_value=1500):
            budget = self.session().summary()['time_budget']
        self.assertEqual((budget['overall_remaining_seconds_estimate'], budget['commands_remaining']), (0, 0))

    def test_confinement_and_runner_checks(self):
        args = argparse.Namespace(step_at=50, step_wait_seconds=None, step_max_commands=None,
                                  window=False, replay_tail_frames=None, out=self.run)
        for unsafe in (self.root.parent/'run-01', self.root/'run-01', self.package/'unrelated'):
            with self.assertRaises(ValueError):
                control.private_run(unsafe, self.root)
        env = {}
        self.assertEqual(control.step_settings(args, env, self.root), self.settings)
        with patch.object(args, 'step_max_commands', 2048):
            self.assertEqual(control.step_settings(args, env, self.root)['max_commands'], 2048)
        args.step_at = None
        self.assertIsNone(control.step_settings(args, env, self.root))
        self.assertFalse(env)
        args.step_at = 50
        for field, value in (('window', True), ('step_wait_seconds', 1801),
                             ('step_max_commands', 2049), ('replay_tail_frames', 2), ('step_at', 0)):
            with self.subTest(field=field), patch.object(args, field, value), self.assertRaises(ValueError):
                control.step_settings(args, {}, self.root)

    def test_runner_config_prefix_snapshot_process_and_outer_timeout(self):
        prefix = self.package/'authored-prefix.txt'
        prefix.write_bytes(b'1 1\n49 0\n')
        def child(command, *, env, timeout, **kwargs):
            self.assertEqual(timeout, 960)
            self.assertEqual(env['IVALICE_DEV_STEP_AT'], '50')
            self.assertEqual(env['IVALICE_DEV_STEP_MAX_COMMANDS'], '256')
            self.assertEqual(env['IVALICE_DEV_STEP_WAIT_SECONDS'], '600')
            self.assertEqual(Path(env['IVALICE_DEV_STEP_DIR']), self.step)
            self.assertFalse(self.step.exists())
            self.assertEqual(Path(env['IVALICE_DEV_INPUT_REPLAY']).read_bytes(), prefix.read_bytes())
            self.assertNotIn('IVALICE_DEV_WINDOW', env)
            raise runner.subprocess.TimeoutExpired(command, timeout)
        argv = ['run_dev_boot.py', '--exe', 'authored-placeholder', '--out', str(self.run),
                '--input-replay', str(prefix), '--step-at', '50', '--seconds', '960', '--no-retention']
        with patch.object(runner, 'DEFAULT_ROOT', self.root), patch.object(sys, 'argv', argv), \
             patch.object(runner.subprocess, 'run', side_effect=child), \
             patch.object(runner.time, 'time', return_value=1000), redirect_stdout(io.StringIO()):
            runner.main()
        expected = dict(self.settings, overall_timeout_seconds=960, overall_deadline_unix_seconds=1960)
        self.assertEqual(json.loads((self.run/'step-settings.json').read_text()), expected)
        self.assertEqual(json.loads((self.run/'process.json').read_text())['step'], self.settings)
        self.assertEqual(json.loads((self.run/'process.json').read_text())['status'], 'TIMEOUT_KILLED')
        self.assertTrue((self.run/'retention-opt-out.json').is_file())
        self.assertFalse(list(self.root.glob('.ivalice-*.lock')))

    def test_handoff_keeps_exact_transitions_and_requires_neutral_input(self):
        source = b'2 1\r\n3 3\r\n4 2\n5 0\n8 0 12 15\n9 0 0 0\r\n12 0\n15 0'
        self.assertEqual(runner.replay_for_handoff(source, 1, True), b'1 0\n')
        expected = b'2 1\r\n3 3\r\n4 2\n5 0\n'
        for frame in (5, 6, 7):
            self.assertEqual(runner.replay_for_handoff(source, frame, True), expected)
        for frame, release in ((2, 5), (3, 5), (4, 5), (8, 12), (10, 12)):
            with self.subTest(frame=frame), self.assertRaisesRegex(ValueError, f'next neutral frame is {release}'):
                runner.replay_for_handoff(source, frame, True)
        self.assertEqual(runner.replay_for_handoff(source, 12, True), source[:-4])
        self.assertEqual(runner.replay_for_handoff(source, 16, True), source)
        with self.assertRaisesRegex(ValueError, 'must follow the prefix'):
            runner.replay_for_handoff(source, 5, False)
        # Validate the source before trimming: a duplicate frame in the discarded tail is still invalid.
        with self.assertRaisesRegex(ValueError, 'order'):
            runner.replay_for_handoff(source + b'\n15 0', 5, True)

    def test_trimmed_runner_branches_without_modifying_source(self):
        recording = self.package / 'long.txt'
        original = b'1 1\r\n3 0\r\n20 2\n22 0\n'
        recording.write_bytes(original)
        branch = b'1 1\r\n3 0\r\n'

        def child(command, *, env, **kwargs):
            self.assertEqual(Path(env['IVALICE_DEV_INPUT_REPLAY']).read_bytes(), branch)
            self.ack(0, 10)
            return subprocess.CompletedProcess(command, 0)

        argv = ['run_dev_boot.py', '--exe', 'placeholder', '--out', str(self.run), '--private-root',
                str(self.root), '--input-replay', str(recording), '--trim-replay-to-step', '--no-retention']
        with patch.object(sys, 'argv', argv), self.assertRaisesRegex(ValueError, 'requires'):
            runner.main()
        self.assertFalse(self.run.exists())
        with patch.object(sys, 'argv', argv + ['--step-at', '2']), self.assertRaisesRegex(ValueError, 'held'):
            runner.main()
        self.assertFalse(self.run.exists())
        with patch.object(sys, 'argv', argv + ['--step-at', '10']), \
             patch.object(runner.subprocess, 'run', side_effect=child), redirect_stdout(io.StringIO()):
            runner.main()
        self.assertEqual(recording.read_bytes(), original)
        receipt = json.loads((self.run / 'process.json').read_bytes())['input_replay']
        self.assertEqual(receipt, dict(path=str(recording), sha256=hashlib.sha256(original).hexdigest(),
                                       handoff_frame=10, snapshot_sha256=hashlib.sha256(branch).hexdigest()))
        self.assertEqual(Path(self.session().export()).read_bytes(), branch + b'10 0\n')


if __name__ == '__main__':
    unittest.main()
