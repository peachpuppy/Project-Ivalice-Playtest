"""Temporary, authored preparations for the read-only multi-overlay planner."""
import contextlib
import hashlib
import io
import json
from pathlib import Path
import tempfile
import unittest

import test_arm9_move_switch_roots as fixture
import arm9_move_switch_inventory as planner


class Inventory(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name).resolve()
        self.parent = self.root/'prepared'
        self.parent.mkdir()
        self.raw = fixture.payload()
        self.source, self.dispatch = fixture.read_fixture(fixture.HERE)
        (self.parent/'image0.bin').write_bytes(self.raw)
        self.meta = dict(images=[dict(cpu=0, load=fixture.BASE, bytes=len(self.raw))], extra_banks=[])
        self.write('authored_cpu0', self.raw, source=self.source, dispatch=self.dispatch)

    def write(self, name, raw, *, source, dispatch, first=fixture.BASE):
        config = (f'[program]\nid="{name}"\ncpu="arm9"\nload_address={fixture.BASE}\n'
                  f'size={len(raw)}\nentry_pc={first}\n[identity]\nsha1="{hashlib.sha1(raw).hexdigest()}"\n'
                  f'[[entry_point]]\naddr={first}\nmode="arm"\nname="static_root_0"\n')
        cfg = 'cpu0.toml' if name == 'authored_cpu0' else name+'.toml'
        (self.parent/cfg).write_text(config)
        (self.parent/(name+'_dispatch.c')).write_text(dispatch.replace(fixture.NAME, name))
        if source is not None:
            (self.parent/(name+'.c')).write_text(source.replace(fixture.NAME, name))
        if name != 'authored_cpu0':
            (self.parent/(name+'.bin')).write_bytes(raw)

    def add(self, n, *, version=0, case=None):
        name = f'copy_cpu0_{n}'
        raw = self.raw[:-1] + bytes([self.raw[-1] ^ version])
        row = fixture.bank(raw, 4)
        row.update(id=name, overlay_id=version+5)
        if case is None:
            self.write(name, raw, source=self.source, dispatch=self.dispatch)
            ident = {k: row[k] for k in planner.original.IDENTITY}
            proof = dict(schema='ivalice-static-overlay-loader-roots-v2',
                         roots=[dict(ident, address=fixture.BASE, mode='arm')],
                         resident_sha256=hashlib.sha256(self.raw).hexdigest())
            report = self.parent/(name+'-report.json')
            report.write_text(json.dumps(proof))
            row['evidence'] = str(report)
        else:
            row.update(entry_count=1, root_evidence_kind=None)
            offset = case-fixture.BASE
            values = ','.join(f'0x{x:02X}u' for x in raw[offset:offset+4])
            dispatch = (f'static const uint8_t g_validation_bytes[] = {{{values}}};\n'
                        f'static const NdsStaticValidation g_validation_one = {{0x{case:08X}u, 4u, g_validation_bytes, 0, 0u}};\n'
                        f'const NdsDispatchEntry g_dispatch_{name}[] = {{\n'
                        f'    {{0x{case:08X}u, 0u, case_fn, &g_validation_one}},\n}};\n'
                        f'const unsigned g_dispatch_{name}_len = 1u;\n')
            self.write(name, raw, dispatch=dispatch, source=None, first=case)
        self.meta['extra_banks'].append(row)
        return row

    def run_plan(self, **kwargs):
        (self.parent/'preparation.json').write_text(json.dumps(self.meta))
        return planner.inspect(self.parent, private_root=self.root, **kwargs)

    def test_exact_identity_dedup_and_typed_registration_union(self):
        self.add(1)
        self.add(2)
        self.add(3, case=fixture.BASE+16)
        self.add(4, version=1)
        result = self.run_plan()
        first, other = result['groups']
        self.assertEqual(len(first['sites']), 1)
        self.assertEqual([s['bank'] for s in first['sites'][0]['sources']], ['copy_cpu0_1', 'copy_cpu0_2'])
        self.assertEqual(first['known_case_heads'], [dict(address=fixture.BASE+16, mode='arm')])
        self.assertEqual(len(first['novel_case_heads']), 13)
        self.assertEqual(len(other['novel_case_heads']), 14)
        self.assertEqual(result['identities_with_verified_novel_cases'], 2)
        self.assertEqual(result['verified_novel_case_count'], 27)
        omitted = self.run_plan(exclude_identity_of='copy_cpu0_3')
        self.assertEqual(omitted['groups'], [other])

    def test_compacted_registration_or_bad_origin_defers_only_affected_version(self):
        self.add(1)
        bad = self.add(2, version=1)
        small = self.add(3, case=fixture.BASE+16)
        (self.parent/(small['id']+'.bin')).unlink()
        result = self.run_plan()
        first, other = result['groups']
        self.assertIsNone(first['novel_case_heads'])
        self.assertEqual(first['deferred'][0]['bank'], small['id'])
        self.assertEqual(len(other['novel_case_heads']), 14)
        path = Path(bad['evidence'])
        proof = json.loads(path.read_text())
        proof['resident_sha256'] = '0'*64
        path.write_text(json.dumps(proof))
        result = self.run_plan()
        self.assertEqual(result['deferred_identity_count'], 2)
        self.assertTrue(all(g['novel_case_heads'] is None for g in result['groups']))

    def test_unrooted_only_and_legacy_metadata(self):
        self.add(1)
        self.add(2, version=1, case=fixture.BASE+16)
        self.meta['extra_banks'].append(dict(id='copy_cpu0_3', cpu=0, source_kind='owned_rom_overlay'))
        result = self.run_plan()
        self.assertEqual(len(result['groups']), 1)
        self.assertIsNone(result['groups'][0]['novel_case_heads'])
        self.assertEqual({s['bank'] for s in result['skipped']}, {'copy_cpu0_2', 'copy_cpu0_3'})

    def test_parent_ancestry_is_preserved_for_recursive_proofs(self):
        self.add(1)
        with self.assertRaisesRegex(ValueError,'cycle/depth'):
            self.run_plan(_ancestors=(self.parent,))

    def test_cli_read_only_and_case_bound(self):
        self.add(1)
        self.run_plan()
        def snapshot():
            return {p: p.read_bytes() for p in self.parent.iterdir() if p.is_file()}
        frozen = snapshot()
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            planner.main(['--package', str(self.parent), '--private-root', str(self.root), '--max-cases', '13'])
        self.assertEqual(json.loads(output.getvalue())['groups'][0]['novel_case_heads'], [])
        self.assertEqual(frozen, snapshot())
        with self.assertRaises(ValueError):
            self.run_plan(exclude_identity_of='missing')


if __name__ == '__main__':
    unittest.main()
