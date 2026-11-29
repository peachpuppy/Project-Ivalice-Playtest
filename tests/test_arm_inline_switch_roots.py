"""Authored guarded PC-write and inline branch cases; no original game data."""
from pathlib import Path
import struct
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import arm_inline_switch_roots as inline

BASE=0x02000000
PC=BASE+32


def fixture(register=0):
    raw=bytearray(256);struct.pack_into('<6I',raw,32,0xe3500002|register<<16,0x908ff100|register,
                                       0xe12fff1e,0xea000014,0xea000016,0xea000018)
    c,a=f'{PC:08X}',f'{PC+4:08X}'
    source=f'''/* 0x{PC:08X}  mode=arm  end=0x{PC+8:08X}  branches=1 */
void authored(void) {{
L_{c}:
    /* {c}  {c} A cmps fixture */
g_cpu.R[15]=0x{c}u;if(runtime_should_yield())return;
uint32_t _rn_{c}=g_cpu.R[{register}];uint32_t _r_{c};
_r_{c}=_rn_{c}-0x00000002u;arm_set_nzcv_sub(_rn_{c},0x00000002u,_r_{c});
L_{a}:
    /* {a}  {a} A addls fixture */
g_cpu.R[15]=0x{a}u;if(runtime_should_yield())return;
if(arm_cond_passes_i(0x9u)) {{
uint32_t _rm_{a}=g_cpu.R[{register}];uint32_t _op2_{a};_op2_{a}=_rm_{a}<<2;
uint32_t _rn_{a}=0x{PC+12:08X}u;uint32_t _r_{a};_r_{a}=_rn_{a}+_op2_{a};
uint32_t _pc_{a}=_r_{a}&~3u;runtime_dispatch(_pc_{a});
}}
}}
'''
    return raw,{(PC,'arm'),(PC+4,'arm')},source


def collect(raw,known,source,**kwargs):return inline.collect(source,known,bytes(raw),BASE,**kwargs)


class InlineSwitch(unittest.TestCase):
    def test_exact_unsigned_guard_has_three_arm_instruction_roots(self):
        for register in (0,3,14):
            raw,known,source=fixture(register);frozen=bytes(raw)
            roots,sites=collect(raw,known,source)
            self.assertEqual(roots,{PC+12,PC+16,PC+20});self.assertEqual(sites[0]['maximum_index'],2)
            self.assertEqual(sites[0]['index_register'],register);self.assertEqual(bytes(raw),frozen)

    def test_wrong_condition_index_shift_pc_or_flags_never_seed(self):
        for slot,word in ((0,0x13500002),(0,0xe3501002),(0,0xe35f0002),(0,0xe3510002),
                          (1,0x808ff100),(1,0xd08ff100),(1,0x909ff100),(1,0x908ef100),
                          (1,0x908fe100),(1,0x908ff101),(1,0x908ff080),(1,0x908ff110)):
            raw,known,source=fixture();struct.pack_into('<I',raw,32+slot*4,word)
            with self.subTest(slot=slot,word=hex(word)):self.assertFalse(collect(raw,known,source)[0])

    def test_whole_table_requires_unconditional_noncall_branch_words(self):
        for word in (0xeb000004,0x1a000004,0xe3a00000,0x00000000,0xe8bd4010,0xe8fd8010,0xe8bda010,0x18bd8010):
            raw,known,source=fixture();struct.pack_into('<I',raw,48,word)
            with self.subTest(word=hex(word)):self.assertFalse(collect(raw,known,source)[0])
        raw,known,source=fixture();self.assertFalse(collect(raw[:52],known,source)[0])

    def test_inline_stack_return_case_is_exact_and_does_not_invent_a_target(self):
        raw,known,source=fixture();struct.pack_into('<I',raw,48,0xe8bd8010)
        roots,sites=collect(raw,known,source)
        self.assertEqual(roots,{PC+12,PC+16,PC+20})
        self.assertEqual(sites[0]['case_kinds'],['direct_branch','stack_return','direct_branch'])

    def test_both_registered_arm_labels_and_real_annotations_are_required(self):
        raw,known,source=fixture()
        for changed in (set(),{(PC,'arm')},{(PC,'thumb'),(PC+4,'arm')}):self.assertFalse(collect(raw,changed,source)[0])
        for old,new in (('mode=arm','mode=thumb'),(' A addls',' T addls'),(f'L_{PC+4:08X}:',f'L_{PC+8:08X}:'),('void authored','// void authored')):
            self.assertFalse(collect(raw,known,source.replace(old,new))[0])
        self.assertFalse(collect(raw,known,'/* '+source+' */')[0])

    def test_changed_emission_or_intervening_register_write_is_not_truth(self):
        raw,known,source=fixture()
        for old,new in (('0x9u','0x8u'),('<<2;','<<1;'),('runtime_dispatch(','fake_dispatch('),
                        ('g_cpu.R[0];','g_cpu.R[1];'),(f'uint32_t _rn_{PC:08X}',f'g_cpu.R[0]=4;uint32_t _rn_{PC:08X}')):
            self.assertFalse(collect(raw,known,source.replace(old,new))[0])

    def test_finite_case_limit_and_complete_image_bounds(self):
        raw,known,source=fixture();self.assertFalse(collect(raw,known,source,max_cases=2)[0])
        for maximum in (0,257,True):
            with self.assertRaises(ValueError):collect(raw,known,source,max_cases=maximum)
        with self.assertRaises(ValueError):inline.collect(source,known,raw,BASE+2)
        struct.pack_into('<I',raw,32,0xe3500c01) # 256 requires257 case slots, outside the supported bound.
        self.assertFalse(collect(raw,known,source)[0])


if __name__=='__main__':unittest.main()
