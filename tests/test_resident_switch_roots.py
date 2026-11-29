"""Small authored images and emitted-effect fixtures; no private data or game."""
from pathlib import Path
import struct
import sys
import unittest
from types import SimpleNamespace
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import resident_switch_roots as switch

BASE=0x02000000
PC=BASE+32
LITERAL=BASE+128
TABLE=BASE+160
DEFAULT=BASE+96


def fixture(split=False,negative_literal=False):
    raw=bytearray(512)
    literal=LITERAL if not negative_literal else BASE+16
    off=literal-(PC+8+8)
    words=[0xe3500002,0x8a000000|(((DEFAULT-(PC+4+8))//4)&0xffffff),
           (0xe59f1000 if off>=0 else 0xe51f1000)|abs(off),0xe7912100,0xe12fff12]
    for index,word in enumerate(words):struct.pack_into('<I',raw,PC-BASE+index*4,word)
    struct.pack_into('<I',raw,literal-BASE,TABLE)
    struct.pack_into('<3I',raw,TABLE-BASE,BASE+256,BASE+301,BASE+256)
    # Authored defined return instructions at candidate addresses.
    struct.pack_into('<I',raw,256,0xe12fff1e)
    struct.pack_into('<H',raw,300,0x4770)
    known={(PC+i*4,'arm') for i in range(5)}|{(DEFAULT,'arm')}
    ops=['cmps','bhi','ldr','ldr','bx'];bodies=[]
    for index,op in enumerate(ops):
        at=PC+index*4;h=f'{at:08X}'
        pre=f'g_cpu.R[15] = 0x{h}u;\nif (runtime_should_yield()) return;\n'
        if index==0:
            effect=f'uint32_t _rn_{h} = g_cpu.R[0]; uint32_t _r_{h}; _r_{h} = _rn_{h} - 0x00000002u; arm_set_nzcv_sub(_rn_{h}, 0x00000002u, _r_{h});'
        elif index==1:
            effect=f'if (arm_cond_passes_i(0x8u)) {{ static NdsLinkSlot _lnk_{at:08X}_b = {{0, 0u, 0x{DEFAULT:08X}u, 0}}; runtime_link_branch(&_lnk_{at:08X}_b); }}'
        elif index==2:
            effect=f'uint32_t _base_{h} = 0x{at+8:08X}u; uint32_t _off_{h}; _off_{h} = 0x{abs(off):08X}u; uint32_t _ea_{h} = _base_{h} {"+" if off>=0 else "-"} _off_{h}; uint32_t _v_{h} = bus_read_u32(_ea_{h} & ~3u); g_cpu.R[1] = _v_{h};'
        elif index==3:
            effect=f'uint32_t _base_{h} = g_cpu.R[1]; uint32_t _morm_{h} = g_cpu.R[0]; uint32_t _off_{h}; _off_{h} = _morm_{h} << 2; uint32_t _ea_{h} = _base_{h} + _off_{h}; uint32_t _v_{h} = bus_read_u32(_ea_{h} & ~3u); g_cpu.R[2] = _v_{h};'
        else:
            effect=f'uint32_t _bxt_{h} = g_cpu.R[2]; runtime_dispatch_with_exchange(_bxt_{h}); return;'
        block=f'L_{h}:\n    /* {h}  {h.lower()} A {op} authored */\n'+pre+effect+'\n'
        if split:block=f'/* 0x{at:08X}  mode=arm  end=0x{at+4:08X}  branches=0 */\nvoid instruction_{index}(void) {{\n'+block+'}\n'
        bodies.append(block)
    code=''.join(bodies)
    if not split:code=f'/* 0x{PC:08X}  mode=arm  end=0x{PC+20:08X}  branches=1 */\nvoid dispatch(void) {{\n'+code+'}\n'
    return raw,known,{'resident':code}


def discover(raw,known,sources,**kwargs):
    return switch.collect_resident_switch_roots(sources,known,bytes(raw),BASE,**kwargs)


class SwitchTests(unittest.TestCase):
    def test_exact_unsigned_switch_and_unique_isa_targets(self):
        raw,known,sources=fixture();frozen=bytes(raw)
        result=discover(raw,known,sources)
        self.assertEqual([(r['address'],r['mode']) for r in result['roots']],[(BASE+256,'arm'),(BASE+300,'thumb')])
        self.assertEqual(len(result['accepted_switches']),1)
        self.assertEqual(result['accepted_switches'][0]['count'],3)
        self.assertEqual(len(result['roots'][0]['references']),2)
        self.assertEqual(bytes(raw),frozen)
        self.assertTrue(result['candidate_only'])

    def test_split_emitted_entries_and_negative_pc_literal(self):
        for split,negative in ((True,False),(False,True),(True,True)):
            with self.subTest(split=split,negative=negative):
                self.assertEqual(discover(*fixture(split,negative))['missing_unique_targets'],2)

    def test_raw_data_and_registered_keys_without_emitted_entry_are_not_roots(self):
        raw,known,sources=fixture()
        self.assertEqual(discover(raw,known,{})['roots'],[])
        self.assertEqual(discover(raw,known,{'data':'/* '+sources['resident']+' */'})['roots'],[])
        sources['resident']=sources['resident'].replace('void dispatch(void)','void absent(void)',1).replace('mode=arm','mode=thumb',1)
        self.assertEqual(discover(raw,known,sources)['roots'],[])

    def test_inverted_signed_or_nonadjacent_guard_rejected(self):
        for word in (0x9a00000d,0xca00000d,0x2a00000d,0x8b00000d,0xea00000d):
            raw,known,sources=fixture();struct.pack_into('<I',raw,PC-BASE+4,word)
            with self.subTest(word=hex(word)):self.assertEqual(discover(raw,known,sources)['roots'],[])
        raw,known,sources=fixture();struct.pack_into('<I',raw,PC-BASE+4,0xe1a00000)
        self.assertEqual(discover(raw,known,sources)['roots'],[])

    def test_index_base_target_no_clobber_shift_and_addressing(self):
        bad_words=[(8,0xe59f0000|80),(12,0xe7912101),(12,0xe7922100),(12,0xe7912080),
                   (12,0xe7112100),(12,0xe7b12100),(12,0xe7d12100),(16,0xe12fff13),
                   (16,0xe1a0f002),(8,0x159f1050),(12,0x17912100)]
        for off,word in bad_words:
            raw,known,sources=fixture();struct.pack_into('<I',raw,PC-BASE+off,word)
            with self.subTest(off=off,word=hex(word)):self.assertEqual(discover(raw,known,sources)['roots'],[])

    def test_literal_table_bounds_alignment_and_code_data_disjointness(self):
        for pointer in (BASE-4,BASE+510,BASE+160+2,PC, LITERAL,0xffffffff):
            raw,known,sources=fixture();struct.pack_into('<I',raw,LITERAL-BASE,pointer)
            with self.subTest(pointer=pointer):self.assertEqual(discover(raw,known,sources)['roots'],[])
        raw,known,sources=fixture();struct.pack_into('<I',raw,PC-BASE+8,0xe59f1fff)
        self.assertEqual(discover(raw,known,sources)['roots'],[])

    def test_invalid_pointer_or_data_target_rejects_entire_table(self):
        for pointer in (0,BASE-4,BASE+512,BASE+258,TABLE,TABLE|1,LITERAL,LITERAL|1,0xffffffff):
            raw,known,sources=fixture();struct.pack_into('<I',raw,TABLE-BASE+4,pointer)
            with self.subTest(pointer=pointer):
                result=discover(raw,known,sources)
                self.assertEqual(result['roots'],[])
                self.assertEqual(result['accepted_switches'],[])

    def test_missing_positive_instruction_or_default_evidence(self):
        for address in [PC,PC+4,PC+8,PC+12,PC+16,DEFAULT]:
            raw,known,sources=fixture();known.remove((address,'arm'))
            with self.subTest(address=address):self.assertEqual(discover(raw,known,sources)['roots'],[])
        raw,known,sources=fixture();sources['resident']=sources['resident'].replace(f'L_{PC+8:08X}:',f'L_{PC+8:08X}_missing:')
        self.assertEqual(discover(raw,known,sources)['roots'],[])

    def test_emitted_guard_direction_index_clobber_or_wrong_effect_rejects(self):
        raw,known,original=fixture()
        for text in (original['resident'].replace('arm_cond_passes_i(0x8u)','arm_cond_passes_i(0x9u)'),
                     original['resident'].replace('<< 2','<< 1'),
                     original['resident'].replace(f'L_{PC+8:08X}:',f'g_cpu.R[0] = 7u;\nL_{PC+8:08X}:'),
                     original['resident'].replace('arm_set_nzcv_sub','unrecognized_sub')):
            self.assertEqual(discover(raw,known,{'bad':text})['roots'],[])

    def test_rotated_immediate_bound_and_count_limit(self):
        raw,known,sources=fixture()
        # ROR(8,2) ==2, so this is the same maximum encoded differently.
        struct.pack_into('<I',raw,PC-BASE,0xe3500108)
        self.assertEqual(discover(raw,known,sources)['missing_unique_targets'],2)
        self.assertEqual(discover(raw,known,sources,max_entries=2)['roots'],[])
        for kwargs in ({'max_entries':0},{'max_entries':1025},{'max_sites':0}):
            with self.assertRaises(ValueError):discover(raw,known,sources,**kwargs)
        with self.assertRaises(ValueError):switch.collect_resident_switch_roots(sources,known,raw,BASE+2)

    def test_registered_modes_baseline_and_distinct_source_provenance(self):
        raw,known,sources=fixture();known.add((BASE+256,'thumb'))
        result=switch.collect_resident_switch_roots({'a':sources['resident'],'b':sources['resident']},known,raw,BASE,{(BASE+300,'thumb')})
        self.assertEqual(result['missing_unique_targets'],2)
        self.assertEqual(result['newly_missing_targets'],[dict(address=BASE+256,mode='arm')])
        self.assertEqual(result['overlap_with_supplied_roots'],[dict(address=BASE+300,mode='thumb')])
        self.assertEqual({s['bank'] for s in result['accepted_switches'][0]['sources']},{'a','b'})
        changed=bytearray(raw);changed[-1]^=1
        self.assertNotEqual(discover(changed,known,sources)['image']['source_sha256'],result['image']['source_sha256'])


    def test_overlay_and_relocated_sources_are_excluded_by_bound_wrapper(self):
        raw,known,sources=fixture()
        meta={'images':[{'load':BASE}], 'extra_banks':[
            {'id':'copy_cpu0_0','cpu':0,'source_kind':'resident_initial_image'},
            {'id':'copy_cpu0_1','cpu':0,'source_kind':'owned_rom_overlay'},
            {'id':'copy_cpu0_2','cpu':0,'source_kind':'loader_image_copy'},
            {'id':'copy_cpu1_3','cpu':1,'source_kind':'resident_initial_image'}]}
        class AuthoredPackage:
            def __truediv__(self,name):
                if name not in ('authored_cpu0.c','copy_cpu0_0.c'):
                    raise AssertionError('excluded source was read: '+name)
                return SimpleNamespace(read_text=lambda:sources['resident'])
        with patch.object(switch.links.region,'existing_keys',return_value=(known,raw)):
            result=switch.inspect_resident_switch_roots(AuthoredPackage(),meta)
        self.assertEqual({r['bank'] for r in result['accepted_switches'][0]['sources']},{'authored_cpu0','copy_cpu0_0'})

    def test_external_default_remains_invalid_even_with_a_forged_key(self):
        raw,known,sources=fixture()
        external=BASE+512
        word=0x8a000000|(((external-(PC+12))//4)&0xffffff)
        struct.pack_into('<I',raw,PC-BASE+4,word);known.add((external,'arm'))
        self.assertEqual(discover(raw,known,sources)['roots'],[])

    def test_same_canonical_address_keeps_arm_and_thumb_identity(self):
        raw,known,sources=fixture();struct.pack_into('<3I',raw,TABLE-BASE,BASE+256,BASE+257,BASE+256)
        roots=discover(raw,known,sources)['roots']
        self.assertEqual([(r['address'],r['mode']) for r in roots],[(BASE+256,'arm'),(BASE+256,'thumb')])


    def test_cross_table_data_is_excluded_and_site_budget_is_reported(self):
        raw,known,sources=fixture()
        with patch.dict(globals(),{'PC':BASE+64,'LITERAL':BASE+220,'TABLE':BASE+240,'DEFAULT':BASE+112}):
            second,second_known,second_sources=fixture()
        for a,b in ((64,84),(220,224),(240,252)): raw[a:b]=second[a:b]
        known|=second_known
        sources['resident']+=second_sources['resident'].replace('void dispatch(','void dispatch_second(')
        limited=discover(raw,known,sources,max_sites=1)
        self.assertTrue(limited['site_limit_reached'])
        self.assertEqual(len(limited['accepted_switches']),1)
        struct.pack_into('<I',raw,TABLE-BASE,BASE+220)
        result=discover(raw,known,sources)
        self.assertEqual([r['guard'] for r in result['accepted_switches']],[BASE+64])
        self.assertNotIn(BASE+220,[r['address'] for r in result['roots']])

    def test_guard_must_be_a_positive_function_entry(self):
        raw,known,sources=fixture()
        text=sources['resident'].replace(f'/* 0x{PC:08X}  mode=arm',f'/* 0x{PC-4:08X}  mode=arm',1)
        self.assertEqual(discover(raw,known,{'not_guard_entry':text})['roots'],[])
        _,_,split=fixture(split=True)
        cut=split['resident'].index(f'/* 0x{PC+12:08X}  mode=arm')
        self.assertEqual(discover(raw,known,{'a':split['resident'][:cut],
                                            'b':split['resident'][cut:]})['roots'],[])


if __name__=='__main__':unittest.main()
