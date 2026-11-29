"""Fictional guarded tables bound to a recorded jump; no original game input."""
import copy
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import observed_guard_cases as proof
import prepare_private_overlay_roots as rooted
import test_arm9_move_switch_roots as fixture


class GuardProof(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup)
        root=Path(self.temp.name)/'DevBoot';root.mkdir();self.parent=root/'startup-20261116-001';self.parent.mkdir()
        self.run=self.parent/'run-01';self.run.mkdir()
        self.raw=fixture.payload();source,dispatch=fixture.read_fixture(fixture.HERE)
        known=proof.inventory._dispatch(fixture.NAME,dispatch,self.raw,fixture.BASE)
        self.bank=fixture.bank(self.raw,len(known));self.bank['evidence']=str(self.parent/'root.json')
        self.row={k:self.bank[k] for k in proof.inventory.IDENTITY};self.key=(fixture.BASE+16+13*4,'arm')
        self.meta={'extra_banks':[self.bank]};(self.parent/'preparation.json').write_text(json.dumps(self.meta))
        (self.parent/'root.json').write_text('{}');(self.parent/'image0.bin').write_bytes(bytes(128))
        for suffix,data in (('.bin',self.raw),('.c',source.encode()),('_dispatch.c',dispatch.encode())):
            (self.parent/(fixture.NAME+suffix)).write_bytes(data)
        rooted.write_config(self.parent/(fixture.NAME+'.toml'),fixture.NAME,self.bank,self.raw,[dict(address=fixture.BASE,mode='arm')])
        self.trace(fixture.BASE+8)
        gate=patch.object(proof.inventory,'_root_proof');gate.start();self.addCleanup(gate.stop)

    def trace(self,pc):
        (self.run/'stderr.log').write_text('  recent cpu=0 pc=%08x mode=ARM\n'%pc)

    def certify(self,row=None,key=None):
        return proof.certify(self.parent,self.meta,self.row if row is None else row,self.raw,self.run,self.key if key is None else key,fixture.NAME)

    def test_actual_jump_certifies_fourteen_bounded_novel_arms(self):
        before={p:p.read_bytes() for p in self.parent.iterdir() if p.is_file()}
        roots,record=self.certify()
        self.assertEqual(len(roots),14);self.assertIn(self.key,roots)
        self.assertEqual(record['last_executed_jump'],fixture.BASE+8)
        self.assertEqual(before,{p:p.read_bytes() for p in before})

    def test_other_recent_instruction_or_noncase_root_is_not_a_witness(self):
        self.trace(fixture.BASE+4)
        with self.assertRaisesRegex(ValueError,'actual missing case'):self.certify()
        self.trace(fixture.BASE+8)
        with self.assertRaisesRegex(ValueError,'actual missing case'):self.certify(key=(fixture.BASE,'arm'))

    def test_same_address_other_overlay_identity_cannot_supply_source(self):
        row=dict(self.row,overlay_sha256='0'*64)
        with self.assertRaisesRegex(ValueError,'identity differs'):self.certify(row=row)

    def test_modified_source_effect_cannot_supply_cases(self):
        path=self.parent/(fixture.NAME+'.c')
        path.write_text(path.read_text().replace('g_cpu.R[6] = _r_','g_cpu.R[2] = _r_'))
        with self.assertRaises(ValueError):self.certify()


if __name__=='__main__':unittest.main()
