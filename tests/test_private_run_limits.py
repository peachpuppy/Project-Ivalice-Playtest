"""Authored private-package fixtures for preparation of host run limits."""
from contextlib import contextmanager
import hashlib
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import prepare_private_run_limits as limits

SOURCE = (b'#include "extra_banks.inc"\r\nstatic DevBootProfile p;\r\nint main(void){\r\n'
          b' /* p.wall_seconds=777; */ p.wall_seconds=180; p.instruction_limit=800000000;\r\n'
          b' /* p.ipc.event_limit=1; */ p.ipc.event_limit=5000000; puts("p.ipc.event_limit=777;");\r\n'
          b' puts("p.instruction_limit=123;");private_bind_banks(&p);private_release_banks();}\r\n')


class RunLimitsTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.parent = self.root/'original'
        self.parent.mkdir()
        self.out = self.root/'next'
        self.args = SimpleNamespace(package=self.parent, out=self.out, instruction_limit=2_000_000_000, wall_seconds=360, ipc_event_limit=None)
        self.meta = dict(status='RESIDENT_REGION_GENERATED_NOT_RUN', images=[dict(cpu=i, bytes=4) for i in range(2)],
                         extra_banks=[dict(id='copy_cpu0_0', cpu=0, evidence='authored-source')],
                         ROM_sha256='authored reference', boot_header=True, card_source={'evidence':'parent card'},
                         logo_reference=True, resident_region={'generated':4})
        self.manifest = json.dumps(self.meta).encode()
        (self.parent/'preparation.json').write_bytes(self.manifest)
        for name in limits.parent_files(self.meta) + ['profile.cmake', 'extra_banks.inc']:
            data = b'\x0a\x0d\x00\xff' if name in ('image0.bin', 'image1.bin') else b'authored '+name.encode()+b'\r\n'
            (self.parent/name).write_bytes(SOURCE if name == 'private_main.c' else data)
        root_patch = patch.object(limits, 'DEFAULT_ROOT', self.root)
        root_patch.start()
        self.addCleanup(root_patch.stop)

    def test_fresh_copy_preserves_all_except_two_numeric_tokens_and_manifest(self):
        original = {p.name:p.read_bytes() for p in self.parent.iterdir()}
        with patch.object(limits.shutil, 'copyfile', wraps=limits.shutil.copyfile) as copies:
            limits.prepare(self.args)
        self.assertCountEqual([c.args[0].name for c in copies.call_args_list], set(original)-{'private_main.c','preparation.json'})
        self.assertEqual(original, {p.name:p.read_bytes() for p in self.parent.iterdir()})
        self.assertEqual(set(original), {p.name for p in self.out.iterdir()})
        for name in set(original)-{'private_main.c','preparation.json'}:
            self.assertEqual(original[name], (self.out/name).read_bytes())
        expected = SOURCE.replace(b'=180;', b'=360;').replace(b'=800000000;', b'=2000000000;')
        self.assertEqual((self.out/'private_main.c').read_bytes(), expected)
        meta = json.loads((self.out/'preparation.json').read_bytes())
        self.assertEqual(meta.pop('status'), 'RUN_LIMITS_PREPARED_NOT_RUN')
        self.assertEqual(meta.pop('run_limits'), dict(parent=str(self.parent),
                         parent_preparation_sha256=hashlib.sha256(self.manifest).hexdigest(),
                         prior=dict(instruction_limit=800000000, wall_seconds=180),
                         new=dict(instruction_limit=2000000000, wall_seconds=360)))
        self.assertEqual(meta, {k:v for k,v in self.meta.items() if k!='status'})

    def test_bounds_and_no_change(self):
        for entries, seconds in ((0,1), (64000000001,1), (1,0), (1,7201), (800000000,180)):
            self.args.instruction_limit, self.args.wall_seconds = entries, seconds
            with self.subTest(entries=entries, seconds=seconds), self.assertRaises(ValueError):
                limits.prepare(self.args)
            self.assertFalse(self.out.exists())
        for entries, seconds in ((1,1), (8000000000,900), (8000000000,1800), (64000000000,7200), (800000000,361)):
            changed, _ = limits.change_limits(SOURCE, dict(instruction_limit=entries, wall_seconds=seconds))
            self.assertIn(f'p.instruction_limit={entries};'.encode(), changed)
            self.assertIn(f'p.wall_seconds={seconds};'.encode(), changed)

    def test_ipc_only_edits_exact_nested_assignment_and_records_limits(self):
        self.args.instruction_limit=800000000;self.args.wall_seconds=180;self.args.ipc_event_limit=12000000
        limits.prepare(self.args)
        expected=SOURCE.replace(b'p.ipc.event_limit=5000000;',b'p.ipc.event_limit=12000000;')
        self.assertEqual((self.out/'private_main.c').read_bytes(),expected)
        self.assertEqual((self.parent/'private_main.c').read_bytes(),SOURCE)
        record=json.loads((self.out/'preparation.json').read_text())['run_limits']
        self.assertEqual(record['prior']['ipc_event_limit'],5000000)
        self.assertEqual(record['new']['ipc_event_limit'],12000000)

    def test_migrates_legacy_report_print_when_widening(self):
        legacy=br'printf("DEV_STARTUP_RETURN instructions=%u\n",report.instructions)'
        self.args.instruction_limit=8_000_000_000
        (self.parent/'private_main.c').write_bytes(SOURCE+legacy+b';\r\n')
        limits.prepare(self.args)
        main=(self.out/'private_main.c').read_bytes()
        self.assertIn(b'p.instruction_limit=8000000000;', main)
        self.assertIn(legacy.replace(b'%u', b'%llu'), main)

    def test_optional_ipc_bounds_and_field_checks(self):
        target=b'p.ipc.event_limit=5000000;'
        values=dict(instruction_limit=4000000000,wall_seconds=900,ipc_event_limit=12000000)
        for changed in (b'',b'p.ipc.event_limit=0;',b'p.ipc.event_limit=5000000u;',b'p.ipc.event_limit=5*1000000;',
                        target+b'p.ipc.event_limit+=2;',target+target):
            with self.subTest(changed=changed),self.assertRaises(ValueError):limits.change_limits(SOURCE.replace(target,changed),values)
        spaced=SOURCE.replace(target,b'p . ipc . event_limit = 5000000 ;')
        self.assertIn(b'p . ipc . event_limit = 12000000 ;',limits.change_limits(spaced,values)[0])
        maximum=dict(values,ipc_event_limit=100000000)
        self.assertIn(b'p.ipc.event_limit=100000000;', limits.change_limits(SOURCE,maximum)[0])
        for invalid in (0,100000001,True):
            with self.subTest(value=invalid),self.assertRaises(ValueError):limits.change_limits(SOURCE,dict(values,ipc_event_limit=invalid))
        with self.assertRaisesRegex(ValueError,'unchanged'):
            limits.change_limits(SOURCE,dict(instruction_limit=800000000,wall_seconds=180,ipc_event_limit=5000000))

    def test_missing_malformed_or_ambiguous_host_fields(self):
        for original, replacement in ((b'p.wall_seconds=180;', b'/* p.wall_seconds=180; */'),
                                     (b'p.wall_seconds=180;', b'p.wall_seconds=180;p.wall_seconds+=1;'),
                                     (b'p.wall_seconds=180;', b'p.wall_seconds=180;p.wall_seconds=181;'),
                                     (b'p.wall_seconds=180;', b'p.wall_seconds=180+1;'),
                                     (b'p.instruction_limit=800000000;', b'p.instruction_limit=0;'),
                                     (b'private_bind_banks(&p);', b'/* private_bind_banks(&p); */')):
            with self.subTest(replacement=replacement):
                (self.parent/'private_main.c').write_bytes(SOURCE.replace(original,replacement))
                with self.assertRaises(ValueError):
                    limits.prepare(self.args)
                self.assertFalse(self.out.exists())

    def test_reject_output_alias_unexpected_paths_and_missing_input(self):
        for target in (self.parent, self.parent/'child', self.root/'alias'/'..'/'child', self.root.parent/'outside'):
            self.args.out = target
            with self.subTest(target=target), self.assertRaises(ValueError):
                limits.prepare(self.args)
        self.args.out = self.out
        (self.parent/'copy_cpu0_0.h').unlink()
        with self.assertRaisesRegex(ValueError, 'missing'):
            limits.prepare(self.args)
        self.assertFalse(self.out.exists())

    def test_cli_defaults_and_preparation_activity(self):
        active = []
        @contextmanager
        def lease(root, name):
            active.append((root, name))
            yield
            active.clear()
        def verify(args):
            self.assertEqual(active, [(self.root, 'prepare')])
            self.assertEqual(vars(args), vars(self.args))
        argv = ['run-limits', '--package', str(self.parent), '--out', str(self.out)]
        with patch.object(sys,'argv',argv), patch.object(limits,'activity',lease), patch.object(limits,'prepare', side_effect=verify) as call:
            limits.main()
        call.assert_called_once()
        self.assertEqual(active, [])


if __name__ == '__main__':
    unittest.main()
