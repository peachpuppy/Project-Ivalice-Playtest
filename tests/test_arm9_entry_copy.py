"""Authored opaque-copy and unknown-state resumption controls."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from entry_copy_contract import word_copy_summary,arm7_main_ram_address,opaque_push_summary
from arm9_init_reference import evaluate


def sample():
    pc=0x02010000;words=[0xe4903004,0xe4813004,0xe1510002,0x1afffffb]
    return pc,[{'pc':pc+4*i,'raw':w} for i,w in enumerate(words)],[0x02020000,0x02030000,0x02030020]+[0]*13


class EntryCopyTests(unittest.TestCase):
    def test_copy_effects_keep_contents_unknown(self):
        pc,rows,regs=sample();r=word_copy_summary(rows,pc,regs,{0,1,2,3,15},0xf00000df)
        self.assertEqual(r['registers'][:3],[0x02020020,0x02030020,0x02030020])
        self.assertNotIn(3,r['known_registers']);self.assertEqual(r['flags'],0x600000df)
        self.assertEqual(r['unknown_output_ranges'],[[0x02030000,32]]);self.assertFalse(r['native_admission'])

    def test_unknown_bounds_overlap_and_wrap_reject(self):
        pc,rows,regs=sample()
        with self.assertRaisesRegex(ValueError,'unknown copy'):word_copy_summary(rows,pc,regs,{0,1},0xdf)
        regs[0]=regs[1]
        with self.assertRaisesRegex(ValueError,'overlap'):word_copy_summary(rows,pc,regs,{0,1,2},0xdf)
        regs[0]=0xfffffffc
        with self.assertRaisesRegex(ValueError,'wrap'):word_copy_summary(rows,pc,regs,{0,1,2},0xdf)

    def test_mirrored_alias_overlap_rejects(self):
        pc,rows,regs=sample();regs[0]=0x02430000
        with self.assertRaisesRegex(ValueError,'physical overlap'):word_copy_summary(rows,pc,regs,{0,1,2},0xdf,arm7_main_ram_address)
        with self.assertRaisesRegex(ValueError,'crossing'):arm7_main_ram_address(0x023ffffc,8)

    def test_changed_loop_cannot_receive_summary(self):
        for i,w in ((0,0xe4903008),(1,0xe4810004),(2,0xe1500002),(3,0xeafffffb)):
            pc,rows,regs=sample();rows[i]['raw']=w
            with self.assertRaises(ValueError):word_copy_summary(rows,pc,regs,{0,1,2},0xdf)

    def test_unsigned_lower_loop_has_same_exact_bound(self):
        for condition in (3,4):
            pc,rows,regs=sample();rows[3]['raw']=(condition<<28)|0x0afffffb
            r=word_copy_summary(rows,pc,regs,{0,1,2},0xdf)
            self.assertEqual(r['iterations'],8);self.assertEqual(r['registers'][1],regs[2])

    def test_unknown_destination_read_still_stops(self):
        pc=0x02010000
        with self.assertRaisesRegex(ValueError,'unknown external memory read'):
            evaluate([{'pc':pc,'raw':0xe5910000}],[],pc,pc+4,[],b'',pc,initial_regs={1:0x02030000})

    def test_unknown_data_register_cannot_be_consumed(self):
        pc=0x02010000
        with self.assertRaisesRegex(ValueError,'initial register dependence r3'):
            evaluate([{'pc':pc,'raw':0xe1a00003}],[],pc,pc+4,[],b'',pc,initial_regs={0:12})

    def test_banked_analysis_does_not_decode_bx_as_msr(self):
        pc=0x02010000;target=0x02020000
        with self.assertRaisesRegex(ValueError,'unknown tail target'):
            evaluate([{'pc':pc,'raw':0xe12fff11}],[],pc,target,[],b'',pc,initial_regs={1:target},analysis_banked_modes=True)
        r=evaluate([{'pc':pc,'raw':0xe12fff11}],[],pc,target,[],b'',pc,
                   initial_regs={1:target},analysis_banked_modes=True,tail_targets=[target])
        self.assertEqual(r['flags'],0xdf);self.assertEqual(r['counts']['tail_transfers'],1)

    def test_opaque_push_preserves_unknown_saved_word(self):
        regs=[0]*16;regs[13]=0x0380f000;regs[14]=0x02012340
        s=opaque_push_summary(0xe92d4100,0x03800000,regs,{13,14,15})
        self.assertEqual(s['unknown_ranges'],[[0x0380eff8,4]])
        self.assertFalse(any(a in s['known_writes'] for a in range(0x0380eff8,0x0380effc)))
        self.assertEqual(s['registers'][13],0x0380eff8);self.assertFalse(s['native_admission'])
        with self.assertRaisesRegex(ValueError,'unknown stack'):opaque_push_summary(0xe92d4100,0,regs,{14})

    def test_analysis_save_restore_keeps_value_unknown(self):
        pc=0x02010000;sp=0x0380f000;words=[0xe92d4100,0xe3a08005,0xe8bd4100]
        rows=[{'pc':pc+4*i,'raw':w} for i,w in enumerate(words)];state={}
        r=evaluate(rows,[],pc,pc+12,[],b'',pc,initial_sp=sp,analysis_opaque_stack=(sp-64,64),state_out=state)
        self.assertNotIn(8,state['known_registers']);self.assertEqual(r['registers'][13],sp)
        self.assertFalse(any(a in dict(r['write_bytes']) for a in range(sp-8,sp-4)))

    def test_opaque_stack_cannot_supply_data_or_return(self):
        pc=0x02010000;sp=0x0380f000
        for word,reason in ((0xe59d0000,'opaque stack data consumed'),(0xe8bd8000,'opaque return')):
            with self.subTest(word=word),self.assertRaisesRegex(ValueError,reason):
                evaluate([{'pc':pc,'raw':word}],[],pc,pc+4,[],b'',pc,initial_sp=sp,
                         analysis_opaque_stack=(sp,16),initial_opaque_stack={sp+i:'unknown' for i in range(4)})

    def test_opaque_save_must_stay_inside_checked_stack(self):
        pc=0x02010000;sp=0x0380f000
        with self.assertRaisesRegex(ValueError,'opaque stack bounds'):
            evaluate([{'pc':pc,'raw':0xe92d4100}],[],pc,pc+4,[],b'',pc,initial_sp=sp,analysis_opaque_stack=(sp,16))
