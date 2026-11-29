"""Authored, non-game continuation and delay-obligation expectations."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from sync_delay_contract import typed_boundary,effect_ranges,range_observations,protected_overlaps,stack_gap,conservative_outputs,wrapper_return,state_checkpoint
from arm7_admission_rules import physical_wram

def mapper(cpu,a):
    kind,off=physical_wram(cpu,a,3)
    return {'main':0,'shared':0x400000,'arm7-private':0x408000}[kind]+off

class FollowingSyncTests(unittest.TestCase):
    def test_typed_return_retains_older_cpu_mode_sp(self):
        regs=[0]*16;regs[13]=0x1200;regs[14]=0x2100
        older=[[1,0x3100,19,0x1400]]
        p=typed_boundary(older,{'kind':1,'registers':regs,'flags':0x1f},1)
        self.assertEqual(p,older+[[1,0x2100,31,0x1200]]);self.assertEqual(len(older),1)
        for field in ('target','flags','sp'):
            bad={'kind':2,'target':0x2100,'registers':list(regs),'flags':0x1f}
            if field=='target':bad['target']+=4
            elif field=='flags':bad['flags']=0x13
            else:bad['registers'][13]-=4
            with self.assertRaises(ValueError):typed_boundary(p,bad,1)
        self.assertEqual(typed_boundary(p,{'kind':2,'target':0x2100,'registers':regs,'flags':0x1f},1),older)
    def test_scratch_policy_uses_physical_banks_not_chosen_byte_count(self):
        d=effect_ranges(0x0380f000,0x0380ff00,0x0380ff40,mapper)
        self.assertEqual(d['ranges'],[(0x408000,0xf000),(0x417f00,0x40)])
        self.assertFalse(d['handler_confinement_proved'])
        for sp in (None,0x0380f001,0x03000000):
            with self.assertRaises(ValueError):effect_ranges(sp,0x0380ff00,0x0380ff40,mapper)
    def test_both_cpu_observers_and_physical_aliases(self):
        r=[(mapper(1,0x02001000),16)]
        accesses=[{'kind':'read','cpu':0,'address':0x02401004,'width':4},
                  {'kind':'read','cpu':1,'address':0x02801008,'width':4}]
        o=range_observations(r,accesses,[[0,0x1000,19,0x02c0100c]],mapper)
        self.assertEqual(len(o['observations']),2);self.assertEqual(len(o['frame_boundaries_inside']),1)
        self.assertFalse(o['handler_confinement_proved']);self.assertFalse(o['complete_frame_extent_proved'])
    def test_api_outputs_do_not_pop_original_wrapper_frame(self):
        regs=list(range(16));regs[0]=3;regs[13]=0x1300;regs[14]=0x2200;regs[15]=0x1000;p=[[1,0x2200,31,0x1300]]
        d=conservative_outputs(regs,set(range(16)),0x3f,p,0x1000)
        self.assertEqual(d['pending'],p);self.assertFalse(d['flags_known']);self.assertFalse(d['service_ran'])
        for r in (0,1,2,3,12):self.assertNotIn(r,d['known_registers'])
        self.assertEqual(d['registers'][4:12],regs[4:12]);self.assertEqual(regs[0],3)
        b=wrapper_return(d['registers'],set(d['known_registers']),d['flags'],p,0x1000,0x4770)
        self.assertEqual(b['registers'][15],0x2200);self.assertEqual(b['flags']&63,31);self.assertEqual(b['pending'],[])
        for raw in (0x4778,0xdf03):
            with self.assertRaises(ValueError):wrapper_return(d['registers'],set(d['known_registers']),d['flags'],p,0x1000,raw)
    def test_unknown_input_or_wrong_bank_never_gets_default(self):
        regs=[0]*16;regs[0]=1;regs[13]=0x1300;regs[14]=0x2200;regs[15]=0x1000;p=[[1,0x2200,31,0x1300]]
        for known,flags in ((set(range(1,16)),0x3f),(set(range(16)),0x33)):
            with self.assertRaises(ValueError):conservative_outputs(regs,known,flags,p,0x1000)
    def test_code_overlap_cannot_be_hidden_by_narrower_scratch_guess(self):
        self.assertEqual(protected_overlaps([(0x1000,0x400)],[(0x1100,4),(0x1500,4)]),[(0x1100,4)])
        g=stack_gap(0x1000,0x1400,[(0x1100,4),(0x1300,4)])
        self.assertEqual(g['range'],(0x1304,0xfc));self.assertFalse(g['handler_fits_proved'])
        with self.assertRaises(ValueError):stack_gap(0x1000,0x1400,[(0x13fc,8)])
    def test_observer_can_supply_already_canonicalized_physical_address(self):
        x=range_observations([(4,4)],[{'cpu':0,'kind':'read','address':0x99999999,'physical_address':4,'width':4}],[],mapper)
        self.assertEqual(len(x['observations']),1)
    def test_checkpoint_does_not_alias_later_staged_state(self):
        state={'registers':list(range(16)),'known_registers':[0,13,14,15],'flags':0x1f,'flags_known':0,
            'pc':0x1000,'pending':[[1,0x2000,31,0x1400]],'steps':5}
        saved=state_checkpoint(state,'before-service');state['registers'][0]=99;state['pending'][0][1]=0x3000
        self.assertEqual(saved['registers'][0],0);self.assertEqual(saved['pending'][0][1],0x2000)

if __name__=='__main__':unittest.main()
