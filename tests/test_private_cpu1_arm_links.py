"""Authored positive ARM7 preparation: source identity, modes, validation and failures."""
import hashlib
import json
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_private_cpu1_arm_links as arm
import test_private_cpu1_links as copied
import test_private_resident_region as fixtures
from test_arm7_arm_coverage import body, slot


class PositivePreparation(unittest.TestCase):
    def setUp(self):
        f=copied.CPU1Tests('test_window_identity_mode_and_original_bytes');f.setUp()
        self.addCleanup(f.doCleanups);self.f=f;self.pkg=f.f.pkg;self.meta=f.f.meta;self.start=f.runtime
        raw=bytearray(struct.pack('<I',0xe12fff1e)*32)
        for offset in (0,32):
            struct.pack_into('<4I',raw,offset,0xea000000,0xe16f0f10,0xe3a00003,0xe12fff1e)
        self.original=bytes(raw);(self.pkg/'image1.bin').write_bytes(raw)
        resident=0x03800000
        f.f.make_config('authored_cpu1','cpu1.toml',1,resident,raw,{(resident,'arm')})
        (self.pkg/'authored_cpu1.c').write_text(body(resident,{resident:slot(resident,resident+8,'b')}))
        data=raw[32:96];name=f.name
        f.f.make_config(name,name+'.toml',1,self.start,data,{(self.start,'arm')})
        (self.pkg/(name+'.bin')).write_bytes(data)
        (self.pkg/(name+'_dispatch.c')).write_text(fixtures.dispatch(name,{(self.start,'arm')}))
        (self.pkg/(name+'.c')).write_text(body(self.start,{self.start:slot(self.start,self.start+8,'b')}))
        self.meta['extra_banks'][-1]['entry_count']=1;f.f.save_meta();self.args=f.args

    def emit(self,command,**kwargs):
        out=Path(command[command.index('--out')+1]);name=command[command.index('--bank')+1]
        config=(out/(name+'.toml')).read_text()
        self.assertIn('cpu="arm7"',config);self.assertIn('--validate-live-bytes',command)
        entries={(int(a),mode) for a,mode,width in arm.cpu1.links.region.ENTRY.findall(config) if width=='4'}
        self.assertEqual(len(entries),config.count('[[entry_point]]'))
        self.assertTrue(all(mode=='arm' for _,mode in entries))
        text=''.join(body(a,{a:slot(a+4,a+4,'f')}) for a,_ in sorted(entries))
        (out/(name+'.c')).write_text(text);(out/(name+'.h')).write_text('/* authored */')
        (out/(name+'_dispatch.c')).write_text(fixtures.dispatch(name,entries))

    def test_plan_keeps_resident_and_copied_mapping_distinct_and_read_only(self):
        before={p.name:p.read_bytes() for p in self.pkg.iterdir() if p.is_file()}
        proposal,rows=arm.plan(self.pkg,self.meta)
        self.assertEqual(proposal['selected_entries'],2)
        self.assertEqual({r['report']['source_kind'] for r in rows},{'resident_initial_image','loader_image_copy'})
        self.assertEqual([len(r['raw']) for r in rows],[128,64])
        self.args.plan_only=True;arm.prepare(self.args);self.assertFalse(self.args.out.exists())
        for name,data in before.items():self.assertEqual((self.pkg/name).read_bytes(),data)

    def test_generated_arm_rows_bind_exact_source_and_reinventory_real_output(self):
        before={p.name:p.read_bytes() for p in self.pkg.iterdir() if p.is_file()}
        with patch.object(arm.cpu1.subprocess,'run',side_effect=self.emit):result=arm.prepare(self.args)
        self.assertEqual(result['added_dispatch_entries'],2)
        self.assertEqual(result['remaining_positive_entries'],2)
        meta=json.loads((self.args.out/'preparation.json').read_text())
        added=meta['extra_banks'][-2:]
        self.assertEqual([b['source_kind'] for b in added],['resident_initial_image','loader_image_copy'])
        self.assertTrue(all(b['source_image']==1 and b['source_sha256']==hashlib.sha256(self.original).hexdigest() for b in added))
        self.assertEqual([b['size'] for b in added],[128,64])
        for name,data in before.items():self.assertEqual((self.pkg/name).read_bytes(),data)

    def test_cpu1_v5_guard_runs_before_any_compiler_or_bank_write(self):
        proposal,rows=arm.plan(self.pkg,self.meta)
        row=rows[0];row['entries']={0x03800004}
        with patch.object(arm.cpu1.subprocess,'run') as compiler:
            with self.assertRaisesRegex(ValueError,'positive ARMv4T'):
                arm.cpu1.translate_window(self.pkg,[],Path('unused'),row,1)
            compiler.assert_not_called()
        self.assertFalse((self.pkg/'copy_cpu1_0.bin').exists())

    def test_invalid_validation_is_not_registered_or_left_as_orphan_bank(self):
        def rejected(command,**kwargs):
            self.emit(command,**kwargs)
            out=Path(command[command.index('--out')+1]);name=command[command.index('--bank')+1]
            config=(out/(name+'.toml')).read_text()
            keys={(int(a),m) for a,m,_ in arm.cpu1.links.region.ENTRY.findall(config)}
            (out/(name+'_dispatch.c')).write_text(fixtures.dispatch(name,keys,{a for a,_ in keys}))
        with patch.object(arm.cpu1.subprocess,'run',side_effect=rejected):
            with self.assertRaisesRegex(ValueError,'survived validation'):arm.prepare(self.args)
        self.assertFalse((self.args.out/'preparation.json').exists())
        self.assertFalse((self.args.out/'copy_cpu1_2.bin').exists())

    def test_budget_is_finite_and_source_mismatch_fails_before_child_creation(self):
        self.assertEqual(arm.plan(self.pkg,self.meta,1)[0]['selected_entries'],1)
        for maximum in (0,4097,True):
            with self.assertRaises(ValueError):arm.plan(self.pkg,self.meta,maximum)
        (self.pkg/(self.f.name+'.bin')).write_bytes(b'x'*64)
        with self.assertRaisesRegex(ValueError,'original source range'):arm.prepare(self.args)
        self.assertFalse(self.args.out.exists())


if __name__=='__main__':unittest.main()
