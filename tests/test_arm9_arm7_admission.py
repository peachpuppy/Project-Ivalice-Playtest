"""Authored-only conservative flag/shared-state controls."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from arm7_admission_rules import FlagValidity,merge_known,physical_wram,check_saved_memory,N,Z,C,V,ALL
from audit_arm7_native_entry import FlagAudit
from arm9_init_reference import evaluate

class AdmissionTests(unittest.TestCase):
    def test_real_audit_callback_rejects_status_flag_laundering(self):
        words=[0xe10f4000,0xe2044101,0xe3540000,0x03a01001,0x13a01002]
        rows=[{'pc':0x02010000+4*i,'raw':w} for i,w in enumerate(words)]
        plain=[]
        for hidden in (0,Z):
            plain.append(evaluate(rows,[],0x02010000,0x02010014,[],b'',0x02010000,
                initial_psr=0xdf|hidden,masked_psr=True)['registers'][1])
            state={};trace=[];guard=FlagAudit(state,trace)
            with self.assertRaisesRegex(ValueError,'status|flag'):
                evaluate(rows,[],0x02010000,0x02010014,[],b'',0x02010000,
                    initial_psr=0xdf|hidden,masked_psr=True,state_out=state,audit=guard)
            self.assertEqual(trace,[])
        self.assertEqual(plain,[1,2])
    def test_full_and_partial_status_validity(self):
        for known in (0,N|Z,ALL^C):
            with self.assertRaisesRegex(ValueError,'status|flag'):FlagValidity(known).before(0xe10f4000)
        FlagValidity(ALL).before(0xe10f4000)
        for word in (0xe14f4000,0xe169f004):
            with self.assertRaisesRegex(ValueError,'status'):FlagValidity(ALL).before(word)
        # A known immediate/status value defines flags; a subsequent full MRS
        # may then be admitted by the same callback, without using hidden bits.
        rows=[{'pc':0x02010000,'raw':0xe129f004},{'pc':0x02010004,'raw':0xe10f5000}]
        state={};trace=[];guard=FlagAudit(state,trace)
        result=evaluate(rows,[],0x02010000,0x02010008,[],b'',0x02010000,
            initial_regs={4:0x400000df},state_out=state,audit=guard,analysis_banked_modes=True)
        self.assertEqual(result['registers'][5],0x400000df)
    def test_partial_flags_do_not_restore_carry(self):
        f=FlagValidity();f.before(0xe3b00000);f.after(0xe3b00000)
        self.assertEqual(f.known,N|Z)
        for word in (0xe2b11000,0xe0d11002,0xe1a00061,0x33a00000):
            with self.assertRaisesRegex(ValueError,'unknown flag'):f.before(word)
        f.before(0xe3500000);f.after(0xe3500000);self.assertEqual(f.known,ALL);f.before(0xe2b11000)
    def test_conditional_not_taken_does_not_define_flags(self):
        f=FlagValidity(Z);f.before(0x03b00000);f.after(0x03b00000,False);self.assertEqual(f.known,Z)
    def test_known_logical_shift_carry_but_not_v(self):
        f=FlagValidity();f.before(0xe1b00081);f.after(0xe1b00081);self.assertEqual(f.known,N|Z|C)
        with self.assertRaises(ValueError):f.before(0x63a00000)
    def test_physical_snapshot_conflicts_are_not_overwritten(self):
        a={10:1,11:2};b={10:1,11:3,12:4};self.assertEqual(merge_known(a,b),{'compared':2,'conflicts':[11]});self.assertEqual(a,{10:1,11:2})
    def test_documented_wram_ownership_hypotheses_and_aliases(self):
        self.assertEqual([physical_wram(1,0x037f8000,m) for m in range(4)],
            [('arm7-private',0x8000),('shared',0),('shared',0x4000),('shared',0)])
        self.assertEqual(physical_wram(0,0x03000000,1),('shared',0x4000))
        self.assertEqual(physical_wram(1,0x03ff0010,0),('arm7-private',0x10))
        with self.assertRaises(ValueError):physical_wram(0,0x03000000,3)
        with self.assertRaises(ValueError):physical_wram(1,0x037f8000,None)
    def test_saved_memory_is_checked_through_physical_aliases(self):
        events=[([{'kind':'write','address':0x037f8000,'width':4,'value':0x12345678},
                  {'kind':'read','address':0x03000000,'width':4,'value':0x12345678}],[])]
        self.assertTrue(check_saved_memory(events,b'',0x02000000,3)['consistent'])
        self.assertFalse(check_saved_memory(events,b'',0x02000000,0)['consistent'])
