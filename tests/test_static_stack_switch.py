"""An authored three-way stack switch, negative controls and retained proof replay."""
import hashlib
import json
from pathlib import Path
import struct
import unittest
from types import SimpleNamespace

import test_arm9_move_switch_roots as fixture
import test_arm9_move_switch_inventory as prepared
import test_arm9_inline_switch_inventory as typed
import prepare_private_inline_switch_batch as batch
import static_stack_switch as stack


BASE = fixture.BASE
HERE = Path(__file__).parent / 'fixtures' / 'arm9-stack-switch-v1'


def payload():
    # Three forward ARM branch slots use two separate return stubs.
    words = [0xe59d2010, 0xe1a04003, 0xe3520002, 0xe59d200c, 0xe1a07008,
             0xe58d2008, 0x8a000007, 0xe59d2010, 0xe08ff102, 0xe1a00000,
             0xea000001, 0xea000001, 0xeaffffff, 0xe12fff1e, 0xe12fff1e, 0xe12fff1e]
    return struct.pack('<16I', *words)


class StackSwitch(unittest.TestCase):
    def setUp(self):
        self.raw = payload()
        self.source, self.dispatch = fixture.read_fixture(HERE)
        self.known = batch.inventory._dispatch(fixture.NAME, self.dispatch, self.raw, BASE)
        self.site = stack.decode(self.raw, BASE, BASE)

    def match(self, source=None, known=None):
        known = self.known if known is None else known
        rows = stack.emitted.certified_rows(source or self.source, self.dispatch, self.raw, BASE, known)
        return stack.emitted_function(self.site, rows, known, self.raw, BASE)

    def test_guarded_path_and_all_branch_destinations(self):
        self.assertEqual(list(stack._tables(self.raw, BASE)), [self.site])
        self.assertEqual(self.site['maximum_index'], 2)
        self.assertEqual(self.site['default_target'], BASE+60)
        self.assertEqual(self.site['cases'], [BASE+40, BASE+44, BASE+48])
        self.assertEqual(self.site['branch_targets'], [BASE+52, BASE+56, BASE+52])
        self.assertTrue(self.match())
        for offset in (0, 12, 20, 24, 28, 32, 60):
            self.assertIsNone(self.match(known=self.known-{(BASE+offset, 'arm')}))

    def test_original_words_bound_flags_stack_and_case_extent(self):
        changes = [(0, 0xe5bd2010), (4, 0xe1b04003), (4, 0xe1a0d003), (4, 0xe1a02003),
                   (8, 0xe3520102), (8, 0xe35200ff), (12, 0xe59d300c), (16, 0xeb000000),
                   (20, 0xe58d2010), (20, 0xe58d200f), (20, 0xe5812008), (20, 0xe5ad2008),
                   (24, 0xca000007), (24, 0x8afffffd), (28, 0xe59d2008), (32, 0xe08ff103),
                   (36, 0xeaffffff), (40, 0xeb000001), (44, 0xea100000), (48, 0xeafffffc)]
        for offset, word in changes:
            raw = bytearray(self.raw)
            struct.pack_into('<I', raw, offset, word)
            with self.subTest(offset=offset, word=hex(word)):
                self.assertIsNone(stack.decode(raw, BASE, BASE))
        self.assertIsNone(stack.decode(self.raw[:48], BASE, BASE))

    def test_altered_emitted_effects_and_interposed_actions(self):
        for before, after in (
            ('_rm_02028004 = g_cpu.R[3]', '_rm_02028004 = g_cpu.R[9]'),
            ('arm_set_nzcv_sub(', 'arm_set_nzcv_add('),
            ('_off_0202800C = 0x0000000Cu', '_off_0202800C = 0x00000010u'),
            ('L_02028014:', 'g_cpu.cpsr = 0;\nL_02028014:'),
            ('bus_write_u32(_ea_02028014', 'bus_write_u32(8+_ea_02028014'),
            ('arm_cond_passes_i(0x8u)', 'arm_cond_passes_i(0x9u)'),
            ('_base_0202801C = g_cpu.R[13]', '_base_0202801C = g_cpu.R[0]'),
            ('_rm_02028020 << 2', '_rm_02028020 << 1'),
            ('runtime_dispatch(_pc_02028020)', 'runtime_dispatch_with_exchange(_pc_02028020)')):
            with self.subTest(before=before):
                self.assertIn(before, self.source)
                self.assertIsNone(self.match(self.source.replace(before, after)))

    def test_typed_novelty_and_immutable_replay(self):
        f = prepared.Inventory()
        f.setUp()
        self.addCleanup(f.doCleanups)
        f.raw, f.source, f.dispatch = self.raw, self.source, self.dispatch
        (f.parent/'image0.bin').write_bytes(f.raw)
        f.meta['images'][0]['bytes'] = len(f.raw)
        origin = f.add(0)
        origin['entry_count'] = len(self.known)
        f.add(1, case=BASE+40)
        f.add(2, version=1, case=BASE+44)
        manifest = f.parent/'preparation.json'
        manifest.write_text(json.dumps(f.meta))
        result, (proof,), fingerprint = batch.plan(f.parent, f.meta, f.root, case_pattern='stack_reload_bhi')
        self.assertTrue(result['novelty_complete'])
        self.assertEqual(proof['registration_banks'], ['copy_cpu0_0','copy_cpu0_1'])
        self.assertEqual(proof['execution'], 'UNOBSERVED')
        self.assertEqual(proof['novel_case_roots'], [dict(address=BASE+i,mode='arm') for i in (44,48)])
        child = f.root/'child'
        child.mkdir()
        name = 'copy_cpu0_3'
        keys = {(r['address'],r['mode']) for r in proof['novel_case_roots']}
        typed.InventoryTests.write(SimpleNamespace(package=child), name, f.raw, BASE, keys, '')
        context = batch.inventory._context(child,name,f.raw,BASE,len(keys))
        bank = dict(origin,id=name,entry_count=len(keys),root_evidence_kind='inline_switch_case_cfg_entry')
        entry = dict(id=name,identity={k:origin[k] for k in batch.inventory.IDENTITY},case_seed_proof=proof,
                     typed_seeds=proof['novel_case_roots'],added_dispatch_entries=len(keys))
        report = dict(schema='ivalice-inline-switch-batch-v1',case_pattern='stack_reload_bhi',
                      parent=str(f.parent),plan_sha256=fingerprint,groups=[entry],
                      parent_preparation_sha256=hashlib.sha256(manifest.read_bytes()).hexdigest())
        def replay():
            batch.inventory._root_proof(context,bank,report,child,f.root,f.raw,f.meta)
        replay()
        proof['sites'][0]['store_stack_offset'] += 4
        with self.assertRaisesRegex(ValueError,'case proof differs'):
            replay()


if __name__ == '__main__':
    unittest.main()
