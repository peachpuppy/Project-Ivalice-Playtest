"""Authored C snippets and bytes only; no private files, translator or execution."""
import hashlib
from pathlib import Path
import struct
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_private_resident_links as links

BASE=0x02000000


def prelude(pc,cost):
    h=f'{pc:08X}'
    return f'''    g_cpu.R[15] = 0x{h}u;
    if (runtime_should_yield()) return;
    ++g_insn_count[g_nds_active];
    if (g_insn_hook_armed) runtime_insn_slow();
    uint32_t _cyc_{h} = 1u;
    uint32_t _code_{h} = nds_code_numc(0x{h}u, NDS_ARM9_CODE_K(0x{h}u, 1));
    uint32_t _data_{h} = 0u;
    uint32_t _int_{h} = 0u;
    _cyc_{h} = {cost}u;
    _int_{h} = 0u;
'''


def pair(raw,origin,target,blx=False,bank='bank'):
    offset=target-(origin+4)
    assert offset%2==0 and -(1<<22)<=offset<(1<<22)
    high=0xf000|((offset>>12)&0x7ff)
    low=(0xe800 if blx else 0xf800)|((offset>>1)&0x7ff)
    struct.pack_into('<2H',raw,origin-BASE,high,low)
    partial=(origin+4+(((high&0x7ff)^0x400)-0x400)*4096)&0xffffffff
    lower=origin+2; h=f'{origin:08X}'; q=f'{lower:08X}'; var=f'_blt_{q}'
    header=f'/* 0x{origin:08X}  mode=thumb  end=0x{origin+4:08X}  branches=1 */\nvoid {bank}(void) {{\n'
    code=header+f'L_{h}:\n    /* {h}  {h.lower()} T bl.hi 0x{partial:08x} */\n'+prelude(origin,1)
    code+=f'''    g_cpu.R[14] = 0x{partial:08X}u;
    g_cpu.R[15] = 0x{lower:08X}u;
    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_cycle_combine(_code_{h}, _data_{h}, _int_{h}, 0u) : arm7_cycle_combine(_cyc_{h}, _data_{h}, 0u, (_int_{h} != 0u)));
    if (runtime_unwinding()) return;
L_{q}:
    /* {q}  {q.lower()} T bl.lo 0x00000000 */
'''+prelude(lower,3)
    code+=f'''    uint32_t {var} = (g_cpu.R[14] + 0x{(low&0x7ff)*2:08X}u) & ~{3 if blx else 1}u;
    g_cpu.R[14] = 0x{(origin+4)|1:08X}u;
    g_cpu.R[15] = {var};
    runtime_call_push_return(0x{origin+4:08X}u);
'''
    if blx: code+='    g_cpu.cpsr &= ~CPSR_T_BIT;\n'
    refill=var if blx else f'({var} | 1u)'
    code+=f'''    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_refill_cycles({refill}) : arm7_refill_cycles({refill}));
    if (runtime_unwinding()) return;
    _cyc_{q} = 0u; _code_{q} = 0u; _data_{q} = 0u; _int_{q} = 0u;
    {'runtime_dispatch_with_exchange' if blx else 'runtime_dispatch'}({var});
    if (runtime_unwinding()) return;
}}
'''
    return code


def inventory(raw,sources,origins,baseline=(),known_extra=()):
    known={(pc+delta,'thumb') for pc in origins for delta in (0,2)}|set(known_extra)
    return links.collect_paired_calls(sources,known,bytes(raw),BASE,baseline)


class PairedCallTests(unittest.TestCase):
    def test_positive_and_negative_bl_sign_extension(self):
        raw=bytearray(16384)
        a,b=BASE+32,BASE+9000
        code=pair(raw,a,BASE+5000,bank='forward')+pair(raw,b,BASE+1000,bank='backward')
        result=inventory(raw,{'resident':code},[a,b])
        self.assertEqual([(r['address'],r['mode']) for r in result['roots']],[(BASE+1000,'thumb'),(BASE+5000,'thumb')])
        self.assertEqual(result['newly_missing_unique_targets'],2)
        self.assertEqual(result['newly_missing_targets'],[dict(address=BASE+1000,mode='thumb'),dict(address=BASE+5000,mode='thumb')])
        self.assertEqual(result['counts']['proven_pair_references'],2)
        self.assertEqual({r['references'][0]['call'] for r in result['roots']},{'BL'})

    def test_blx_word_aligns_target_from_halfword_aligned_prefix(self):
        raw=bytearray(512);pc=BASE+2
        source=pair(raw,pc,BASE+130,True)
        result=inventory(raw,{'resident':source},[pc])
        self.assertEqual([(r['address'],r['mode']) for r in result['roots']],[(BASE+128,'arm')])
        self.assertEqual(result['roots'][0]['references'][0]['call'],'BLX')

    def test_orphan_suffix_registration_and_adjacent_data_are_not_evidence(self):
        raw=bytearray(128);pc=BASE+8
        code=pair(raw,pc,BASE+64)
        suffix=code[code.index(f'L_{pc+2:08X}:'):]
        orphan=f'/* 0x{pc+2:08X}  mode=thumb  end=0x{pc+4:08X}  branches=1 */\nvoid orphan(void) {{\n'+suffix
        self.assertEqual(inventory(raw,{'orphan':orphan},[pc])['roots'],[])
        self.assertEqual(inventory(raw,{'data':'/* matching raw data and registered keys only */'},[pc])['roots'],[])
        self.assertEqual(inventory(raw,{'separate':code.replace(f'L_{pc+2:08X}:',f'}}\nvoid other(void) {{\nL_{pc+2:08X}:')},[pc])['roots'],[])

    def test_bad_evidence_wrong_comment_lr_bytes_order_and_control_flow(self):
        raw=bytearray(256);pc=BASE+8
        good=pair(raw,pc,BASE+80)
        cases=[good.replace('mode=thumb','mode=arm'),
               good.replace(f'g_cpu.R[14] = 0x{pc+4:08X}u;',f'g_cpu.R[14] = 0x{pc+8:08X}u;',1),
               good.replace('T bl.hi','T bl.lo',1),good.replace('0x00000000 */','0x00000004 */'),
               good.replace(f'L_{pc+2:08X}:',f'goto L_{pc+2:08X};\nL_{pc+2:08X}:'),
               good.replace(f'L_{pc+2:08X}:',f'return;\nL_{pc+2:08X}:'),
               good.replace(f'L_{pc+2:08X}:',f'g_cpu.R[14]=0u;\nL_{pc+2:08X}:'),
               good.replace('runtime_dispatch(_blt_', 'runtime_dispatch_bad(_blt_'),
               good.replace(f'end=0x{pc+4:08X}',f'end=0x{pc+2:08X}')]
        for index,text in enumerate(cases):
            with self.subTest(index=index): self.assertEqual(inventory(raw,{'bad':text},[pc])['roots'],[])
        damaged=bytearray(raw);struct.pack_into('<H',damaged,pc-BASE,0x46c0)
        self.assertEqual(inventory(damaged,{'bad':good},[pc])['roots'],[])
        self.assertEqual(inventory(raw,{'missing_registration':good},[])['roots'],[])

    def test_bounds_external_targets_and_cross_image_are_deferred(self):
        raw=bytearray(128);pc=BASE+8
        for target in (BASE-2,BASE+128,BASE+256):
            with self.subTest(target=target):
                text=pair(raw,pc,target)
                result=inventory(raw,{'resident':text},[pc])
                self.assertEqual(result['roots'],[])
                self.assertEqual(result['counts']['target_outside_resident_image'],1)
        text=pair(raw,pc,BASE+64)
        known={(pc,'thumb'),(pc+2,'thumb')}
        other=links.collect_paired_calls({'same_address_other_image':text},known,bytes(raw),BASE+0x1000)
        self.assertEqual(other['roots'],[])

    def test_mode_identity_duplicate_references_and_baseline_overlap(self):
        raw=bytearray(256);a,b=BASE+8,BASE+32
        code=pair(raw,a,BASE+128,False,'thumbcall')+pair(raw,b,BASE+128,True,'armcall')
        baseline={(BASE+128,'thumb'),(BASE+192,'arm')};frozen=set(baseline)
        result=inventory(raw,{'one':code,'two':code},[a,b],baseline,[(BASE+128,'arm')])
        self.assertEqual(result['current_missing_unique_targets'],2)
        self.assertEqual(result['paired_unique_targets'],2)
        self.assertEqual(result['paired_already_registered'],1)
        self.assertEqual(result['paired_missing_unique_targets'],1)
        self.assertEqual(result['overlap_with_current_missing_targets'],1)
        self.assertEqual(result['newly_missing_unique_targets'],0)
        self.assertEqual(baseline,frozen)
        self.assertEqual({r['mode'] for r in result['roots']},{'arm','thumb'})
        self.assertTrue(all(len(r['references'])==2 for r in result['roots']))
        self.assertEqual({r['bank'] for r in result['roots'][0]['references']},{'one','two'})
        changed=bytearray(raw);changed[-1]^=1
        self.assertNotEqual(inventory(changed,{'one':code},[a,b])['image']['source_sha256'],result['image']['source_sha256'])

    def test_traced_blx_path_and_crlf_are_supported(self):
        raw=bytearray(256);pc=BASE+8
        text=pair(raw,pc,BASE+128,True)
        dispatch=f'runtime_dispatch_with_exchange(_blt_{pc+2:08X});'
        trace=f'runtime_live_transfer(0x{pc+2:08X}u, _blt_{pc+2:08X}, NDS_LIVE_TRANSFER_BLX_REG);'
        text=text.replace(dispatch,trace+'\n    '+dispatch).replace('\n','\r\n')
        self.assertEqual(inventory(raw,{'traced':text},[pc])['newly_missing_unique_targets'],1)

    def test_quoted_or_commented_emitter_examples_are_not_code_evidence(self):
        raw=bytearray(128);pc=BASE+8
        code=pair(raw,pc,BASE+64)
        for text in ('/* example '+code+' */', '"'+code.replace('\n','\\n')+'"'):
            self.assertEqual(inventory(raw,{'example':text},[pc])['roots'],[])
        # Label-looking contents inside an ordinary body comment are not a path.
        header=code[:code.index(f'L_{pc:08X}:')]
        body=code[code.index(f'L_{pc:08X}:'):]
        self.assertEqual(inventory(raw,{'commented_body':header+'/*'+body+'*/\n}\n'},[pc])['roots'],[])

    def test_current_branch_planner_remains_pair_blind_and_unchanged(self):
        raw=bytearray(128);pc=BASE+8
        text=pair(raw,pc,BASE+64)
        self.assertIsNone(links.branch_target(raw,BASE,pc,'thumb'))
        self.assertIsNone(links.branch_target(raw,BASE,pc+2,'thumb'))
        source=f'static NdsLinkSlot _lnk_{pc:08X}_c = {{0, 0u, 0x{BASE+65:08X}u, 0}};'
        known={(pc,'thumb'),(pc+2,'thumb')}
        before=links.collect_links([source],known,raw,BASE)
        links.collect_paired_calls({'resident':text},known,raw,BASE,before[0])
        self.assertEqual(links.collect_links([source],known,raw,BASE),before)
        self.assertEqual(before[0],{})


if __name__=='__main__': unittest.main()
