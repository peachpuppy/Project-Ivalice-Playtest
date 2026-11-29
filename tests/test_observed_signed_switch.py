"""A fictional signed switch, its pinned emission and the observed-path gate."""
import hashlib
import os
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

import test_arm9_move_switch_roots as fixture
import observed_guard_cases as proof


BASE = fixture.BASE
NAME = fixture.NAME
HERE = Path(__file__).parent / 'fixtures' / 'arm9-signed-switch-v1'


def payload():
    # Four slots branch to two distinct BX LR stubs. Unsigned/narrow cases
    # alone cannot prove this table: negative inputs must take the default.
    def branch(offset, dest, condition=14):
        return condition << 28 | 0x0a000000 | ((dest-offset-8)//4 & 0xffffff)
    words = [0xe3520003, branch(4, 36, 12), 0xe3520000, 0xa08ff102, branch(16, 40)]
    words += [branch(20+i*4, 40 if i%2 else 36) for i in range(4)]
    return struct.pack('<11I', *(words + [0xe12fff1e]*2))


class SignedSwitch(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = payload()
        cls.source, cls.dispatch = fixture.read_fixture(HERE)
        cls.known = proof.inventory._dispatch(NAME, cls.dispatch, cls.raw, BASE)
        cls.bank = fixture.bank(cls.raw, len(cls.known))
        cls.trace = [('0', f'{BASE+i:08x}', 'ARM') for i in (0, 4, 8, 12)]
        cls.key = (BASE+28, 'arm')

    def collect(self, **changes):
        args = dict(bank=self.bank, raw=self.raw, source=self.source, dispatch=self.dispatch,
                    known=self.known, recent=self.trace, key=self.key)
        args.update(changes)
        return proof.signed.site(**args)

    def test_expected_bounds_targets_and_live_path(self):
        got = self.collect()
        self.assertEqual(got['proof_kind'], proof.signed.PROOF_KIND)
        self.assertNotEqual(got['proof_kind'], proof.move.PROOF_KIND)
        self.assertEqual(got['cases'], [BASE+i for i in (20, 24, 28, 32)])
        self.assertEqual(got['branch_targets'], [BASE+i for i in (36, 40, 36, 40)])
        self.assertEqual((got['negative_target'], got['upper_target']), (BASE+40, BASE+36))
        for changes in [dict(key=(BASE+16,'arm')), dict(key=(BASE+28,'thumb')),
                        dict(known=self.known|{self.key}), dict(known=self.known-{(BASE+4,'arm')}),
                        dict(recent=self.trace[1:]), dict(recent=self.trace[::-1]),
                        dict(recent=self.trace[:2]+[('1',self.trace[2][1],'ARM')]+self.trace[3:])]:
            with self.subTest(changes=changes):
                self.assertIsNone(self.collect(**changes))

    def test_reject_wrong_bounds_or_nonbranch_slots(self):
        for offset, op in [(0, 0xe3520103), (0, 0xe35200ff), (4, 0x8a000006), (4, 0xca000000),
                           (8, 0xe3530000), (8, 0xe3520001), (12, 0x908ff102), (12, 0xa08ff082),
                           (12, 0xa08ff103), (16, 0xe1a00000), (20, 0xfb000000), (24, 0x1a000000),
                           (28, 0xea100000), (32, 0xeafffffc)]:
            raw = bytearray(self.raw)
            struct.pack_into('<I', raw, offset, op)
            with self.subTest(offset=offset, op=hex(op)):
                self.assertIsNone(self.collect(raw=bytes(raw)))
        self.assertIsNone(self.collect(raw=self.raw[:32]))

    def test_require_emitted_conditions_flags_register_and_pc_bias(self):
        for old, new in [('arm_cond_passes_i(0xcu)', 'arm_cond_passes_i(0xbu)'),
                         ('arm_cond_passes_i(0xau)', 'arm_cond_passes_i(0x2u)'),
                         ('_rn_02028008 = g_cpu.R[2]', '_rn_02028008 = g_cpu.R[3]'),
                         ('_rm_0202800C << 2', '_rm_0202800C << 1'),
                         ('_rn_0202800C = 0x02028014u', '_rn_0202800C = 0x02028010u'),
                         ('L_02028008:', 'g_cpu.R[2]++;\nL_02028008:'),
                         ('L_0202800C:', 'g_cpu.cpsr ^= 0x80000000u;\nL_0202800C:'),
                         ('runtime_link_branch(&_lnk_02028004_b)', 'runtime_link_call(&_lnk_02028004_b)')]:
            self.assertIn(old,self.source)
            with self.subTest(old=old):
                self.assertIsNone(self.collect(source=self.source.replace(old,new)))

    def test_distinct_reproducible_observed_proof(self):
        import json
        with tempfile.TemporaryDirectory() as tmp:
            parent = Path(tmp)/'DevBoot'/'startup-20261116-001'
            run = parent/'run-01';run.mkdir(parents=True)
            bank = dict(self.bank, evidence=str(parent/'root.json'))
            row = {k:bank[k] for k in proof.inventory.IDENTITY}
            meta = {'extra_banks':[bank]}
            (parent/'preparation.json').write_text(json.dumps(meta))
            (parent/'root.json').write_text('{}')
            (parent/'image0.bin').write_bytes(bytes(128))
            (parent/(NAME+'.bin')).write_bytes(self.raw)
            for suffix,text in [('.c',self.source),('_dispatch.c',self.dispatch)]:
                (parent/(NAME+suffix)).write_text(text)
            fixture.rooted.write_config(parent/(NAME+'.toml'),NAME,bank,self.raw,[dict(address=BASE,mode='arm')])
            (run/'stderr.log').write_text(''.join(f'  recent cpu={c} pc={a} mode={m}\n' for c,a,m in self.trace))
            with patch.object(proof.inventory,'_root_proof'):
                first = proof.certify(parent,meta,row,self.raw,run,self.key,NAME)
                again = proof.certify(parent,meta,row,self.raw,run,self.key,NAME)
            self.assertEqual(first,again)
            roots,receipt=first
            self.assertEqual(roots,{(BASE+i,'arm') for i in (20,24,28,32)})
            self.assertEqual(receipt['proof_kind'],proof.signed.PROOF_KIND)
            self.assertEqual(receipt['source_files_sha256']['.bin'],hashlib.sha256(self.raw).hexdigest())

    @unittest.skipUnless(os.environ.get('IVALICE_MOVE_SWITCH_TRANSLATOR'),'explicit pinned translator required')
    def test_pinned_translator_reproduces_fixture(self):
        with tempfile.TemporaryDirectory() as tmp:
            pair=fixture.translate(Path(os.environ['IVALICE_MOVE_SWITCH_TRANSLATOR']),Path(tmp),self.raw)
            self.assertEqual(pair,(self.source,self.dispatch))


if __name__=='__main__':unittest.main()
