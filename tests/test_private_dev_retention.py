"""Storage policy checks using authored temporary files only."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import retain_private_dev_boot as retention


class RetentionTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve() / 'DevBoot'
        self.root.mkdir()
        self.packages = []
        for n in range(1, 11):
            p = self.root / ('startup-20261112-%03d' % n)
            p.mkdir(); self.packages.append(p)
            (p / 'preparation.json').write_text(json.dumps({'extra_banks': [{'id': 'copy_cpu0_0'}]}))
            for name in ('copy_cpu0_0.c', 'copy_cpu0_0.bin', 'copy_cpu0_0.toml', 'image0.bin', 'unknown.bin'):
                (p / name).write_text('authored fixture')
            run = p / 'run-01'; run.mkdir()
            for name in ('process.json', 'stderr.log', 'native-copy.json', 'save-memory.bin', 'input-replay.txt', 'capture.bmp'):
                (run / name).write_text('keep evidence')
        self.active = self.packages[-1]
        self.manifest = self.active / 'run-01/retention.jsonl'

    def call(self, **kwargs):
        return retention.retain(self.root, self.active, busy_probe=lambda: False, **kwargs)

    def test_dry_run_and_complete_keeps(self):
        report = self.call(keep_recent=3, pins=[self.packages[0].name])
        selected = {Path(x['path']).parts[0] for x in report['files']}
        self.assertEqual(selected, {p.name for p in self.packages[1:7]})
        self.assertTrue(all((p / 'copy_cpu0_0.c').exists() for p in self.packages))
        self.assertTrue(retention.PINS <= set(report['kept']))

    def test_apply_preserves_evidence_unknown_files_and_build_metadata(self):
        old = self.packages[0]
        build = old / 'native-build-01'; build.mkdir()
        for name in ('build.json', 'build.log', 'ivalice_dev_boot.exe', 'ivalice_dev_boot'):
            (build / name).write_text('authored')
        compiler = old / 'build-old'; compiler.mkdir()
        for name in ('CMakeCache.txt', 'generated.obj', 'compile.log', 'report.json'):
            (compiler / name).write_text('authored')
        before = {f: f.read_bytes() for p in self.packages for f in (p / 'run-01').iterdir()}
        report = self.call(apply=True, manifest=self.manifest)
        self.assertFalse((old / 'copy_cpu0_0.bin').exists())
        self.assertFalse((build / 'ivalice_dev_boot.exe').exists())
        self.assertFalse((build / 'ivalice_dev_boot').exists())
        self.assertFalse((compiler / 'generated.obj').exists())
        for f, data in before.items(): self.assertEqual(f.read_bytes(), data)
        for f in (old / 'unknown.bin', old / 'preparation.json', build / 'build.json', build / 'build.log', compiler / 'compile.log', compiler / 'report.json'):
            self.assertTrue(f.exists())
        events = [json.loads(x) for x in self.manifest.read_text().splitlines()]
        self.assertEqual(events[0]['event'], 'plan')
        self.assertEqual(events[-1]['event'], 'completed')
        self.assertEqual(sum(x['event'] == 'deleted' for x in events), len(report['files']))

    def test_locks_processes_and_leases_block(self):
        for f in (self.root / '.ivalice-active-run-42.lock', self.packages[0] / 'BUILD_IN_PROGRESS'):
            f.touch()
            with self.assertRaises(ValueError): self.call(apply=True, manifest=self.manifest)
            f.unlink()
        with self.assertRaises(ValueError):
            retention.retain(self.root, self.active, busy_probe=lambda: True)
        with retention.activity(self.root, 'run'):
            with self.assertRaises(ValueError): self.call()
        self.assertFalse(list(self.root.glob('*.lock')))

    def dead_pid(self):
        import subprocess
        child = subprocess.Popen([sys.executable, '-c', 'pass'])
        child.wait()
        return child.pid

    def test_process_liveness(self):
        import os
        self.assertTrue(retention.pid_alive(os.getpid()))
        self.assertFalse(retention.pid_alive(self.dead_pid()))
        self.assertFalse(retention.pid_alive(0))

    def test_crashed_session_with_reused_id_does_not_block_the_next_run(self):
        import os
        stale = self.root / ('.ivalice-active-run-%d.lock' % os.getpid())
        stale.write_text(str(os.getpid()))
        with retention.activity(self.root, 'run'):
            self.assertTrue(stale.exists())
            with self.assertRaises(FileExistsError):
                with retention.activity(self.root, 'run'): pass  # Same live process: still refused.
        self.assertFalse(list(self.root.glob('*.lock')))

    def test_exclusive_replaces_only_a_dead_holder(self):
        import os
        lock = self.root / retention.LOCK
        lock.write_text(str(self.dead_pid()))
        with retention.exclusive(self.root):
            self.assertEqual(lock.read_text(), str(os.getpid()))
        self.assertFalse(lock.exists())
        for holder in (str(os.getppid()), 'not-a-pid'):
            lock.write_text(holder)
            with self.assertRaises(FileExistsError):
                with retention.exclusive(self.root): pass
            self.assertEqual(lock.read_text(), holder)
            lock.unlink()
        stale_other = self.root / '.ivalice-active-run-42.lock'
        stale_other.touch()  # Another id's lease still blocks cleanup; it never blocks a new run.
        with retention.activity(self.root, 'run'): pass
        with self.assertRaises(ValueError): self.call()

    def test_missing_manifest_or_existing_manifest_deletes_nothing(self):
        with self.assertRaises(ValueError): self.call(apply=True)
        self.manifest.write_text('existing evidence')
        with self.assertRaises(FileExistsError): self.call(apply=True, manifest=self.manifest)
        self.assertTrue((self.packages[0] / 'copy_cpu0_0.c').exists())

    def test_invalid_metadata_is_rejected_before_any_deletion(self):
        (self.packages[3] / 'preparation.json').write_text(json.dumps({'extra_banks': [{'id': '../escape'}]}))
        with self.assertRaises(ValueError): self.call(apply=True, manifest=self.manifest)
        self.assertTrue((self.packages[0] / 'copy_cpu0_0.c').exists())

    def test_bounds_and_bad_pins(self):
        for kwargs in ({'keep_recent': 0}, {'pins': ['../escape']}, {'keep_recent': 101}):
            with self.assertRaises(ValueError): self.call(**kwargs)
        with self.assertRaises(ValueError): retention.plan(self.root, self.root.parent)
        with self.assertRaises(ValueError): retention.root_path(self.root.parent)

    def test_changed_candidate_stops_and_keeps_manifest(self):
        report = self.call()
        changed = self.root / report['files'][0]['path']
        changed.write_text('changed after planning')
        with patch.object(retention, 'plan', return_value=report):
            with self.assertRaisesRegex(ValueError, 'changed'):
                self.call(apply=True, manifest=self.manifest)
        self.assertTrue(changed.exists())
        self.assertTrue(self.manifest.exists())
        self.assertNotIn('completed', self.manifest.read_text())

    def test_redirected_file_refused(self):
        link = self.packages[0] / 'copy_cpu0_0.c'
        link.unlink()
        target = self.root.parent / 'outside.c'; target.write_text('do not touch')
        try: link.symlink_to(target)
        except OSError: self.skipTest('host does not allow creating symlinks')
        with self.assertRaises(ValueError): self.call(apply=True, manifest=self.manifest)
        self.assertEqual(target.read_text(), 'do not touch')

    def test_reparse_attribute_refused_without_windows_link_privilege(self):
        from types import SimpleNamespace
        target = self.packages[0] / 'copy_cpu0_0.c'
        original = Path.lstat
        def redirected(path, *args, **kwargs):
            info = original(path, *args, **kwargs)
            if path == target:
                return SimpleNamespace(st_mode=info.st_mode, st_file_attributes=0x400)
            return info
        with patch.object(Path, 'lstat', redirected):
            with self.assertRaisesRegex(ValueError, 'reparse'):
                self.call(apply=True, manifest=self.manifest)
        self.assertTrue(target.exists())

    def test_runner_boundary_lease_default_and_opt_out(self):
        import run_dev_boot as runner
        for opted_out in (False, True):
            out = self.active / ('run-03' if opted_out else 'run-02')
            def execute(args):
                self.assertTrue(list(self.root.glob('.ivalice-active-run-*.lock')))
                args.out.mkdir()
                (args.out / 'process.json').write_text('{"status":"RETURNED"}')
            def cleanup(*args, **kwargs):
                self.assertFalse(list(self.root.glob('.ivalice-active-run-*.lock')))
                self.assertTrue((out / 'process.json').exists())
                self.assertTrue(kwargs['apply'])
                self.assertIn(self.packages[0].name, kwargs['pins'])
                return {'bytes': 0}
            argv = ['run_dev_boot.py', '--exe', str(self.packages[0] / 'build-old/Debug/ivalice_dev_boot.exe'), '--out', str(out)]
            if opted_out: argv.append('--no-retention')
            with patch.object(sys, 'argv', argv), patch.object(runner, 'DEFAULT_ROOT', self.root), \
                 patch.object(runner, 'execute', side_effect=execute), patch.object(runner, 'retain', side_effect=cleanup) as clean:
                runner.main()
                self.assertEqual(clean.call_count, 0 if opted_out else 1)
            if opted_out: self.assertTrue((out / 'retention-opt-out.json').exists())

    def test_unlink_failure_leaves_attempt_manifest_and_releases_lock(self):
        target = self.root / self.call()['files'][0]['path']
        original = Path.unlink
        def fail(path, *args, **kwargs):
            if path == target: raise PermissionError('authored locked file')
            return original(path, *args, **kwargs)
        with patch.object(Path, 'unlink', fail):
            with self.assertRaises(PermissionError):
                self.call(apply=True, manifest=self.manifest)
        self.assertTrue(target.exists())
        events = [json.loads(x)['event'] for x in self.manifest.read_text().splitlines()]
        self.assertEqual(events, ['plan', 'attempt'])
        self.assertFalse((self.root / retention.LOCK).exists())

    def test_build_entry_uses_shared_exclusion(self):
        import build_private_dev_boot as builder
        argv = ['build_private_dev_boot.py', '--package', str(self.active),
                '--source', str(self.root.parent / 'authored-tools'), '--private-root', str(self.root)]
        def build(args):
            self.assertTrue(list(self.root.glob('.ivalice-active-build-*.lock')))
            with self.assertRaises(ValueError): self.call()
            return 0
        with patch.object(sys, 'argv', argv), patch.object(builder, 'build', side_effect=build):
            self.assertEqual(builder.main(), 0)
            with retention.exclusive(self.root):
                with self.assertRaises(FileExistsError): builder.main()
        self.assertFalse(list(self.root.glob('.ivalice-active-*.lock')))

    def test_global_inventory_is_batched(self):
        with patch.object(retention, 'idle', wraps=retention.idle) as inventory:
            report = self.call(apply=True, manifest=self.manifest)
        self.assertGreater(len(report['files']), 3)
        self.assertLess(inventory.call_count, len(report['files']))

    def test_preparation_entries_use_shared_exclusion(self):
        import importlib
        names = ('extend_private_dev_boot', 'add_private_wram_bank', 'add_private_boot_header',
                 'add_private_logo_reference', 'add_private_card_source', 'add_private_save_device')
        def prepare(args):
            self.assertTrue(list(self.root.glob('.ivalice-active-prepare-*.lock')))
            with self.assertRaises(ValueError): self.call()
        for name in names:
            module = importlib.import_module(name)
            argv = [name, '--package', str(self.active), '--out', str(self.packages[0] / 'authored-out')]
            if name in names[:2]: argv += ['--run', str(self.active / 'run-01'), '--source', str(self.root)]
            elif name != 'add_private_save_device': argv += ['--rom', str(self.root / 'not-a-real-rom')]
            with self.subTest(name=name), patch.object(sys, 'argv', argv), \
                 patch.object(module, 'DEFAULT_ROOT', self.root), patch.object(module, 'prepare', side_effect=prepare) as work:
                module.main()
                self.assertEqual(work.call_count, 1)
                with retention.exclusive(self.root):
                    with self.assertRaises(FileExistsError): module.main()
                self.assertEqual(work.call_count, 1)

    def test_runner_does_not_resolve_away_configured_root_redirect(self):
        import run_dev_boot as runner
        from types import SimpleNamespace
        configured = SimpleNamespace(absolute=lambda: self.root,
                                     resolve=lambda: self.root.parent / 'redirected/DevBoot')
        argv = ['run_dev_boot.py', '--exe', str(self.active / 'authored.exe'),
                '--out', str(self.active / 'run-02')]
        with patch.object(sys, 'argv', argv), patch.object(runner, 'DEFAULT_ROOT', configured), \
             patch.object(retention, 'root_path', side_effect=ValueError('reparse root')), \
             patch.object(runner, 'execute') as execute:
            with self.assertRaisesRegex(ValueError, 'reparse'): runner.main()
            execute.assert_not_called()

    def test_compacted_metadata_skips_absent_candidate_path_checks(self):
        before = self.call()
        package = self.packages[0]
        meta = json.loads((package / 'preparation.json').read_text())
        absent = {package / ('copy_cpu0_%d.bin' % n) for n in range(1, 501)}
        meta['extra_banks'] += [{'id': 'copy_cpu0_%d' % n} for n in range(1, 501)]
        (package / 'preparation.json').write_text(json.dumps(meta))
        with patch.object(retention, 'checked', wraps=retention.checked) as check:
            after = self.call()
        self.assertEqual(before, after)
        self.assertFalse(absent.intersection(Path(c.args[0]) for c in check.call_args_list))

    def test_build_reuse_setting_is_child_only_and_windows_only(self):
        import build_private_dev_boot as builder
        with patch.dict(builder.os.environ, {'AUTHORED_KEEP': 'yes', 'MSBUILDDISABLENODEREUSE': '0'}):
            with patch.object(builder.os, 'name', 'nt'):
                child = builder.build_environment()
                self.assertEqual(child['MSBUILDDISABLENODEREUSE'], '1')
                self.assertEqual(child['AUTHORED_KEEP'], 'yes')
            self.assertEqual(builder.os.environ['MSBUILDDISABLENODEREUSE'], '0')
            with patch.object(builder.os, 'name', 'posix'):
                self.assertEqual(builder.build_environment()['MSBUILDDISABLENODEREUSE'], '0')

    def test_supervisor_rejects_outside_finite_timeout_without_execution(self):
        import run_dev_boot as runner
        for value in ('0', '10800.01', '10801', 'nan', 'inf'):
            argv = ['run_dev_boot.py', '--exe', 'authored.exe', '--out', 'authored-out', '--seconds', value]
            with patch.object(sys, 'argv', argv), patch.object(runner, 'execute') as execute:
                with self.assertRaisesRegex(ValueError, 'timeout'): runner.main()
                execute.assert_not_called()

    def test_supervisor_forwards_finite_timeout_and_reports_expiry(self):
        import run_dev_boot as runner
        for label, options, seconds in (('default', [], 10), ('previous', ['--seconds', '960'], 960),
                                        ('long', ['--seconds', '1860'], 1860),
                                        ('overnight', ['--seconds', '10800'], 10800)):
            out = self.root / label
            argv = ['run_dev_boot.py', '--exe', 'authored.exe', '--out', str(out), *options]
            error = runner.subprocess.TimeoutExpired('authored.exe', seconds)
            with patch.object(sys, 'argv', argv), patch.object(runner.subprocess, 'run', side_effect=error) as run:
                runner.main()
            self.assertEqual(run.call_args.kwargs['timeout'], seconds)
            report = json.loads((out / 'process.json').read_text())
            self.assertEqual(report['timeout_seconds'], seconds)
            self.assertEqual(report['status'], 'TIMEOUT_KILLED')

    def test_process_probe_failure_deletes_nothing(self):
        def fail(): raise OSError('inventory unavailable')
        with self.assertRaises(OSError): retention.retain(self.root, self.active, busy_probe=fail)
        self.assertTrue((self.packages[0] / 'copy_cpu0_0.c').exists())


if __name__ == '__main__':
    unittest.main()
