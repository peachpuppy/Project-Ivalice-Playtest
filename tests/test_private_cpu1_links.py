"""Authored ARM7 relocated-slice and generation controls only."""
import hashlib
import json
from pathlib import Path
import struct
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_private_cpu1_links as cpu1
import prepare_private_resident_links as links
import test_private_resident_region as fixtures


class CPU1Tests(unittest.TestCase):
    def setUp(self):
        f=fixtures.RegionTests('test_row_checks_follow_shared_validation_descriptor');f.setUp()
        self.addCleanup(f.doCleanups);self.f=f;self.runtime=0x037f0000
        raw=bytes.fromhex('c046')*64;self.original=raw
        (f.pkg/'image1.bin').write_bytes(raw)
        f.make_config('authored_cpu1','cpu1.toml',1,0x03800000,raw,{(0x03800000,'arm')})
        name='wram_cpu1_0';self.name=name;data=raw[32:96];keys={(self.runtime,'thumb'),(self.runtime+8,'thumb')}
        f.make_config(name,name+'.toml',1,self.runtime,data,keys)
        (f.pkg/(name+'.bin')).write_bytes(data)
        (f.pkg/(name+'_dispatch.c')).write_text(fixtures.dispatch(name,keys))
        (f.pkg/(name+'.c')).write_text('static NdsLinkSlot _lnk_%08X_f = {0, 0u, 0x%08Xu, 0};\n'%(self.runtime+2,self.runtime+3))
        for suffix in('.h','_identity.c'):(f.pkg/(name+suffix)).write_text('/* authored */')
        f.meta['extra_banks'].append(dict(id=name,cpu=1,runtime_start=self.runtime,source_start=0x03800020,size=64,entry_count=2))
        f.save_meta()
        self.args=SimpleNamespace(package=f.pkg,out=f.root/'cpu1-child',private_root=f.root,source=f.args.source,
                                  bank=name,max_new_entries=32,mode='thumb',plan_only=False)

    def test_relocated_branch_uses_runtime_pc_and_does_not_escape_slice(self):
        start=self.runtime;raw=bytearray(self.original[32:96])
        raw[60:62]=(0xe7e4).to_bytes(2,'little') # B from +60 to +8.
        self.assertEqual(links.branch_target(raw,start,start+60,'thumb',1),(start+8,'thumb'))
        known={(start+60,'thumb')};source='static NdsLinkSlot _lnk_%08X_b = {0, 0u, 0x%08Xu, 0};'%(start+60,start+9)
        self.assertEqual(set(links.collect_links([source],known,raw,start,1)[0]),{(start+8,'thumb')})
        raw[60:62]=(0xe000).to_bytes(2,'little') # Target is +64, outside slice.
        source='static NdsLinkSlot _lnk_%08X_b = {0, 0u, 0x%08Xu, 0};'%(start+60,start+65)
        self.assertFalse(links.collect_links([source],known,raw,start,1)[0])

    def test_cpu1_rejects_armv5_blx_but_keeps_thumb_bl(self):
        for raw,mode in ((bytes.fromhex('000000fa'),'arm'),(bytes.fromhex('8047'),'thumb'),
                         (bytes.fromhex('00f000e8'),'thumb')):
            self.assertFalse(links.can_fallthrough(raw,self.runtime,self.runtime,mode,1))
        self.assertTrue(links.can_fallthrough(bytes.fromhex('00f000f8'),self.runtime,self.runtime,'thumb',1))
        self.assertIsNone(links.branch_target(bytes.fromhex('000000fa'),self.runtime,self.runtime,'arm',1))
        self.assertFalse(links.can_fallthrough((0xe16f0f11).to_bytes(4,'little'),self.runtime,self.runtime,'arm',1))
        self.args.mode='arm'
        with self.assertRaisesRegex(ValueError,'Thumb-only'):cpu1.prepare(self.args)
        self.assertFalse(self.args.out.exists())

    def test_window_identity_mode_and_original_bytes(self):
        report,raw,known,roots,planned=cpu1.inventory(self.f.pkg,self.f.meta,self.name,32)
        self.assertEqual(report['cpu'],1);self.assertEqual(report['matching_mapping_banks'],1)
        self.assertEqual(planned,{(self.runtime+i,'thumb')for i in(2,4,6)})
        (self.f.pkg/(self.name+'.bin')).write_bytes(b'x'*64)
        with self.assertRaisesRegex(ValueError,'original source range'):cpu1.inventory(self.f.pkg,self.f.meta,self.name)

    def test_other_cpu_or_relocation_cannot_supply_known_keys(self):
        f=self.f;name='copy_cpu1_88';data=self.original[64:128]
        f.make_config(name,name+'.toml',1,self.runtime,data,{(self.runtime+2,'thumb')})
        (f.pkg/(name+'.bin')).write_bytes(data)
        (f.pkg/(name+'_dispatch.c')).write_text(fixtures.dispatch(name,{(self.runtime+2,'thumb')}))
        (f.pkg/(name+'.c')).write_text('/* same address, different source mapping */')
        f.meta['extra_banks'].append(dict(id=name,cpu=1,runtime_start=self.runtime,source_start=0x03800040,size=64,entry_count=1))
        report,raw,known,roots,planned=cpu1.inventory(f.pkg,f.meta,self.name,32)
        self.assertEqual(report['matching_mapping_banks'],1)
        self.assertIn((self.runtime+2,'thumb'),planned)
        with self.assertRaises(ValueError):cpu1.inventory(f.pkg,f.meta,'copy_cpu0_0')

    def test_generation_uses_arm7_slice_and_preserves_parent(self):
        before={p.name:p.read_bytes()for p in self.f.pkg.iterdir()if p.is_file()}
        def emit(command,**kwargs):
            out=Path(command[command.index('--out')+1]);name=command[command.index('--bank')+1]
            self.assertEqual(Path(command[command.index('--bin')+1]).read_bytes(),self.original[32:96])
            config=(out/(name+'.toml')).read_text();self.assertIn('cpu="arm7"',config)
            self.assertTrue(name.startswith('copy_cpu1_'));self.assertIn('--validate-live-bytes',command)
            keys={(int(a),m)for a,m,_ in links.region.ENTRY.findall(config)}
            (out/(name+'_dispatch.c')).write_text(fixtures.dispatch(name,keys))
            for suffix in('.c','.h'):(out/(name+suffix)).write_text('/* authored compiler output */')
        with patch.object(cpu1.subprocess,'run',side_effect=emit):result=cpu1.prepare(self.args)
        self.assertEqual(result['added_dispatch_entries'],3)
        m=json.loads((self.args.out/'preparation.json').read_text());self.assertEqual(m['extra_banks'][-1]['cpu'],1)
        self.assertEqual(m['extra_banks'][-1]['source_start'],0x03800020)
        for name,data in before.items():self.assertEqual((self.f.pkg/name).read_bytes(),data)

    def duplicate(self,name,offset=32,runtime_offset=0,size=64):
        f=self.f;data=self.original[offset:offset+size];start=self.runtime+runtime_offset
        keys={(start,'thumb'),(start+8,'thumb')}
        f.make_config(name,name+'.toml',1,start,data,keys)
        (f.pkg/(name+'.bin')).write_bytes(data)
        (f.pkg/(name+'_dispatch.c')).write_text(fixtures.dispatch(name,keys))
        (f.pkg/(name+'.c')).write_text('static NdsLinkSlot _lnk_%08X_f = {0, 0u, 0x%08Xu, 0};\n'%(start+2,start+3))
        for suffix in('.h','_identity.c'):(f.pkg/(name+suffix)).write_text('/* authored copied source */')
        f.meta['extra_banks'].append(dict(id=name,cpu=1,runtime_start=start,source_start=0x03800000+offset,size=size,entry_count=2))
        f.save_meta()

    def batch_compiler(self,command,**kwargs):
        out=Path(command[command.index('--out')+1]);name=command[command.index('--bank')+1]
        config=(out/(name+'.toml')).read_text();self.assertIn('cpu="arm7"',config)
        self.assertIn('--validate-live-bytes',command)
        keys={(int(a),m)for a,m,_ in links.region.ENTRY.findall(config)}
        self.assertTrue(all(mode=='thumb'for _,mode in keys))
        (out/(name+'_dispatch.c')).write_text(fixtures.dispatch(name,keys))
        for suffix in('.c','.h'):(out/(name+suffix)).write_text('/* authored compiled output */')

    def test_batch_overlapping_windows_deduplicate_without_rewriting_parent(self):
        self.duplicate('copy_cpu1_77')
        before={p.name:p.read_bytes()for p in self.f.pkg.iterdir()if p.is_file()}
        plan,selected,missing=cpu1.batch_plan(self.f.pkg,self.f.meta,32)
        self.assertEqual(plan['selected_entries'],3);self.assertEqual(plan['selected_windows'],1)
        with patch.object(cpu1.subprocess,'run',side_effect=self.batch_compiler):result=cpu1.prepare_batch(self.args)
        self.assertEqual(result['added_dispatch_entries'],3)
        self.assertEqual(result['resolved_input_targets'],1)
        self.assertEqual(result['missing_targets_after'],0)
        for name,data in before.items():self.assertEqual((self.f.pkg/name).read_bytes(),data)

    def test_batch_keeps_disjoint_evidenced_slices_as_separate_images(self):
        f=self.f;data=self.original[32:64]
        f.meta['extra_banks'][-1]['size']=32;(f.pkg/(self.name+'.bin')).write_bytes(data)
        f.make_config(self.name,self.name+'.toml',1,self.runtime,data,{(self.runtime,'thumb'),(self.runtime+8,'thumb')})
        self.duplicate('copy_cpu1_77',offset=96,runtime_offset=64,size=32)
        plan,selected,missing=cpu1.batch_plan(f.pkg,f.meta,32)
        self.assertEqual(plan['selected_entries'],6);self.assertEqual(plan['selected_windows'],2)
        self.assertEqual([len(row['raw'])for row in selected],[32,32])
        with patch.object(cpu1.subprocess,'run',side_effect=self.batch_compiler):result=cpu1.prepare_batch(self.args)
        self.assertEqual(result['added_dispatch_entries'],6)
        m=json.loads((self.args.out/'preparation.json').read_text())
        self.assertEqual([b['size']for b in m['extra_banks'][-2:]],[32,32])

    def test_batch_budget_never_splits_a_block_or_writes_during_plan(self):
        plan,selected,missing=cpu1.batch_plan(self.f.pkg,self.f.meta,2)
        self.assertEqual(plan['selected_entries'],0)
        self.args.plan_only=True;result=cpu1.prepare_batch(self.args)
        self.assertEqual(result['selected_entries'],3);self.assertFalse(self.args.out.exists())

    def test_explicit_source_version_mismatch_rejects_before_generation(self):
        self.f.meta['extra_banks'][-1].update(source_kind='loader_image_copy',source_image=0,
                                            source_sha256=hashlib.sha256(self.original).hexdigest(),
                                            copy_sha256=hashlib.sha256(self.original[32:96]).hexdigest())
        with self.assertRaisesRegex(ValueError,'source/version identity'):cpu1.batch_plan(self.f.pkg,self.f.meta)

    def test_zero_relocation_cannot_duplicate_resident_identity(self):
        self.f.meta['extra_banks'][-1]['runtime_start']=self.f.meta['extra_banks'][-1]['source_start']
        with self.assertRaisesRegex(ValueError,'use the resident image route'):
            cpu1.verified_inputs(self.f.pkg,self.f.meta)


if __name__=='__main__':unittest.main()
