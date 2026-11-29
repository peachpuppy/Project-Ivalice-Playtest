"""Authored signed tables, typed version unions, loader proof and retained replay."""
import hashlib
import json
import os
from pathlib import Path
import struct
import tempfile
from types import SimpleNamespace
import unittest

import test_arm9_inline_switch_inventory as rows
import test_arm9_move_switch_inventory as prepared
import test_observed_signed_switch as fixture
import prepare_private_inline_switch_batch as batch
import static_signed_switch as signed


class StaticSigned(unittest.TestCase):
    def setUp(self):
        self.f = prepared.Inventory()
        self.f.setUp()
        self.addCleanup(self.f.doCleanups)
        f = self.f
        f.raw = fixture.payload()
        f.source, f.dispatch = fixture.fixture.read_fixture(fixture.HERE)
        (f.parent/'image0.bin').write_bytes(f.raw)
        f.meta['images'][0]['bytes'] = len(f.raw)
        self.bank = f.add(0)
        self.bank['entry_count'] = len(batch.inventory._dispatch(fixture.NAME, f.dispatch, f.raw, fixture.BASE))

    def plan(self):
        f = self.f
        (f.parent/'preparation.json').write_text(json.dumps(f.meta))
        return batch.plan(f.parent, f.meta, f.root, case_pattern='signed_two_bound')

    def test_static_only_typed_novelty_and_exact_version(self):
        f = self.f
        f.add(1, case=fixture.BASE+20)
        f.add(2, version=1, case=fixture.BASE+24)
        first = self.plan()
        self.assertEqual(self.plan(), first)
        result, (group,), _ = first
        self.assertTrue(result['novelty_complete'])
        self.assertEqual(group['registration_banks'], ['copy_cpu0_0','copy_cpu0_1'])
        self.assertEqual(group['novel_case_roots'], [dict(address=fixture.BASE+i, mode='arm') for i in (24,28,32)])
        self.assertEqual(group['proof_kind'], signed.PROOF_KIND)
        self.assertNotEqual(group['proof_kind'], fixture.proof.signed.PROOF_KIND)
        self.assertEqual(group['execution'], 'UNOBSERVED')
        self.assertEqual(group['source_proofs'][0]['root_kind'], 'static_loader_direct_entry')
        self.assertEqual(len(group['sites'][0]['branch_targets']), 4)
        reg = f.meta['extra_banks'][1]
        del reg['overlay_table_index']
        result, groups, _ = self.plan()
        self.assertEqual(groups, [])
        self.assertFalse(result['novelty_complete'])

    def test_positive_loader_origin_and_emitted_effect_required(self):
        f = self.f
        source = f.parent/(self.bank['id']+'.c')
        original = source.read_text()
        source.write_text(original.replace('arm_cond_passes_i(0xau)', 'arm_cond_passes_i(0x2u)'))
        self.assertEqual(self.plan()[1], [])
        source.write_text(original)
        self.bank['root_evidence_kind'] = None
        self.assertEqual(self.plan()[1], [])
        self.bank['root_evidence_kind'] = 'static_loader_direct_entry'
        report = Path(self.bank['evidence'])
        obj = json.loads(report.read_text())
        obj['roots'] = []
        report.write_text(json.dumps(obj))
        result, groups, _ = self.plan()
        self.assertFalse(result['novelty_complete'])
        self.assertEqual(groups, [])

    def test_replay_positive_and_changed_static_receipt(self):
        f = self.f
        _, (proof,), fingerprint = self.plan()
        child = f.root/'child'
        child.mkdir()
        ident = {k:self.bank[k] for k in batch.inventory.IDENTITY}
        name = 'copy_cpu0_1'
        bank = dict(self.bank, id=name, root_evidence_kind='inline_switch_case_cfg_entry',
                    entry_count=proof['novel_case_count'])
        seeds = {(r['address'],r['mode']) for r in proof['novel_case_roots']}
        rows.InventoryTests.write(SimpleNamespace(package=child), name, f.raw, fixture.BASE, seeds, '')
        context = batch.inventory._context(child,name,f.raw,fixture.BASE,len(seeds))
        entry = dict(id=name, identity=ident, case_seed_proof=proof, typed_seeds=proof['novel_case_roots'],
                     added_dispatch_entries=len(seeds))
        report = dict(schema='ivalice-inline-switch-batch-v1', case_pattern='signed_two_bound', parent=str(f.parent),
                      plan_sha256=fingerprint, groups=[entry],
                      parent_preparation_sha256=hashlib.sha256((f.parent/'preparation.json').read_bytes()).hexdigest())
        def replay():
            batch.inventory._root_proof(context,bank,report,child,f.root,f.raw,f.meta)
        replay()
        proof['execution'] = 'OBSERVED'
        with self.assertRaisesRegex(ValueError,'case proof differs'):
            replay()
        proof['execution'] = 'UNOBSERVED'
        proof['sites'][0]['maximum_index'] += 1
        with self.assertRaisesRegex(ValueError,'case proof differs'):
            replay()


def zero_move_payload():
    # CMP r2,#3; MOV r6,#0; BGT upper; CMP r2,#0; ADDGE pc,pc,r2,LSL #2.
    # The intervening MOV preserves both the index and the comparison flags.
    words = [0xe3520003, 0xe3a06000, 0xca000006, 0xe3520000, 0xa08ff102,
             0xea000004, 0xea000002, 0xea000002, 0xea000000, 0xea000000,
             0xe12fff1e, 0xe12fff1e]
    return struct.pack('<12I', *words)


class StaticSignedZeroMove(unittest.TestCase):
    here = Path(__file__).parent / 'fixtures' / 'arm9-signed-switch-mov-zero-v1'

    def test_raw_guards_and_intervening_effect(self):
        raw = zero_move_payload()
        base = fixture.BASE
        table = signed.signed.decode(raw, base, base, interposed='mov_zero')
        self.assertEqual((table['move_register'], table['index_register']), (6, 2))
        self.assertEqual(table['cases'], [base+i for i in (24, 28, 32, 36)])
        self.assertEqual(table['branch_targets'], [base+i for i in (40, 44, 40, 44)])
        self.assertEqual((table['upper_target'], table['negative_target']), (base+40, base+44))
        self.assertIsNone(signed.signed.decode(raw, base, base))
        for offset, word in ((4, 0xe3b06000), (4, 0xe3a02000), (4, 0xe3a0f000),
                             (4, 0xe3a06001), (8, 0x8a000006), (8, 0xca000005),
                             (12, 0xe3530000), (16, 0xa08ff103), (24, 0xe1a00000)):
            with self.subTest(offset=offset, word=word):
                changed = bytearray(raw)
                struct.pack_into('<I', changed, offset, word)
                self.assertIsNone(signed.signed.decode(changed, base, base, interposed='mov_zero'))

    def test_planner_emission_and_exact_overlay_membership(self):
        f = prepared.Inventory()
        f.setUp()
        self.addCleanup(f.doCleanups)
        f.raw = zero_move_payload()
        f.source, f.dispatch = fixture.fixture.read_fixture(self.here)
        (f.parent/'image0.bin').write_bytes(f.raw)
        f.meta['images'][0]['bytes'] = len(f.raw)
        bank = f.add(0)
        bank['entry_count'] = len(batch.inventory._dispatch(fixture.NAME, f.dispatch, f.raw, fixture.BASE))
        f.add(1, case=fixture.BASE+24)
        f.add(2, version=1, case=fixture.BASE+28)
        (f.parent/'preparation.json').write_text(json.dumps(f.meta))
        def groups(pattern):
            return batch.plan(f.parent, f.meta, f.root, case_pattern=pattern)[1]
        self.assertEqual(groups('signed_two_bound'), [])
        group, = groups('signed_two_bound_mov_zero')
        self.assertEqual(group['proof_kind'], signed.ZERO_MOVE_PROOF_KIND)
        self.assertEqual(group['execution'], 'UNOBSERVED')
        self.assertEqual(group['novel_case_roots'], [dict(address=fixture.BASE+i, mode='arm') for i in (28,32,36)])
        source = f.parent/(bank['id']+'.c')
        original = source.read_text()
        self.assertIn('g_cpu.R[6] = _r_', original)
        source.write_text(original.replace('g_cpu.R[6] = _r_', 'g_cpu.R[2] = _r_'))
        self.assertEqual(groups('signed_two_bound_mov_zero'), [])

    @unittest.skipUnless(os.environ.get('IVALICE_MOVE_SWITCH_TRANSLATOR'), 'explicit pinned translator required')
    def test_pinned_emission_reproduced(self):
        with tempfile.TemporaryDirectory() as tmp:
            output = fixture.fixture.translate(Path(os.environ['IVALICE_MOVE_SWITCH_TRANSLATOR']),
                                                Path(tmp), zero_move_payload())
            expected = fixture.fixture.read_fixture(self.here)
            self.assertEqual(tuple(text.rstrip("\n") for text in output),
                             tuple(text.rstrip("\n") for text in expected))


def word_load_payload():
    raw = bytearray(zero_move_payload())
    struct.pack_into('<I', raw, 4, 0xe5916000)  # LDR r6,[r1], no writeback.
    for offset in (20, 24, 32):
        struct.pack_into('<I', raw, offset, 0xe8bd8030)  # POP {r4,r5,pc}.
    return bytes(raw)


class StaticSignedWordLoad(unittest.TestCase):
    here = Path(__file__).parent / 'fixtures' / 'arm9-signed-switch-word-load-v1'

    def test_load_and_mixed_cases(self):
        raw, base = word_load_payload(), fixture.BASE
        table = signed.signed.decode(raw, base, base, interposed='ldr_word')
        self.assertEqual((table['destination_register'], table['base_register']), (6, 1))
        self.assertEqual((table['negative_kind'], table['negative_target']), ('stack_pop_pc', None))
        self.assertEqual(table['case_kinds'], ['stack_pop_pc', 'direct_branch'] * 2)
        self.assertEqual(table['branch_targets'], [None, base+44, None, base+44])
        self.assertIsNone(signed.signed.decode(raw, base, base, interposed='mov_zero'))
        for offset, word in ((4, 0xe5912000), (4, 0xe591f000), (4, 0xe591d000),
                             (4, 0xe59f6000), (4, 0xe5b16000), (4, 0xe5816000),
                             (4, 0xe5d16000), (4, 0x15916000), (20, 0xe8bda030),
                             (24, 0xe8bd0030), (24, 0xe8fd8030), (28, 0xeafffffd)):
            with self.subTest(offset=offset, word=word):
                changed = bytearray(raw)
                struct.pack_into('<I', changed, offset, word)
                self.assertIsNone(signed.signed.decode(changed, base, base, interposed='ldr_word'))

    def test_certified_load_and_same_function_required(self):
        raw, base = word_load_payload(), fixture.BASE
        source, dispatch = fixture.fixture.read_fixture(self.here)
        table = signed.signed.decode(raw, base, base, interposed='ldr_word')
        keys = batch.inventory._dispatch(fixture.NAME, dispatch, raw, base)
        def certify(text):
            rows = signed.signed.emitted.certified_rows(text, dispatch, raw, base, keys)
            return signed.signed.emitted_function(table, rows, keys, raw, base)
        self.assertTrue(certify(source))
        for old, new in [('g_cpu.R[6] = _v_', 'g_cpu.R[2] = _v_'),
                         ('bus_read_u32(', 'bus_read_u16('),
                         ('g_cpu.R[6] = _v_', 'g_cpu.cpsr = 0; g_cpu.R[6] = _v_')]:
            self.assertIn(old, source)
            self.assertIsNone(certify(source.replace(old, new)))

    @unittest.skipUnless(os.environ.get('IVALICE_MOVE_SWITCH_TRANSLATOR'), 'explicit pinned translator required')
    def test_pinned_emission_reproduced(self):
        with tempfile.TemporaryDirectory() as tmp:
            output = fixture.fixture.translate(Path(os.environ['IVALICE_MOVE_SWITCH_TRANSLATOR']),
                                                Path(tmp), word_load_payload())
            expected = fixture.fixture.read_fixture(self.here)
            self.assertEqual(tuple(text.rstrip("\n") for text in output),
                             tuple(text.rstrip("\n") for text in expected))


if __name__=='__main__':
    unittest.main()
