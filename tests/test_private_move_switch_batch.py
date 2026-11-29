"""Authored two-overlay CMP/MOV-zero batch, proof replay and refusal checks."""
import hashlib
import json
from pathlib import Path
import re
import struct
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import test_private_inline_switch_batch as old
import test_arm9_move_switch_roots as move


class MoveBatch(unittest.TestCase):
    def setUp(self):
        self.fixture=old.BatchTests();self.fixture.setUp();self.addCleanup(self.fixture.doCleanups)
        f=self.fixture.f;self.f=f;self.args=self.fixture.args;self.args.case_pattern='cmp_mov_zero'
        raw=move.payload();source,dispatch=move.read_fixture(move.HERE)
        def rebase(text):
            def address(match):
                value=int(match[0],16)
                return '%08X'%(value-move.BASE+old.fixture.O) if move.BASE<=value<move.BASE+len(raw)+8 else match[0]
            return re.sub(r'(?<![0-9A-Fa-f])[0-9A-Fa-f]{8}(?![0-9A-Fa-f])',address,text)
        source,dispatch=map(rebase,(source,dispatch))
        rom=bytearray(self.fixture.rom.read_bytes())
        for row in f.meta['extra_banks']:
            name=row['id'];row.update(size=len(raw),overlay_sha256=hashlib.sha256(raw).hexdigest(),entry_count=4)
            table=dispatch.replace(move.NAME,name)
            known=old.batch.inventory._dispatch(name,table,raw,old.fixture.O)
            self.assertEqual(len(known),4)
            f.write(name,raw,old.fixture.O,known,source.replace(move.NAME,name),{(old.fixture.O,'arm')})
            (f.package/(name+'_dispatch.c')).write_text(table)
            path=Path(row['evidence']);proof=json.loads(path.read_text())
            identity={k:row[k] for k in old.batch.rooted.IDENTITY}
            proof['roots']=[dict(identity,address=old.fixture.O,mode='arm')];path.write_text(json.dumps(proof))
            start=row['source_rom_offset'];rom[start:start+len(raw)]=raw
            struct.pack_into('<2I',rom,0x300+row['file_id']*8,start,start+len(raw))
            struct.pack_into('<8I',rom,0x400+row['overlay_table_index']*32,row['overlay_id'],row['runtime_start'],len(raw),0,0,0,row['file_id'],0)
        self.fixture.patch.stop()
        f.meta['ROM_sha256']=hashlib.sha256(rom).hexdigest();self.fixture.rom.write_bytes(rom)
        (f.package/'preparation.json').write_text(json.dumps(f.meta))
        self.binding=patch.object(old.batch.rooted.source,'ROM_SHA256',f.meta['ROM_sha256']);self.binding.start();self.addCleanup(self.binding.stop)

    def generate(self):
        with patch.object(old.batch.rooted.region,'pinned_translator',return_value='authored'),patch.object(old.batch.frontier.subprocess,'run',side_effect=self.fixture.fake_translate):
            return old.batch.prepare(self.args)

    def inspect_child(self):
        return old.batch.inventory.inspect(self.args.out,json.loads((self.args.out/'preparation.json').read_text()),private_root=self.f.root)

    def test_two_identities_generate_replay_and_no_gain_creates_no_child(self):
        frozen={p:p.read_bytes() for p in self.f.package.iterdir() if p.is_file()}
        report=self.generate()
        self.assertEqual(report['case_pattern'],'cmp_mov_zero');self.assertEqual(report['identities'],2)
        self.assertEqual(report['proven_case_seeds'],28);self.assertEqual(report['added_dispatch_entries'],30)
        self.assertEqual(frozen,{p:p.read_bytes() for p in frozen})
        result=self.inspect_child();self.assertTrue(result['novelty_complete'])
        self.args.package=self.args.out;self.args.out=self.f.root/'no-gain'
        result=old.batch.prepare(self.args)
        self.assertEqual(result['status'],'NO_PROVEN_NOVEL_CASES_NO_CHILD');self.assertFalse(self.args.out.exists())

    def test_changed_pattern_or_case_proof_refuses_child_binding(self):
        self.generate();path=self.args.out/'inline-switch-batch.json';original=path.read_bytes()
        for field,value in [('case_pattern','adjacent'),('case_pattern','unknown'),('plan_sha256','0'*64)]:
            bad=json.loads(original);bad[field]=value;path.write_text(json.dumps(bad))
            result=self.inspect_child()
            self.assertFalse(result['novelty_complete'])
            self.assertTrue(all(not g['novelty_known'] for g in result['groups'] if g['identity']['source_kind']=='owned_rom_overlay'))
        path.write_bytes(original)
        bad=json.loads(original);bad['groups'][0]['case_seed_proof']['sites'][0]['move_register']=2;path.write_text(json.dumps(bad))
        groups={g['identity'].get('overlay_id'):g for g in self.inspect_child()['groups']}
        self.assertFalse(groups[7]['novelty_known']);self.assertTrue(groups[8]['novelty_known'])

    def test_retained_parent_files_replay_after_unrelated_inputs_are_compacted(self):
        import retain_private_dev_boot as retention
        self.generate();before=self.inspect_child()
        required=retention.overlay_proof_files(self.f.root,[self.f.package,self.args.out],{self.args.out.name})
        self.assertIn(self.f.package/'copy_cpu0_0.c',required)
        self.assertIn(self.f.package/'copy_cpu0_1_dispatch.c',required)
        self.assertNotIn(self.f.package/'image1.bin',required)
        (self.f.package/'image1.bin').unlink()
        self.assertEqual(self.inspect_child(),before)

    def test_stale_plan_and_unknown_pattern_are_rejected_before_child(self):
        self.args.expect_plan='0'*64
        with self.assertRaisesRegex(ValueError,'stale plan'):self.generate()
        self.assertFalse(self.args.out.exists());self.args.expect_plan=None
        self.args.case_pattern='unknown'
        with self.assertRaisesRegex(ValueError,'case pattern'):self.generate()
        self.assertFalse(self.args.out.exists())


if __name__=='__main__':unittest.main()
