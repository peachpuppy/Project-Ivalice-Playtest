"""Portable private run roots using authored files and a mocked child process."""
from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import run_dev_boot as runner


class PrivateRunRoot(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.directory = Path(temp.name).resolve()
        self.root = self.directory / 'DevBoot'
        self.root.mkdir()
        self.package = self.root / 'startup-20261118-1'
        self.package.mkdir()
        (self.package / 'preparation.json').write_text('{}')
        self.source = self.root / 'original-save.bin'
        self.data = bytes(range(256)) * 256
        self.source.write_bytes(self.data)
        self.args = SimpleNamespace(private_root=self.root, exe=self.package/'game',
            out=self.package/'run-01', seconds=1, performance=False, cpu_sample=False,
            replay_tail_frames=None, input_replay=None, window=False,
            frame_diagnostic=True, copy_diagnostic=True, save_scratch=True,
            save_source=self.source, capture_frames=[1], step_at=1,
            step_wait_seconds=1, step_max_commands=1)

    def test_one_root_controls_saves_steps_and_all_diagnostics(self):
        def launched(command, stdout, stderr, timeout, env):
            for name in ('SAVE_SOURCE', 'SAVE_FILE', 'COPY_DIR', 'FRAME_DIR',
                         'CHECKPOINT_FRAME_DIR', 'CAPTURE_FRAME_DIR', 'STEP_DIR'):
                self.assertIn(self.root, Path(env['IVALICE_DEV_'+name]).parents, name)
            self.assertEqual(Path(env['IVALICE_DEV_SAVE_SOURCE']).read_bytes(), self.data)
            return SimpleNamespace(returncode=0)
        with patch.object(runner.subprocess, 'run', side_effect=launched) as child, redirect_stdout(io.StringIO()):
            runner.execute(self.args)
        child.assert_called_once()
        self.assertEqual(self.source.read_bytes(), self.data)
        self.assertTrue((self.args.out/'step-settings.json').is_file())
        self.assertEqual(json.loads((self.args.out/'process.json').read_text())['exit'], 0)

    def test_outside_diagnostic_output_rejected_before_launch(self):
        self.args.save_source = None
        self.args.save_scratch = False
        self.args.step_at = None
        self.args.capture_frames = []
        self.args.step_wait_seconds = self.args.step_max_commands = None
        self.args.out = self.directory/'outside'
        for kind in ('frame_diagnostic', 'copy_diagnostic'):
            self.args.frame_diagnostic = self.args.copy_diagnostic = False
            setattr(self.args, kind, True)
            with self.subTest(kind=kind), patch.object(runner.subprocess, 'run') as child:
                with self.assertRaises(ValueError):
                    runner.execute(self.args)
                child.assert_not_called()
                self.assertFalse(self.args.out.exists())

    def test_explicit_root_requires_existing_canonical_devboot(self):
        for root in (self.directory, self.directory/'missing'/'DevBoot', self.root/'..'/'DevBoot'):
            with self.subTest(root=root), self.assertRaises(ValueError):
                runner.selected_root(SimpleNamespace(private_root=root))
        with patch.object(runner, 'DEFAULT_ROOT', self.directory/'prior-default'):
            self.assertEqual(runner.selected_root(SimpleNamespace()), runner.DEFAULT_ROOT)

    def test_cli_run_lease_and_retention_use_explicit_root(self):
        argv = ['runner', '--exe', str(self.args.exe), '--out', str(self.args.out),
                '--private-root', str(self.root), '--seconds', '1']
        def execute(args):
            self.assertEqual(runner.selected_root(args), self.root)
            self.assertEqual(len(list(self.root.glob('.ivalice-active-run-*.lock'))), 1)
            args.out.mkdir()
        with patch.object(sys, 'argv', argv), patch.object(runner, 'execute', side_effect=execute), \
                patch.object(runner, 'retain', return_value={'bytes': 0}) as retain, redirect_stdout(io.StringIO()):
            runner.main()
        self.assertEqual(retain.call_args.args[:2], (self.root, self.package))
        self.assertIn(self.package.name, retain.call_args.kwargs['pins'])
        self.assertFalse(list(self.root.glob('.ivalice-active-*.lock')))

    def test_authored_external_run_does_not_trigger_retention(self):
        argv = ['runner', '--exe', str(self.args.exe), '--out', str(self.directory/'authored'),
                '--private-root', str(self.root)]
        with patch.object(sys, 'argv', argv), patch.object(runner, 'execute') as execute, \
                patch.object(runner, 'activity') as activity, patch.object(runner, 'retain') as retain:
            runner.main()
        execute.assert_called_once()
        activity.assert_not_called()
        retain.assert_not_called()


if __name__ == '__main__':
    unittest.main()
