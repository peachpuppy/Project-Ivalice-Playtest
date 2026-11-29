"""Fictional positive caller banks and a replayed, independently reviewed factory."""
from pathlib import Path
from types import SimpleNamespace
import hashlib
import json
import os
import struct
import tempfile
import unittest

import test_arm9_r2_callbacks as fixture
import test_arm9_inline_switch_inventory as typed
import prepare_private_inline_switch_batch as batch
import prepare_private_r2_callback_roots as review
import static_r2_factory_callbacks as factory


BASE, CALLEE = fixture.BASE, fixture.CALLEE
HERE = Path(__file__).parent/'fixtures'/'r2-factory-argument-v1'


def payload():
    raw = bytearray(128)
    # The deliberately different registers exercise each extended ordinary effect.
    ops = [0xe59f2038, 0xe0871001, 0xe2844902, 0xe1d163dc, 0xe5c46033,
           0xe590c008, 0xe3a05001, 0xe58dc008, 0xeb000000 | (((CALLEE-BASE-40)//4) & 0xffffff),
           0xe12fff1e]
    struct.pack_into('<10I',raw,0,*ops)
    struct.pack_into('<I',raw,64,BASE+108)
    struct.pack_into('<I',raw,108,0xe12fff1e)
    return bytes(raw)


def write(path, data):
    path.write_text(json.dumps(data))


class FactoryCallbacks(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.parent = self.root/'previous'
        self.package = self.root/'current'
        self.parent.mkdir()
        self.package.mkdir()
        original,raw,source,dispatch,starts,contract,image,load = fixture.inputs()
        self.image = image
        self.meta = dict(images=[dict(load=load,bytes=len(image),cpu=0)],extra_banks=[])
        for package in (self.parent,self.package):
            (package/'image0.bin').write_bytes(image)
        self.original = self.add(self.parent,original,raw,source,dispatch)
        write(self.parent/'preparation.json',dict(self.meta,extra_banks=[self.original]))
        identity = fixture.r2.identity(self.original)
        independent = dict(schema='ivalice-r2-object-callback-review-v1',status='STATIC_REVIEWED_NOT_NEW_CALLBACK_EXECUTION',
                           resident_load=load,resident_sha256=hashlib.sha256(image).hexdigest(),callee=CALLEE,
                           callback_register=2,record_callback_offset=0,
                           ranges=[dict(start=load,size=4,sha256=hashlib.sha256(image[:4]).hexdigest())])
        self.review = self.parent/'review.json'
        write(self.review,independent)
        req = dict(bank=self.original['id'],identity=identity,contract=contract,reached_entries=[dict(address=BASE,mode='arm')],
                   independent_review=str(self.review),independent_review_sha256=hashlib.sha256(self.review.read_bytes()).hexdigest())
        request = self.parent/'request.json'
        write(request,req)
        proven = review.reproduce(self.parent,req,self.root)
        self.anchor = 'copy_cpu0_5'
        seeds = {(row['address'],row['mode']) for row in proven['typed_seeds']}
        self.assertEqual(seeds,{(BASE+96,'arm')})
        typed.InventoryTests.write(SimpleNamespace(package=self.package),self.anchor,raw,BASE,seeds,'')
        path = self.package/'r2-callback-roots.json'
        write(path,dict(schema='ivalice-reviewed-r2-callback-roots-v1',bank=self.anchor,identity=identity,parent=str(self.parent),
                        parent_preparation_sha256=hashlib.sha256((self.parent/'preparation.json').read_bytes()).hexdigest(),
                        request_path=str(request),request_sha256=hashlib.sha256(request.read_bytes()).hexdigest(),request=req,
                        review_sha256=req['independent_review_sha256'],plan=proven,plan_sha256=batch.digest(proven),
                        typed_seeds=proven['typed_seeds'],added_dispatch_entries=len(seeds)))
        self.meta['extra_banks'].append(dict(self.original,id=self.anchor,entry_count=1,evidence=str(path),
                                             root_evidence_kind='reviewed_r2_callback_cfg_entry'))
        self.raw = payload()
        self.source,self.dispatch = [(HERE/('caller'+ext)).read_text() for ext in ('.c','_dispatch.c')]
        source_bank = dict(self.original,id='copy_cpu0_6',overlay_id=12,overlay_table_index=12,file_id=12,
                           overlay_sha256=hashlib.sha256(self.raw).hexdigest())
        self.bank = self.add(self.package,source_bank,self.raw,self.source,self.dispatch)
        self.meta['extra_banks'].append(self.bank)
        write(self.package/'preparation.json',self.meta)

    def add(self, package, bank, raw, source, dispatch):
        name = bank['id']
        n = len(batch.inventory._dispatch('copy_cpu0_4',dispatch,raw,BASE))
        ident = fixture.r2.identity(bank)
        roots = [dict(ident,address=BASE,mode='arm')]
        report = package/(name+'-loader.json')
        write(report,dict(schema='ivalice-static-overlay-loader-roots-v2',roots=roots,
                          resident_sha256=hashlib.sha256(self.image).hexdigest()))
        (package/(name+'.bin')).write_bytes(raw)
        for ext,data in (('.c',source),('_dispatch.c',dispatch)):
            (package/(name+ext)).write_text(data.replace('copy_cpu0_4',name))
        batch.rooted.write_config(package/(name+'.toml'),name,ident,raw,roots)
        return dict(bank,entry_count=n,evidence=str(report))

    def plan(self):
        return batch.plan(self.package,self.meta,self.root,case_pattern='r2_factory_arguments',callback_anchor_bank=self.anchor)

    def test_anchored_effects_and_retained_child(self):
        result,(proof,),digest = self.plan()
        self.assertTrue(result['novelty_complete'])
        self.assertEqual(proof['novel_case_roots'],[dict(address=BASE+108,mode='arm')])
        self.assertEqual(proof['execution'],'UNOBSERVED')
        child = self.root/'child'
        child.mkdir()
        name = 'copy_cpu0_7'
        typed.InventoryTests.write(SimpleNamespace(package=child),name,self.raw,BASE,{(BASE+108,'arm')},'')
        context = batch.inventory._context(child,name,self.raw,BASE,1)
        bank = dict(self.bank,id=name,entry_count=1,root_evidence_kind='static_field_callback_cfg_entry')
        entry = dict(id=name,identity=fixture.r2.identity(bank),case_seed_proof=proof,
                     typed_seeds=proof['novel_case_roots'],added_dispatch_entries=1)
        report = dict(schema='ivalice-inline-switch-batch-v1',case_pattern='r2_factory_arguments',callback_anchor_bank=self.anchor,
                      parent=str(self.package),parent_preparation_sha256=hashlib.sha256((self.package/'preparation.json').read_bytes()).hexdigest(),
                      plan_sha256=digest,groups=[entry])
        def replay():
            batch.inventory._root_proof(context,bank,report,child,self.root,self.image,self.meta)
        replay()
        proof['sites'][0]['pointer'] += 4
        with self.assertRaisesRegex(ValueError,'case proof differs'):
            replay()

    def test_effects_cannot_change_destination_or_fake_stores(self):
        name = self.bank['id']
        path = self.package/(name+'.c')
        initial = path.read_text()
        for before,after in [('g_cpu.R[1] = _r_02018004','g_cpu.R[2] = _r_02018004'),
                             ('bus_read_u8(_ea_0201800C)','bus_read_u32(_ea_0201800C)'),
                             ('bus_write_u8(_ea_02018010','bus_write_u8(4 + _ea_02018010'),
                             ('L_02018020:', 'g_cpu.R[2] = 0;\nL_02018020:')]:
            with self.subTest(before=before):
                self.assertIn(before,initial)
                path.write_text(initial.replace(before,after))
                self.assertEqual(self.plan()[1],[])
        path.write_text(initial)
        self.review.write_text('{}')
        with self.assertRaisesRegex(ValueError,'review bytes differ'):
            self.plan()

    @unittest.skipUnless(os.environ.get('IVALICE_CALLBACK_TEST_TRANSLATOR'),'explicit pinned translator required')
    def test_pinned_authored_translation(self):
        actual = fixture.emit(self.raw,(BASE,))
        self.assertEqual(tuple(text.rstrip("\n") for text in actual),
                         tuple(text.rstrip("\n") for text in (self.source,self.dispatch)))


if __name__ == '__main__':
    unittest.main()
