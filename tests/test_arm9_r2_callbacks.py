"""Authored overlay and captured pinned translation. No private inputs."""
import hashlib
from functools import lru_cache
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import arm9_r2_callbacks as r2

BASE = 0x02018000
CALLEE = BASE-0x1000
RESIDENT = bytes(256)
FIXTURES = Path(__file__).resolve().parent/'fixtures'


def basic_raw(pointer):
    raw = bytearray(128)
    ops = [0xe1a00004, 0xe59f2034, 0xe28d0010, 0xe3a01020, 0xe1a03005, 0xe5943000,
           0xeb000000 | (((CALLEE-(BASE+32))//4)&0xffffff), 0xe12fff1e]
    struct.pack_into('<8I', raw, 0, *ops)
    struct.pack_into('<I', raw, 64, pointer)
    struct.pack_into('<I', raw, 96, 0xe12fff1e)
    return bytes(raw)


def emit(raw, starts):
    import prepare_private_overlay_roots as prep
    exe=Path(os.environ['IVALICE_CALLBACK_TEST_TRANSLATOR'])
    if hashlib.sha256(exe.read_bytes()).hexdigest()!=r2.links.region.PIN_SHA256:
        raise ValueError('project-pinned translator required')
    name='copy_cpu0_4'
    with tempfile.TemporaryDirectory() as temp:
        dest=Path(temp)
        (dest/'input.bin').write_bytes(raw)
        prep.write_config(dest/'input.toml',name,dict(runtime_start=BASE),raw,
                          [dict(address=a,mode='arm') for a in starts])
        subprocess.run([str(exe),'--config',str(dest/'input.toml'),'--bin',str(dest/'input.bin'),
                        '--out',str(dest),'--bank',name,'--validate-live-bytes','--inline-leaf-max-insns','0'],
                       check=True,timeout=20,capture_output=True,env=dict(os.environ,NDSRECOMP_NO_RELOC_SCAN='1'))
        return (dest/(name+'.c')).read_text(), (dest/(name+'_dispatch.c')).read_text()


@lru_cache(maxsize=2)
def fixture_source(label, raw, starts):
    if os.environ.get('IVALICE_CALLBACK_TEST_TRANSLATOR'):
        return emit(raw, starts)
    if (FIXTURES/(label+'.c')).is_file():
        return (FIXTURES/(label+'.c')).read_text(), (FIXTURES/(label+'_dispatch.c')).read_text()
    raise unittest.SkipTest('explicit project-pinned translator or staged authored capture required')


def inputs(pointer=BASE+96):
    raw=basic_raw(pointer)
    bank = dict(id='copy_cpu0_4', cpu=0, source_kind='owned_rom_overlay', overlay_table_index=2,
                overlay_id=8, file_id=5, runtime_start=BASE, size=len(raw), source_rom_offset=0x800,
                source_start=0x800, root_evidence_kind='static_loader_direct_entry',
                overlay_sha256=hashlib.sha256(raw).hexdigest(), entry_count=8)
    return [bank, bytes(raw), *fixture_source('r2',basic_raw(BASE+96),(BASE,)),
            [(BASE,'arm'), (BASE+4,'arm')], dict(kind=r2.CONTRACT, callee=CALLEE,
            resident_sha256=hashlib.sha256(RESIDENT).hexdigest()), RESIDENT, CALLEE]


class CallbackTests(unittest.TestCase):
    def test_locate_from_reached_rows_requires_an_unbroken_path_to_the_reviewed_bl(self):
        raw=basic_raw(BASE+96)
        reached={(BASE+i,'arm') for i in range(0,32,4)}
        self.assertEqual(r2.locate_reached_loads(raw,BASE,reached,CALLEE),[(BASE+4,'arm')])
        self.assertEqual(r2.locate_reached_loads(raw,BASE,reached-{(BASE+16,'arm')},CALLEE),[])
        self.assertEqual(r2.locate_reached_loads(raw,BASE,reached,CALLEE+4),[])

    def test_same_version_pruned_rows_need_both_guard_and_typed_registration(self):
        params=inputs()
        keys=r2.links.region.ext.dispatch_keys(params[3])
        gap={(BASE+12,'arm')}
        original=params[3]
        params[3],_=r2.links.region.ext.restrict_dispatch(original,params[0]['id'],keys-gap)
        params[0]['entry_count']=len(keys-gap)
        self.assertEqual(r2.plan(*params)['site_count'],0)
        other=dict(params[0],id='copy_cpu0_5',entry_count=1)
        tail,_=r2.links.region.ext.restrict_dispatch(original.replace('copy_cpu0_4','copy_cpu0_5'),other['id'],gap)
        fixed=r2.plan(*params,registration_tables=[(other,tail)],coverage_complete=True)
        self.assertEqual(fixed['typed_seeds'],[dict(address=BASE+96,mode='arm')])
        self.assertEqual(set(fixed['registration_sha256']),{params[0]['id'],other['id']})

    def test_package_binding_and_legacy_incomplete_novelty(self):
        import prepare_private_overlay_roots as prep
        bank,raw,source,dispatch,starts,contract,image,load=inputs()
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp).resolve()
            package=root/'package'
            package.mkdir()
            name=bank['id']
            report=package/'static-overlay-roots.json'
            bank.update(evidence=str(report))
            (package/(name+'.bin')).write_bytes(raw)
            (package/(name+'.c')).write_text(source)
            (package/(name+'_dispatch.c')).write_text(dispatch)
            roots=[dict(address=BASE,mode='arm',**r2.identity(bank))]
            prep.write_config(package/(name+'.toml'),name,bank,raw,roots)
            report.write_text(json.dumps(dict(schema='ivalice-static-overlay-loader-roots-v2',roots=roots,
                                              resident_sha256=contract['resident_sha256'])))
            (package/'image0.bin').write_bytes(image)
            meta=dict(images=[dict(cpu=0,bytes=len(image),load=load)],extra_banks=[bank])
            (package/'preparation.json').write_text(json.dumps(meta))
            args=(package,name,r2.identity(bank),starts,contract)
            result=r2.inspect(*args,private_root=root)
            self.assertEqual(result['novel_count'],1)
            legacy=dict(bank,id='copy_cpu0_7')
            del legacy['overlay_table_index']
            meta['extra_banks'].append(legacy)
            (package/'preparation.json').write_text(json.dumps(meta))
            result=r2.inspect(*args,private_root=root)
            self.assertIsNone(result['novel_count'])
            self.assertEqual(result['typed_seeds'],[])
            self.assertEqual(result['missing_from_supplied_banks'],1)
            with self.assertRaises(ValueError):
                r2.inspect(package,name,dict(r2.identity(bank),file_id=99),starts,contract,private_root=root)

    @unittest.skipUnless(os.environ.get('IVALICE_CALLBACK_TEST_TRANSLATOR'),'explicit pinned translator required')
    def test_pinned_negative_r2_literal_and_thumb_callback(self):
        params=inputs()
        raw=bytearray(128)
        struct.pack_into('<I',raw,8,BASE+99)
        entry=BASE+64
        struct.pack_into('<4I',raw,64,0xe51f2040,0xe3a01020,
                         0xeb000000 | (((CALLEE-entry-16)//4)&0xffffff), 0xe12fff1e)
        params[0].update(overlay_sha256=hashlib.sha256(raw).hexdigest())
        params[1:5]=[bytes(raw),*emit(raw,(entry,)),[(entry,'arm')]]
        params[0]['entry_count']=len(r2.links.region.ext.dispatch_keys(params[3]))
        site,=r2.plan(*params)['sites']
        self.assertEqual((site['literal_slot'],site['address'],site['mode']),(BASE+8,BASE+98,'thumb'))

    @unittest.skipUnless(os.environ.get('IVALICE_CALLBACK_TEST_TRANSLATOR'),'explicit pinned translator required')
    def test_fresh_pinned_translation_accepts_real_effects_rejects_clobbers_and_controlflow(self):
        for offset,word,expected in [(None,None,1),(8,0xe3a02000,0),(8,0xe48d0004,0),
                                    (8,0xe58c0004,0),(8,0xe1cd00f0,0),(8,0xeaffffff,0),
                                    (24,0x1b000000 | (((CALLEE-(BASE+32))//4)&0xffffff),0)]:
            with self.subTest(offset=offset,word=word):
                params=inputs()
                raw=bytearray(params[1])
                if word is not None:
                    struct.pack_into('<I',raw,offset,word)
                params[1]=bytes(raw)
                params[0]['overlay_sha256']=hashlib.sha256(raw).hexdigest()
                params[2:4]=emit(raw,(BASE,))
                params[0]['entry_count']=len(r2.links.region.ext.dispatch_keys(params[3]))
                self.assertEqual(r2.plan(*params)['site_count'],expected)

    @unittest.skipUnless(os.environ.get('IVALICE_CALLBACK_TEST_TRANSLATOR'),'explicit pinned translator required')
    def test_memory_setup_after_r2_uses_exact_registered_effects(self):
        # Fictional object layout and register allocation, independent of game inputs.
        def check(ops, *, target_callee=CALLEE, alter=None):
            raw = bytearray(160)
            words = [0xe59f2058, *ops]
            call_pc = BASE + len(words)*4
            words.extend([0xeb000000 | (((target_callee-call_pc-8)//4) & 0xffffff), 0xe12fff1e])
            struct.pack_into('<%dI' % len(words), raw, 0, *words)
            struct.pack_into('<I', raw, 96, BASE+128)
            struct.pack_into('<I', raw, 128, 0xe12fff1e)
            params = inputs()
            source, table = emit(bytes(raw), (BASE,))
            if alter:
                before, after = alter
                self.assertIn(before, source)
                source = source.replace(before, after)
            params[0].update(size=len(raw), overlay_sha256=hashlib.sha256(raw).hexdigest(),
                             entry_count=len(r2.links.region.ext.dispatch_keys(table)))
            params[1:5] = [bytes(raw), source, table, [(BASE, 'arm')]]
            return r2.plan(*params, coverage_complete=True)['typed_seeds']

        setup = [0xe5816014, 0xe5947000, 0xe5977000, 0xe5870020]
        self.assertEqual(check(setup), [dict(address=BASE+128, mode='arm')])
        self.assertEqual(check(setup, target_callee=CALLEE+4), [])
        self.assertEqual(check(setup, alter=('bus_write_u32(_ea_02018004 & ~3u,',
                                            'bus_write_u32(g_cpu.R[2],')), [])
        self.assertEqual(check(setup, alter=('g_cpu.R[7] = _v_02018008;',
                                            'g_cpu.R[2] = _v_02018008;')), [])
        for word in (0xe5942000, 0xe594f000, 0xe5b47000, 0xe4947004, 0x15947000,
                     0xe5a16014, 0xe4816014, 0x15816014, 0xe5c16014, 0xe7816004,
                     0xe58f6014, 0xe581f014, 0xe5826014, 0xe5816001, 0xe5816002,
                     0xe5a26010, 0xeb000004):
            with self.subTest(word=hex(word)):
                self.assertEqual(check([word]), [])

    def test_two_pinned_long_stack_setup_shapes(self):
        params=inputs()
        raw=bytearray(256)
        for entry, stores in ((0,8),(64,7)):
            ops=[0xe59f2000 | (160+4*(entry//64)-entry-8), 0xe28d3000]
            if entry==0:
                ops.append(0xe3a01e22)
            for i in range(stores):
                off=16+4*i
                op=(0xe58d0000 | off) if i%2==0 else (0xe1cd00b0 | ((off&0xf0)<<4) | (off&15))
                ops.append(op | ((i%7)<<12))
            if entry:
                ops.append(0xe3a01e22)
            call=BASE+entry+len(ops)*4
            ops.extend([0xeb000000 | (((CALLEE-call-8)//4)&0xffffff),0xe12fff1e])
            struct.pack_into('<%dI'%len(ops),raw,entry,*ops)
            struct.pack_into('<I',raw,160+4*(entry//64),BASE+192+4*(entry//64))
        params[0].update(size=len(raw),overlay_sha256=hashlib.sha256(raw).hexdigest(),entry_count=41)
        params[1:5]=[bytes(raw),*fixture_source('stack',bytes(raw),(BASE,BASE+64)),
                     [(BASE,'arm'),(BASE+64,'arm')]]
        result=r2.plan(*params,coverage_complete=True)
        self.assertEqual([(s['callsite']-BASE,s['address']-BASE,s['uses_stack_stores']) for s in result['sites']],
                         [(44,192,True),(104,196,True)])
        self.assertEqual(result['known_count'],2)
        self.assertTrue(all(len(s['proof_sha256'])==64 for s in result['sites']))
        params[2]=params[2].replace('bus_write_u16(_ea_02018010 & ~1u,','bus_write_u16(g_cpu.R[2],')
        self.assertEqual(r2.plan(*params)['site_count'],1)

    def test_pinned_rows_join_to_one_site_and_one_novel_target(self):
        result = r2.plan(*inputs(), coverage_complete=True)
        self.assertEqual((result['site_count'], result['target_count'], result['known_count'], result['novel_count']),
                         (1,1,0,1))
        site, = result['sites']
        self.assertEqual((site['literal_slot'], site['callsite'], site['address'], site['mode'], site['setup_rows']),
                         (BASE+64, BASE+24, BASE+96, 'arm', 4))
        self.assertEqual(site['reached_entries'], [BASE, BASE+4])
        self.assertIsNone(r2.plan(*inputs())['novel_count'])

    def test_modes_and_extent_come_from_loaded_word(self):
        for pointer, expected in [(BASE+1, [(BASE,'thumb')]), (BASE, [(BASE,'arm')]),
                                  (BASE+127, [(BASE+126,'thumb')]), (BASE+98, []), (BASE+129, []),
                                  (BASE+64, []), (BASE+65, []), (BASE-4, [])]:
            result = r2.plan(*inputs(pointer))
            self.assertEqual([(row['address'], row['mode']) for row in result['roots']], expected)
            if expected:
                self.assertEqual(result['known_count'], int(pointer == BASE))

    def test_no_scan_from_unreached_or_thumb_rows(self):
        params=inputs()
        for pc in (BASE+8, BASE+96):
            params[4]=[(pc,'arm')]
            self.assertEqual(r2.plan(*params)['site_count'], 0)
        params[4]=[(BASE+4,'thumb')]
        with self.assertRaises(ValueError):
            r2.plan(*params)

    def test_wrong_resident_or_overlay_identity_rejected(self):
        for index, field, value in [(0,'cpu',1), (0,'source_start',9), (0,'overlay_sha256','bad'),
                                    (0,'root_evidence_kind',None), (5,'resident_sha256','bad'),
                                    (5,'kind','other'), (5,'callee',BASE)]:
            params=inputs()
            params[index][field]=value
            with self.subTest(field=field), self.assertRaises(ValueError):
                r2.plan(*params)
        params=inputs()
        params[5]['callee']+=4
        self.assertEqual(r2.plan(*params)['site_count'],0)

    def test_exact_emitted_effect_and_function_ownership(self):
        for index, old, changed in [
            (2, 'g_cpu.R[2] = _v_02018004;', 'g_cpu.R[1] = _v_02018004;'),
            (2, 'g_cpu.R[3] = _r_02018010;', 'g_cpu.R[3] = _r_02018010; g_cpu.R[2]=0;'),
            (2, 'runtime_link_call(&_lnk_02018018_c);', '/* omitted */'),
            (3, '{0x02018010u, 0u, copy_cpu0_4_static_root_0', '{0x02018010u, 0u, other')]:
            params=inputs()
            self.assertIn(old,params[index])
            params[index]=params[index].replace(old,changed)
            self.assertEqual(r2.plan(*params)['site_count'],0)

    def test_changed_raw_instruction_or_unrelated_registration_rejected(self):
        params=inputs()
        raw=bytearray(params[1])
        struct.pack_into('<I',raw,8,0xe3a02000)
        params[1]=bytes(raw)
        params[0]['overlay_sha256']=hashlib.sha256(raw).hexdigest()
        with self.assertRaisesRegex(ValueError,'validation bytes'):
            r2.plan(*params)
        params=inputs()
        bank=dict(params[0], id='copy_cpu0_5', overlay_id=6)
        with self.assertRaisesRegex(ValueError,'same overlay identity'):
            r2.plan(*params, registration_tables=[(bank, params[3])])


if __name__ == '__main__':
    unittest.main()
