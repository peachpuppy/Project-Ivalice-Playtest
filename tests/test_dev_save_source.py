"""Authored files only; never invoke a game executable."""
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import dev_save_source as save
import run_dev_boot as runner


class SaveSourceTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name).resolve() / 'DevBoot'
        self.root.mkdir()
        self.source = self.root / 'previous.bin'
        self.data = bytes((i * 17 + 3) & 255 for i in range(save.SIZE))
        self.source.write_bytes(self.data)
        self.args = SimpleNamespace(save_source=self.source, save_scratch=True,
            out=self.root/'fresh', exe=Path(sys.executable), seconds=1,
            performance=False, cpu_sample=False, replay_tail_frames=None,
            input_replay=None, window=False, frame_diagnostic=False, copy_diagnostic=False)

    def prepare(self, env=None):
        return save.prepare_save_source(self.args, {} if env is None else env, self.root)

    def test_default_clears_inherited_source(self):
        self.args.save_source = None
        env = {'IVALICE_DEV_SAVE_SOURCE': 'unrequested.bin'}
        self.assertEqual(self.prepare(env), (None, None))
        self.assertNotIn('IVALICE_DEV_SAVE_SOURCE', env)
        save.stage_save_source(self.args.out, env, None)
        self.assertFalse(self.args.out.exists())

    def test_snapshot_and_recorded_hash_preserve_original(self):
        info, data = self.prepare()
        self.assertEqual(data, self.data)
        self.assertEqual(info['sha256'], hashlib.sha256(data).hexdigest())
        self.assertFalse(info['playable_save_verified'])
        self.args.out.mkdir()
        env = {}
        save.stage_save_source(self.args.out, env, data)
        snapshot = self.args.out / 'save-source.bin'
        self.assertEqual(snapshot.read_bytes(), self.data)
        self.assertEqual(self.source.read_bytes(), self.data)
        self.assertEqual(env['IVALICE_DEV_SAVE_SOURCE'], str(snapshot))
        # Once staged, later changes to original cannot change the run snapshot.
        self.source.write_bytes(b'changed original by test owner')
        self.assertEqual(snapshot.read_bytes(), self.data)
        with self.assertRaises(FileExistsError):
            save.stage_save_source(self.args.out, env, data)
        self.assertEqual(snapshot.read_bytes(), self.data)

    def test_requires_scratch(self):
        self.args.save_scratch = False
        with self.assertRaises(ValueError): self.prepare()
        self.assertFalse(self.args.out.exists())

    def test_exact_size_only(self):
        for size in (0, 65535, 65537, 131072):
            with self.subTest(size=size):
                self.source.write_bytes(b'x' * size)
                with self.assertRaises(ValueError): self.prepare()
                self.assertEqual(self.source.stat().st_size, size)
                self.assertFalse(self.args.out.exists())

    def test_missing_and_directory(self):
        for source in (self.root/'missing', self.root):
            self.args.save_source = source
            with self.assertRaises(ValueError): self.prepare()

    def test_outside_source_and_output(self):
        outside = self.root.parent/'outside.bin'
        outside.write_bytes(self.data)
        self.args.save_source = outside
        with self.assertRaises(ValueError): self.prepare()
        self.args.save_source = self.source
        self.args.out = self.root.parent/'outside-output'
        with self.assertRaises(ValueError): self.prepare()
        self.assertFalse(self.args.out.exists())

    def test_existing_output_and_same_source_path(self):
        self.args.out.mkdir()
        with self.assertRaises(ValueError): self.prepare()
        self.args.out = self.source
        with self.assertRaises(ValueError): self.prepare()
        self.assertEqual(self.source.read_bytes(), self.data)

    def test_lexical_alias_rejected(self):
        for path_kind in ('source', 'output'):
            if path_kind == 'source': self.args.save_source = self.root/'..'/'DevBoot'/'previous.bin'
            else:
                self.args.save_source = self.source
                self.args.out = self.root/'..'/'DevBoot'/'fresh'
            with self.assertRaises(ValueError): self.prepare()
        self.assertEqual(self.source.read_bytes(), self.data)

    def test_symlink_alias_rejected_when_permitted(self):
        alias = self.root/'alias.bin'
        try: alias.symlink_to(self.source)
        except OSError as error: self.skipTest(str(error))
        self.args.save_source = alias
        with self.assertRaises(ValueError): self.prepare()
        self.assertEqual(self.source.read_bytes(), self.data)

    def test_runner_wires_snapshot_and_provenance(self):
        def launched(command, stdout, stderr, timeout, env):
            self.assertEqual(Path(env['IVALICE_DEV_SAVE_SOURCE']).read_bytes(), self.data)
            self.assertEqual(Path(env['IVALICE_DEV_SAVE_FILE']), self.args.out/'save-memory.bin')
            self.assertEqual(self.source.read_bytes(), self.data)
            return SimpleNamespace(returncode=0)
        with patch.object(runner, 'DEFAULT_ROOT', self.root), patch.object(runner.subprocess, 'run', side_effect=launched):
            runner.execute(self.args)
        record = json.loads((self.args.out/'process.json').read_text())
        self.assertEqual(record['save_source']['sha256'], hashlib.sha256(self.data).hexdigest())
        self.assertFalse(record['save_source']['playable_save_verified'])
        self.assertEqual(self.source.read_bytes(), self.data)

    def test_runner_default_ignores_inherited_source(self):
        self.args.save_source = None
        self.args.save_scratch = False
        def launched(command, stdout, stderr, timeout, env):
            self.assertNotIn('IVALICE_DEV_SAVE_SOURCE', env)
            self.assertNotIn('IVALICE_DEV_SAVE_FILE', env)
            return SimpleNamespace(returncode=0)
        with patch.dict(os.environ, {'IVALICE_DEV_SAVE_SOURCE': str(self.source), 'IVALICE_DEV_SAVE_FILE': str(self.source)}), patch.object(runner.subprocess, 'run', side_effect=launched):
            runner.execute(self.args)
        self.assertFalse((self.args.out/'save-source.bin').exists())
        self.assertNotIn('save_source', json.loads((self.args.out/'process.json').read_text()))
        self.assertEqual(self.source.read_bytes(), self.data)

    def test_snapshot_failure_never_launches(self):
        with patch.object(runner, 'DEFAULT_ROOT', self.root), patch.object(runner, 'stage_save_source', side_effect=PermissionError('authored deny')), patch.object(runner.subprocess, 'run') as launched:
            with self.assertRaises(PermissionError): runner.execute(self.args)
        self.assertFalse(launched.called)
        self.assertEqual(self.source.read_bytes(), self.data)

    def test_bad_source_never_launches_or_creates_output(self):
        self.source.write_bytes(b'bad')
        with patch.object(runner, 'DEFAULT_ROOT', self.root), patch.object(runner.subprocess, 'run') as launched:
            with self.assertRaises(ValueError): runner.execute(self.args)
        self.assertFalse(launched.called)
        self.assertFalse(self.args.out.exists())


if __name__ == '__main__': unittest.main()
