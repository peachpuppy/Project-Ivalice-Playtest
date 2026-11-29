"""Authored-only I/O hooks and suspended call continuity."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from arm9_init_reference import evaluate
from inspect_ipc_startup import literal_references
from certify_arm9_ipc_entry import dominators
from ipc_reference import IpcReference,parameter_seed
from prepare_arm9_post_init import merge_ranges


class IpcReferenceTests(unittest.TestCase):
    def test_adjacent_byte_footprints_form_checked_word_range(self):
        self.assertEqual(merge_ranges([(0x2000000,1),[0x2000001,1],[0x2000002,2]]),[[0x2000000,4]])
    def test_multiply_accumulate_wraps_without_changing_flags(self):
        pc=0x02010000
        r=evaluate([{'pc':pc,'raw':0xe0263492}],[],pc,pc+4,[],b'',pc,
                   initial_regs={2:0xffffffff,4:2,3:3},initial_psr=0xf00000df)
        self.assertEqual(r['registers'][6],1);self.assertEqual(r['flags'],0xf00000df)

    def test_parameterized_fifo_write_preserves_peer_messages_and_pending_flags(self):
        for i in (0,1):
            m=IpcReference(parameter_seed(i));before=list(m.queues[1]);old=m.s['interrupt_flags'][0]
            m.access(0,0x04000184,2,0xc408)
            self.assertEqual(m.queues[1],before);self.assertEqual(m.queues[0],[])
            self.assertEqual(m.s['interrupt_flags'][0],old|(0x40000 if i==0 else 0))
    def test_dominance_requires_all_paths_to_pass_store(self):
        self.assertIn(1,dominators({0:[1],1:[2,3],2:[4],3:[4]},0,4))
        self.assertNotIn(1,dominators({0:[1,3],1:[2],2:[4],3:[4]},0,4))
    def test_io_write_does_not_initialize_ram_or_fabricate_return(self):
        pc=0x02010000;seen=[]
        r=evaluate([{'pc':pc,'raw':0xe1c120b0}],[],pc,pc+4,[],b'',pc,
            initial_regs={1:0x04000184,2:0xc408},initial_frames=[pc+128],allow_suspended=True,
            io_write=lambda a,w,v:seen.append((a,w,v)) or True)
        self.assertEqual(seen,[(0x04000184,2,0xc408)])
        self.assertEqual(r['write_bytes'],[]);self.assertEqual(r['pending_returns'],[pc+128])
        self.assertEqual(r['counts']['io_writes'],1)

    def test_unknown_device_read_still_rejects(self):
        pc=0x02010000
        with self.assertRaisesRegex(ValueError,'unknown external memory read'):
            evaluate([{'pc':pc,'raw':0xe5910000}],[],pc,pc+4,[],b'',pc,
                     initial_regs={1:0x04000210},io_read=lambda a,w:None)

    def test_analysis_bank_switch_does_not_invent_stack(self):
        pc=0x02010000
        with self.assertRaisesRegex(ValueError,'initial register dependence r13'):
            evaluate([{'pc':pc,'raw':0xe321f0d2},{'pc':pc+4,'raw':0xe1a0000d}],[],pc,pc+8,[],b'',pc,
                     analysis_banked_modes=True)

    def test_default_runtime_contract_rejects_banked_modes(self):
        pc=0x02010000
        with self.assertRaisesRegex(ValueError,'PSR transfer not admitted'):
            evaluate([{'pc':pc,'raw':0xe321f0d2}],[],pc,pc+4,[],b'',pc)

    def test_literal_candidates_require_actual_bounded_input(self):
        pc=0x02010000
        self.assertEqual(literal_references(b'',pc,[{'pc':pc,'raw':0xe59f0000}]),[])
