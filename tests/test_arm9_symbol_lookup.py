"""Exercise the private symbol-map CLI with authored records."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

TOOLS = Path(__file__).resolve().parents[1] / 'tools'
EXAMPLE = Path(__file__).resolve().parent / 'fixtures' / 'arm9-symbol-lookup.json'


class SymbolLookupTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.path = Path(directory.name) / 'symbols.json'
        self.record, = json.loads(EXAMPLE.read_bytes())

    def run_lookup(self, records, *query):
        self.path.write_text(json.dumps(records), encoding='utf-8')
        return subprocess.run([sys.executable, '-B', str(TOOLS / 'lookup_arm9_symbol.py'), str(self.path), *query],
                              capture_output=True, text=True)

    def test_alias_and_trace_pc_recover_the_same_review(self):
        for query, offset in [(('--name', 'fixture_return_one'), 0), (('--pc', '0x8004'), 4)]:
            with self.subTest(query=query):
                result = self.run_lookup([self.record], *query)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(json.loads(result.stdout), {
                    'runtime_pc': f'0x{0x8000 + offset:08x}', 'location': f'fixture_entry+0x{offset:x}',
                    'record': self.record})
        del self.record['aliases']
        result = self.run_lookup([self.record], '--name', 'fixture_entry')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(json.loads(result.stdout)['record'], self.record)

    def overlay(self, **fields):
        record = dict(self.record, schema_version=2, module='arm9_overlay', overlay_id=4,
                      overlay_runtime_start=0x7f00, overlay_size=0x108, overlay_sha256='ab' * 32)
        record.update(fields)
        return record

    def test_stop_uses_overlay_evidence_only_for_the_stopped_instruction(self):
        run = self.path.parent/'run-20'
        run.mkdir()
        (run/'process.json').write_text(json.dumps(dict(status='RETURNED',exit=86)))
        (run/'stderr.log').write_text(
            'native copy mapping unresolved available=8\nnative copy prefix hashes=1,2,3\n'
            'DEV_BOOT_STOP reason=missing native code cpu=0 pc=00008000 mode=ARM instructions=42\n'
            '  recent cpu=1 pc=00008000 mode=ARM\n  recent cpu=0 pc=00008000 mode=Thumb\n'
            '  recent cpu=0 pc=00008000 mode=ARM\n  recent cpu=0 pc=00006004 mode=ARM\n')
        resident = dict(self.record,runtime_address=0x6000)
        overlay = self.overlay(aliases=['fixture_overlay'])
        other = dict(overlay,overlay_sha256='de'*32,aliases=['different_copy'])
        records = [resident,overlay,other]
        prefix = dict(pc=0x8000,thumb=0,size=8,hashes=[1,2,3])
        evidence = dict(schema='ivalice-owned-rom-overlay-frontier-v1',cpu=0,origin_run=str(run),
                        matched_window_unique=True,overlay_sha256=overlay['overlay_sha256'],
                        overlay_id=4,runtime_start=0x7f00,size=0x108,frontier_prefix=prefix,
                        matched_window_runtime_start=0x8000,matched_window_size=8,matched_prefix_hashes=[1,2,3])
        saved = self.path.parent/'frontier.json'
        saved.write_text(json.dumps(evidence))
        def check(*args):
            result = self.run_lookup(records,'--run',str(run),*args)
            self.assertEqual(result.returncode,0,result.stderr)
            return json.loads(result.stdout)
        self.assertTrue(check()['stop']['requires_overlay_identity'])
        report = check('--overlay-evidence',str(saved))
        self.assertEqual(report['stop']['symbol'],'fixture_overlay')
        self.assertEqual(len(report['recent']),4)
        self.assertNotIn('symbol',report['recent'][0])
        self.assertNotIn('symbol',report['recent'][1])
        self.assertTrue(report['recent'][2]['requires_overlay_identity'])
        self.assertEqual((report['recent'][3]['symbol'],report['recent'][3]['offset']),('fixture_return_one',4))
        for change in (dict(origin_run=str(self.path.parent)),dict(matched_window_unique=False),
                       dict(frontier_prefix=dict(prefix,pc=0x8004)),dict(overlay_id=7)):
            with self.subTest(change=change):
                saved.write_text(json.dumps(dict(evidence,**change)))
                result = self.run_lookup(records,'--run',str(run),'--overlay-evidence',str(saved))
                self.assertNotEqual(result.returncode,0)
                self.assertFalse(result.stdout)
        (run/'process.json').write_text(json.dumps(dict(status='RETURNED',exit=0)))
        self.assertNotEqual(self.run_lookup(records,'--run',str(run)).returncode,0)

    def test_reused_address_and_revised_payload_require_exact_identity(self):
        one = self.overlay(name='fixture_clerk_entry')
        revision = self.overlay(name='fixture_clerk_revision', overlay_sha256='cd' * 32)
        another = self.overlay(name='fixture_shop_entry', overlay_id=11, overlay_sha256='ef' * 32)
        records = [one, revision, another, self.record]
        for record in (one, revision, another):
            result = self.run_lookup(records, '--pc', '0x8004', '--overlay-sha256', record['overlay_sha256'].upper())
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(json.loads(result.stdout)['location'], record['name']+'+0x4')
        for query, error in [
            (('--pc', '0x8000'), 'requires --overlay-sha256'),
            (('--pc', '0x8000', '--overlay-sha256', 'ab' * 4), 'full 64-digit'),
            (('--pc', '0x8000', '--overlay-sha256', 'z' * 64), 'full 64-digit'),
            (('--pc', '0x8000', '--overlay-sha256', '00' * 32), 'no matching symbol'),
            (('--pc', '0x8008', '--overlay-sha256', one['overlay_sha256']), 'no matching symbol'),
            (('--name', 'fixture_return_one'), 'ambiguous lookup'),
        ]:
            with self.subTest(query=query):
                result = self.run_lookup(records, *query)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(error, result.stderr)
                self.assertFalse(result.stdout)
        for query in (('--name', one['name']), ('--name', 'fixture_return_one', '--overlay-sha256', one['overlay_sha256'])):
            result = self.run_lookup(records, *query)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(json.loads(result.stdout)['record'], one)

    def test_invalid_overlay_extent_or_fingerprint_is_rejected(self):
        for fields in ({'overlay_size': 0x104}, {'overlay_runtime_start': 0x8004},
                       {'overlay_size': 2**32}, {'overlay_id': True}, {'overlay_sha256': 'abcd'},
                       {'sha256': '0'}, {'overlay_size': None}):
            with self.subTest(fields=fields):
                result = self.run_lookup([self.overlay(**fields)], '--name', 'fixture_entry')
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('invalid overlay identity or symbol extent', result.stderr)

        result = self.run_lookup([self.overlay(), self.overlay(overlay_size=0x200)], '--name', 'fixture_entry')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('inconsistent payload size', result.stderr)

    def test_shared_layout_by_name_or_offset_preserves_overlay_identity(self):
        use = self.overlay(name='fixture_consumer')
        del use['object_layout_definition']
        records = [self.record, use]
        for value in ('dispatch_target', '0x4', '4'):
            result = self.run_lookup(records, '--pc', '0x8004', '--overlay-sha256', use['overlay_sha256'], '--field', value)
            self.assertEqual(result.returncode, 0, result.stderr)
            data = json.loads(result.stdout)
            self.assertEqual(data['field'], self.record['object_layout_definition']['fields'][0])
            self.assertEqual(data['location'], 'fixture_consumer+0x4')
            self.assertEqual(data['object_size_bytes'], 12)
        result = self.run_lookup(records, '--pc', '0x8004', '--field', '4')
        self.assertIn('requires --overlay-sha256', result.stderr)
        missing = self.run_lookup(records, '--name', use['name'], '--field', '5')
        self.assertIn('no reviewed field', missing.stderr)

    def test_invalid_layout_and_legacy_field_queries(self):
        layout = self.record['object_layout_definition']
        field = layout['fields'][0]
        for fields in ([dict(field, width_bytes=0)], [dict(field, offset=True)],
                       [dict(field, offset=10)], [field, field]):
            bad = dict(self.record, object_layout_definition=dict(layout, fields=fields))
            result = self.run_lookup([bad], '--name', self.record['name'], '--field', '4')
            self.assertIn('invalid or duplicate', result.stderr)
        other = dict(self.record, name='another_definition', aliases=[])
        result = self.run_lookup([self.record, other], '--name', self.record['name'], '--field', '4')
        self.assertIn('missing or ambiguous', result.stderr)
        del self.record['object_layout']
        result = self.run_lookup([self.record], '--name', self.record['name'], '--field', '4')
        self.assertIn('no reviewed object layout', result.stderr)

    def test_misses_and_conflicts_do_not_select_an_entry(self):
        other = dict(self.record, name='second_entry')
        cases = [
            ([self.record], ('--pc', '0x1000'), 'no matching symbol'),
            ([self.record], ('--pc', '0x8008'), 'no matching symbol'),
            ([self.record], ('--pc', '0x8001'), 'word-aligned'),
            ([self.record], ('--name', 'fixture_return'), 'no matching symbol'),
            ([self.record, other], ('--pc', '0x8000'), 'ambiguous'),
            ([self.record, other], ('--name', 'fixture_return_one'), 'ambiguous'),
            ([dict(self.record, aliases='fixture_return_one')], ('--name', 'return_one'), 'invalid name or aliases'),
            ([dict(self.record, schema_version=True)], ('--pc', '0x8000'), 'version 1'),
            ([dict(self.record, schema_version=1.0)], ('--pc', '0x8000'), 'version 1'),
            ([dict(self.record, name='')], ('--pc', '0x8000'), 'invalid name or aliases'),
            ([dict(self.record, aliases=[''])], ('--pc', '0x8000'), 'invalid name or aliases'),
            ([dict(self.record, name='9invalid')], ('--pc', '0x8000'), 'invalid name or aliases'),
            ([dict(self.record, aliases=['two words'])], ('--pc', '0x8000'), 'invalid name or aliases'),
        ]
        for records, query, error in cases:
            with self.subTest(query=query, error=error):
                result = self.run_lookup(records, *query)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(result.stdout, '')
                self.assertIn(error, result.stderr)


if __name__ == '__main__':
    unittest.main()
