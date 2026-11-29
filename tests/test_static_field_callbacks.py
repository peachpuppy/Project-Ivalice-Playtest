"""Fictional resident setter, observed anchor, and two overlapping overlay versions."""
import hashlib
import json
from pathlib import Path
import shutil
import struct
import tempfile
from types import SimpleNamespace
import unittest

import test_arm9_inline_switch_inventory as synthetic
import test_arm9_move_switch_roots as overlay
import prepare_private_inline_switch_batch as batch
import static_field_callbacks as cases


HERE = Path(__file__).parent/'fixtures'/'arm9-field-callback-v1'
LOAD, SETTER, CONSUMER = 0x02001000, 0x02001020, 0x02001040
BASE = overlay.BASE
TARGET = BASE+32


def write(path,value):
    path.write_text(json.dumps(value))


class FieldCallbacks(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.package = self.root/'prepared'
        self.package.mkdir()
        self.image = bytearray(128)
        struct.pack_into('<2I',self.image,32,0xe5801048,0xe12fff1e)
        struct.pack_into('<5I',self.image,64,0xe5991048,0xe3510000,0x0a000001,0xe1a00009,0xe12fff31)
        self.raw = struct.pack('<12I',0xe59f1008,0xe1a0000a,0xeb000000|(((SETTER-BASE-16)//4)&0xffffff),
                               0xe12fff1e,TARGET,0,0,0,0xe12fff1e,0,0,0)
        (self.package/'image0.bin').write_bytes(self.image)
        for suffix in ('.c','_dispatch.c'):
            shutil.copyfile(HERE/('authored_cpu0'+suffix), self.package/('authored_cpu0'+suffix))
        self.meta = dict(images=[dict(cpu=0,load=LOAD,bytes=len(self.image))],extra_banks=[])
        source,table = overlay.read_fixture(HERE)
        for k in (0,1):
            name = f'copy_cpu0_{k}'
            n = len(batch.inventory._dispatch(overlay.NAME,table,self.raw,BASE))
            b = dict(overlay.bank(self.raw,n),id=name,overlay_id=10+k,overlay_table_index=10+k,file_id=10+k)
            overlay.rooted.write_config(self.package/(name+'.toml'),name,b,self.raw,[dict(address=BASE,mode='arm')])
            (self.package/(name+'.bin')).write_bytes(self.raw)
            for suffix,body in [('.c',source),('_dispatch.c',table)]:
                (self.package/(name+suffix)).write_text(body.replace(overlay.NAME,name))
            ident = {k:b[k] for k in batch.inventory.IDENTITY}
            path = self.package/(name+'-proof.json')
            write(path,dict(schema='ivalice-static-overlay-loader-roots-v2',
                            resident_sha256=hashlib.sha256(self.image).hexdigest(),
                            roots=[dict(ident,address=BASE,mode='arm')]))
            b['evidence'] = str(path)
            self.meta['extra_banks'].append(b)
        name = 'copy_cpu0_2'
        self.anchor = name
        b = dict(self.meta['extra_banks'][0], id=name,root_evidence_kind='observed_frontier_cfg_entry',entry_count=1)
        synthetic.InventoryTests.write(SimpleNamespace(package=self.package),name,self.raw,BASE,{(TARGET,'arm')},'')
        self.meta['extra_banks'].append(b)
        parent = self.root/'observed-parent'
        run = parent/'run-01'
        run.mkdir(parents=True)
        (parent/'image0.bin').write_bytes(self.image)
        self.log = run/'stderr.log'
        off = TARGET-BASE
        hashes = [batch.inventory.overlay.fnv32(self.raw[off:off+size]) for size in (4,8,16)]
        prefix = dict(pc=TARGET,thumb=0,size=16,hashes=hashes)
        write(run/'process.json',dict(status='RETURNED',exit=86))
        self.log.write_text('native copy prefix hashes=%x,%x,%x\nnative copy mapping unresolved available=16\n'
                            'DEV_BOOT_STOP reason=missing native code cpu=0 pc=%08x mode=ARM\n'%(*hashes,TARGET)
                            +''.join(f'recent cpu=0 pc={pc:08x} mode=ARM\n' for pc in range(CONSUMER,CONSUMER+20,4)))
        ident = {k:b[k] for k in batch.inventory.IDENTITY}
        obs = self.package/'frontier.json'
        write(obs,dict(ident,observation_kind='live_frontier_prefix',origin_run=str(run),frontier_prefix=prefix))
        proof = self.package/'observation-root.json'
        write(proof,dict(schema='ivalice-observed-overlay-root-v1',identity=ident,parent=str(parent),origin_run=str(run),
                         evidence=str(obs),root=dict(address=TARGET,mode='arm'),typed_seeds=[dict(address=TARGET,mode='arm')],
                         added_dispatch_entries=1))
        b['evidence'] = str(proof)

    def plan(self):
        write(self.package/'preparation.json',self.meta)
        return batch.plan(self.package,self.meta,self.root,case_pattern='r1_callback_field',callback_anchor_bank=self.anchor)

    def test_exact_family_and_retained_replay(self):
        result,(group,),fingerprint = self.plan()
        self.assertTrue(result['novelty_complete'])
        self.assertEqual(group['identity']['overlay_id'],11)
        self.assertEqual(group['execution'],'UNOBSERVED')
        self.assertEqual(group['registration_banks'],['copy_cpu0_1'])
        self.assertEqual(group['family_anchor']['observed_target'],TARGET)
        self.assertEqual((group['family_anchor']['consumer'],group['family_anchor']['setter']),(CONSUMER,SETTER))
        self.assertEqual(group['novel_case_roots'],[dict(address=TARGET,mode='arm')])
        self.assertEqual([group['sites'][0][k] for k in ('load','object_move','call','literal_slot')],[BASE,BASE+4,BASE+8,BASE+16])
        result_dir = self.root/'child'
        result_dir.mkdir()
        name = 'copy_cpu0_3'
        bank = dict(self.meta['extra_banks'][1],id=name,entry_count=1,root_evidence_kind='static_field_callback_cfg_entry')
        synthetic.InventoryTests.write(SimpleNamespace(package=result_dir),name,self.raw,BASE,{(TARGET,'arm')},'')
        ctx = batch.inventory._context(result_dir,name,self.raw,BASE,1)
        ident = {k:bank[k] for k in batch.inventory.IDENTITY}
        report = dict(schema='ivalice-inline-switch-batch-v1',parent=str(self.package),
                      case_pattern='r1_callback_field',callback_anchor_bank=self.anchor,plan_sha256=fingerprint,
                      parent_preparation_sha256=hashlib.sha256((self.package/'preparation.json').read_bytes()).hexdigest(),
                      groups=[dict(id=name,identity=ident,case_seed_proof=group,
                                   typed_seeds=group['novel_case_roots'],added_dispatch_entries=1)])
        def replay():
            batch.inventory._root_proof(ctx,bank,report,result_dir,self.root,self.image,self.meta)
        replay()
        group['sites'][0]['object_register'] += 1
        with self.assertRaisesRegex(ValueError,'case proof differs'):
            replay()

    def test_requires_actual_trace_and_matching_origin(self):
        self.anchor = 'copy_cpu0_1'
        with self.assertRaisesRegex(ValueError,'observed callback anchor'):
            self.plan()
        self.anchor = 'copy_cpu0_2'
        self.meta['extra_banks'][0]['root_evidence_kind']=None
        with self.assertRaisesRegex(ValueError,'writer'):
            self.plan()
        self.meta['extra_banks'][0]['root_evidence_kind']='static_loader_direct_entry'
        self.log.write_text(self.log.read_text().replace(f'pc={CONSUMER+4:08x}',f'pc={CONSUMER+8:08x}'))
        with self.assertRaisesRegex(ValueError,'transfer differs'):
            self.plan()

    def test_wrong_setter_emission_and_missing_registration(self):
        path = self.package/'authored_cpu0.c'
        text = path.read_text()
        path.write_text(text.replace('g_cpu.R[1], 4u','g_cpu.R[2], 4u'))
        with self.assertRaisesRegex(ValueError,'setter emission'):
            self.plan()
        path.write_text(text)
        table = self.package/'authored_cpu0_dispatch.c'
        old = table.read_text()
        table.write_text(old.replace('0x48u,0x10u','0x44u,0x10u'))
        with self.assertRaisesRegex(ValueError,'validation bytes'):
            self.plan()
        table.write_text(old)
        sibling = self.meta['extra_banks'][1]
        self.meta['extra_banks'].append(dict(sibling,id='copy_cpu0_8',root_evidence_kind=None))
        result,groups,_ = self.plan()
        self.assertFalse(result['novelty_complete'])
        self.assertEqual(groups,[])

    def test_unrooted_or_mutated_caller_rejected(self):
        sibling = self.meta['extra_banks'][1]
        sibling['root_evidence_kind'] = None
        self.assertEqual(self.plan()[1],[])
        sibling['root_evidence_kind'] = 'static_loader_direct_entry'
        path = self.package/'copy_cpu0_1.c'
        code = path.read_text()
        needle = f'_rm_{BASE+4:08X} = g_cpu.R[10]'
        self.assertIn(needle,code)
        path.write_text(code.replace(needle,needle.replace('[10]','[11]')))
        self.assertEqual(self.plan()[1],[])
        for index,word in [(0,0xe59f2008),(0,0xe59f1000),(4,0xe1a0100a),(8,0xea000000),
                           (16,BASE+16),(16,BASE+4),(16,TARGET+1),(16,BASE+len(self.raw))]:
            data = bytearray(self.raw)
            struct.pack_into('<I',data,index,word)
            with self.subTest(offset=index,word=word):
                self.assertEqual(list(cases._windows(data,BASE,self.image,LOAD)),[])


if __name__=='__main__':
    unittest.main()
