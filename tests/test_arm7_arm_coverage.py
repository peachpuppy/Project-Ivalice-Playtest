"""Authored ARMv4T admission and source-owned link checks; no guest inputs."""
from pathlib import Path
import hashlib
import json
import tempfile
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import arm7_arm_coverage as arm

BASE = 0x037f1000


def words(*values):
    return b''.join(struct.pack('<I', value) for value in values)


def b(origin, target, *, link=False, cond=14):
    return (cond << 28) | 0x0a000000 | (int(link) << 24) | (((target-origin-8)//4) & 0xffffff)


def slot(ident, dest, kind, call=None):
    fn = call or {'b':'branch', 'c':'call', 'f':'fallthrough'}[kind]
    name = '_lnk_%08X_%s' % (ident,kind)
    return '{ static NdsLinkSlot %s = {0, 0u, 0x%08Xu, 0}; runtime_link_%s(&%s); }' % (name,dest,fn,name)


def body(start, lines, mode='arm'):
    end = max(lines) + 4
    emitted = ''.join('L_%08X:\n    /* %08X  %08X A fixture */\n%s\n' % (pc, pc, pc, text) for pc, text in lines.items())
    return '/* 0x%08X  mode=%s  end=0x%08X  branches=1 */\nvoid fixture(void) {\n%s}\n' % (start,mode,end,emitted)


class Arm7Coverage(unittest.TestCase):
    def test_test_register_left_shift_keeps_the_fallthrough(self):
        word = 0x01120314  # TST r2,r4,LSL r3.
        for condition in range(15):
            self.assertEqual(arm.instruction_kind(condition<<28 | word), 'data')
        for excluded in (0xf1120314, 0xe11f0314, 0xe1120f14, 0xe112031f,
                         0xe1121314, 0xe1020314, 0xe1120394, 0xe1120334):
            self.assertIsNone(arm.instruction_kind(excluded))
        source = body(BASE, {BASE:slot(BASE+4,BASE+4,'f')})
        self.assertEqual(list(arm.emitted_edges(words(0xe1120314),BASE,{(BASE,'arm')},source)),
                         [(BASE,BASE+4,'f')])

    def test_short_multiply_v4_registers_and_ordinary_fallthrough(self):
        # MUL r5,r3,r2 and MUL r2,r3,r2 (Rd may equal Rs).
        for op in (0x00050293, 0x00020293):
            for cond in range(15):
                self.assertEqual(arm.instruction_kind(cond << 28 | op), 'data')
        for op in (0x00030293, 0x000f0293, 0x00050f93, 0x0005029f,  # Rd=Rm, PC
                   0x00051293, 0x00150293, 0x00251293, 0x00851293):  # unused Ra, S, MLA, long
            self.assertIsNone(arm.instruction_kind(0xe0000000 | op))
        self.assertIsNone(arm.instruction_kind(0xf0050293))
        raw = words(0xe0050293, 0xe12fff1e)
        source = body(BASE, {BASE:slot(BASE+4, BASE+4, 'f')})
        self.assertEqual(list(arm.emitted_edges(raw,BASE,{(BASE,'arm')},source)),
                         [(BASE,BASE+4,'f')])

    def test_positive_canonical_words_each_condition(self):
        for cond in range(15):
            for opcode, kind in ((0x0a000001,'branch'),(0x0bfffffe,'call'),(0x012fff10,'tail'),
                                 (0x012fff1e,'return'),(0x01a0f00e,'return'),(0x03a04c01,'data'),
                                 (0x01b01002,'data'),(0x02868080,'data'),(0x004ed004,'data'),
                                 (0x03530004,'data'),(0x0152000e,'data')):
                with self.subTest(cond=cond,opcode=opcode):
                    self.assertEqual(arm.instruction_kind(cond << 28 | opcode), kind)

    def test_refuse_v5_undefined_services_pc_and_noncanonical_forms(self):
        excluded = (
            0x016f0f10, 0x012fff30, 0x01200070, 0x01000050,  # CLZ, BLX reg, BKPT, QADD
            0x01000080, 0x00000090, 0x06bf0f30, 0x07f000f0,  # DSP, MUL, REV, UDF
            0x0590f000, 0x05d0f000, 0x049ff004, 0x08bd8000,  # PC loads and writeback
            0x012fff1f, 0x01b0f00e, 0x01a0f10e, 0x01a0f000,  # BX PC, MOVS/shift/computed PC
            0x028ff004, 0x028f0004, 0x0080000f, 0x01a0000f,  # PC destinations/sources
            0x01a10001, 0x01501001, 0x01400001, 0x00800111,  # MOV Rn, CMP Rd/S0, reg shift
            0x01a00091, 0x0f000000, 0x010f0000, 0x0121f000,  # misc, SWI, MRS, MSR
            0x0e110f10, 0x01000090, 0x014000d0)  # coproc, SWP, extra load
        for cond in (0, 1, 14):
            for opcode in excluded:
                with self.subTest(cond=cond,opcode=opcode):
                    self.assertIsNone(arm.instruction_kind(cond << 28 | opcode))
        for value in (-1, True, None, 1 << 32, 0xffffffff, 0xfa000000, 0xfbffffff, 0xf3a00001):
            self.assertIsNone(arm.instruction_kind(value))

    def test_positive_memory_stack_and_immediate_shift_forms_each_predicate(self):
        for cond in range(15):
            for word,kind in ((0x092d4038,'save_block'),(0x08bd4010,'load_block'),
                              (0x09820003,'store_block'),(0x08920003,'load_block'),
                              (0x0598000c,'load'),(0x051f02f0,'load'),(0x05d10002,'load'),
                              (0x05850004,'store'),(0x07820103,'store'),(0x04910004,'load'),
                              (0x01d00fbc,'load'),(0x01c501b4,'store'),(0x019210b3,'load'),
                              (0x01df02b4,'load'),(0x01a00800,'data'),(0x03100002,'data'),
                              (0x00000000,'data'),(0x01a0e00f,'data'),(0x02c20001,'data')):
                with self.subTest(cond=cond,word=hex(word)):
                    self.assertEqual(arm.instruction_kind(cond<<28|word),kind)

    def test_memory_special_register_unpredictable_and_extension_forms_stay_out(self):
        excluded=(0xe8bd8010,0xe92d8000,0xe8fd0010,0xe8bf0010,0xe8b20004,0xe8920000,
                  0xe59ff000,0xe58f0000,0xe5bf0004,0xe49f0004,0xe79f0001,0xe7910012,
                  0xe791000f,0xe4b10004,0xe4911004,0xe5b11004,0xe1d0f0b0,
                  0xe1f000b4,0xe1b000b1,0xe19f00b1,0xe19f00b0,0xe1d000d0,0xe1d000f0,
                  0xe1c000d0,0xe1c000f0,0xe19201b3,0xe19200bf,0xe13f00b4,
                  0xe4800004,0xe5a11004,0xe1e000b4,0xe0c000b4,
                  0xe7b10001,0xe6910001,0xe7a10001,0xe1b100b1,0xe1a100b1)
        for word in excluded:
            with self.subTest(word=hex(word)):self.assertIsNone(arm.instruction_kind(word))

    def test_sources_own_mode_label_branch_signed_pc_and_slot_kind(self):
        load=BASE
        raw=words(0xe1a00000,b(load+4,load,link=True),0xe12fff1e)
        source=body(load+4,{load+4:slot(load+4,load,'c')+slot(load+8,load+8,'f')+
                            slot(load+4,load,'b')+slot(load+4,load+4,'c')+slot(load+4,load|1,'c')})
        expected=[(load+4,load,'c'),(load+4,load+8,'f')]
        self.assertEqual(list(arm.emitted_edges(raw,load,{(load+4,'arm')},source)),expected)
        self.assertFalse(list(arm.emitted_edges(raw,load,{(load+4,'thumb')},source)))
        self.assertFalse(list(arm.emitted_edges(raw,load,{(load+4,'arm')},source.replace(' A fixture',' T fixture'))))
        self.assertFalse(list(arm.emitted_edges(raw,load,{(load+4,'arm')},source.replace('mode=arm','mode=thumb'))))
        self.assertFalse(list(arm.emitted_edges(raw,load,{(load+4,'arm')},source.replace('L_%08X:'%(load+4),'L_%08X:'%load))))

    def test_no_unreachable_fallthrough_from_unconditional_endpoints(self):
        for value in (0xea000000,0xe12fff1e,0xe12fff12,0xe1a0f00e,0xe16f0f10,0x116f0f10):
            raw=words(value,0xe3a00003)
            source=body(BASE,{BASE:slot(BASE+4,BASE+4,'f')})
            self.assertEqual(list(arm.emitted_edges(raw,BASE,{(BASE,'arm')},source)),[])
        for value in (0x1a000000,0x112fff1e,0x11a0f00e,0xeb000000,0xe3a00003):
            self.assertEqual(list(arm.emitted_edges(words(value),BASE,{(BASE,'arm')},source)),[(BASE,BASE+4,'f')])

    def test_commented_quoted_declarations_and_wrong_calls_give_no_evidence(self):
        text=slot(BASE,BASE+8,'b')
        fake='/* '+text+' */\n"'+text+'";\n'+text.split(';')[0]+';\n'+slot(BASE,BASE+8,'b','call')
        self.assertFalse(list(arm.emitted_edges(words(0xea000000),BASE,{(BASE,'arm')},body(BASE,{BASE:fake}))))

    def test_same_mapping_only_distinct_entry_modes_and_whole_target_word(self):
        origin=BASE
        raw=words(b(origin,origin+8))
        text=body(origin,{origin:slot(origin,origin+8,'b')})
        source=('origin',origin,raw,{(origin,'arm')})
        target=('short',origin+8,words(0xe3a01003),{(origin+8,'thumb')})
        broad=('larger',origin+4,words(0,0xe3a01003,0,0),set())
        read=lambda name: text if name=='origin' else ''
        report=arm.plan_mapping([source,target,broad],read)
        self.assertEqual(report['selected'],{'short':[origin+8]})
        self.assertEqual(report['references'],{'b':1})
        self.assertFalse(arm.plan_mapping([source],read)['selected'])
        self.assertFalse(arm.plan_mapping([target],read)['selected'])
        self.assertFalse(arm.plan_mapping([source,(target[0],target[1],target[2],{(origin+8,'arm')})],read)['selected'])
        partial=[('low',origin+8,target[2][:2],set()),('high',origin+10,target[2][2:],set())]
        self.assertEqual(arm.plan_mapping([source,*partial],read)['classifications'],{'outside_verified_window':1})
        unsupported=('v5',origin+8,words(0xe16f0f10),set())
        self.assertEqual(arm.plan_mapping([source,unsupported],read)['classifications'],{'outside_instruction_subset':1})
        with self.assertRaisesRegex(ValueError,'overlapping slices disagree'):
            arm.plan_mapping([source,target,unsupported],read)

    def test_multiple_edges_choose_one_missing_row(self):
        raw=words(b(BASE,BASE+12,cond=1),b(BASE+4,BASE+12,link=True),0,0xe1a0f00e)
        keys={(BASE,'arm'),(BASE+4,'arm')}
        text=body(BASE,{BASE:slot(BASE,BASE+12,'b'),BASE+4:slot(BASE+4,BASE+12,'c')})
        report=arm.plan_mapping([('fixture',BASE,raw,keys)],lambda _:text)
        self.assertEqual((report['eligible_arm_rows'],report['references']),(1,{'b':1,'c':1}))
        self.assertEqual(report['classifications'],{'eligible_return':1})

    def test_package_inspection_keeps_resident_and_two_relocations_separate(self):
        raw=words(0xea000000,0xe1a00000,0xe12fff1e,0xe1a00000)
        resident=0x03800000
        meta=dict(images=[{},dict(load=resident,bytes=len(raw),cpu=1)],extra_banks=[])
        with tempfile.TemporaryDirectory() as td:
            p=Path(td)
            (p/'image1.bin').write_bytes(raw)
            for name, load in (('authored_cpu1',resident),('copy_cpu1_1',BASE),('copy_cpu1_2',BASE+128)):
                config=('id="%s"\ncpu="arm7"\nload_address=%d\nsize=%d\nauthoritative_entry_points=true\n'
                        'sha1="%s"\n[[entry_point]]\naddr=%d\nmode="arm"\nname="fixture"\nsize=4\n'
                        %(name,load,len(raw),hashlib.sha1(raw).hexdigest(),load))
                (p/('cpu1.toml' if name=='authored_cpu1' else name+'.toml')).write_text(config)
                (p/(name+'_dispatch.c')).write_text('{0x%08Xu, 0u, fn, &g_validation_fixture}\n'
                                                     'const unsigned g_dispatch_%s_len = 1u;\n'%(load,name))
                (p/(name+'.c')).write_text(body(load,{load:slot(load,load+8,'b')}))
                if name!='authored_cpu1':
                    (p/(name+'.bin')).write_bytes(raw)
                    meta['extra_banks'].append(dict(id=name,cpu=1,runtime_start=load,source_start=resident,
                                                   size=len(raw),entry_count=1))
            (p/'preparation.json').write_text(json.dumps(meta))
            report=arm.inspect(p)
            self.assertEqual(report['resident']['selected'],{'authored_cpu1':[resident+8]})
            self.assertEqual(report['copies'][str(BASE-resident)]['selected'],{'copy_cpu1_1':[BASE+8]})
            self.assertEqual(report['copies'][str(BASE+128-resident)]['selected'],{'copy_cpu1_2':[BASE+136]})
            (p/'copy_cpu1_2.bin').write_bytes(bytes(len(raw)))
            with self.assertRaisesRegex(ValueError,'source range'):
                arm.inspect(p)


if __name__ == '__main__':
    unittest.main()
