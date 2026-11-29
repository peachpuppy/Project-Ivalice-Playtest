"""Authored-only caller reference semantics and admission/rejection checks."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from arm9_pair_reference import evaluate,input_cases,form,operand,STACK_TOP,RETURN_PC
from prepare_authored_pair import CALLER,CALLEE,CALLER_ADDRESS,CALLEE_ADDRESS


class PairReferenceTests(unittest.TestCase):
    def test_authored_closed_form_events_and_stack(self):
        for inputs,flags in input_cases():
            result=evaluate(CALLER,CALLEE,CALLER_ADDRESS,CALLEE_ADDRESS,inputs,flags)
            self.assertEqual(result['registers'][0],(2*inputs[0]+inputs[1])&0xffffffff)
            self.assertEqual(result['registers'][4],inputs[4])
            self.assertEqual(result['registers'][13],STACK_TOP)
            self.assertEqual(result['registers'][15],RETURN_PC)
            self.assertEqual([e['kind'] for e in result['events']],[1,2,2])
            self.assertEqual([e['depth'] for e in result['events']],[2,1,0])
            self.assertEqual((result['reads'],result['writes'],result['instructions']),(2,2,7))
            self.assertEqual(bytes(result['stack'][-8:-4]),inputs[4].to_bytes(4,'little'))
            self.assertEqual(bytes(result['stack'][-4:]),RETURN_PC.to_bytes(4,'little'))

    def test_shift_edge_cases_independent(self):
        registers=[0]*16;registers[0]=0x80000001
        self.assertEqual(operand(0xE1A00020,registers,0),0) # LSR #32
        self.assertEqual(operand(0xE1A00040,registers,0),0xffffffff) # ASR #32
        self.assertEqual(operand(0xE1A00060,registers,0x20000000),0xC0000000) # RRX

    def test_unknown_call_and_invalid_return_rejected(self):
        inputs,flags=input_cases()[0]
        for body in ([*CALLER[:2],0xEB000010,*CALLER[3:]],
                     [*CALLER[:4],0xE12FFF1E]):
            with self.assertRaises(ValueError):evaluate(body,CALLEE,CALLER_ADDRESS,CALLEE_ADDRESS,inputs,flags)

    def test_condition_hardware_pc_and_nonstack_memory_rejected(self):
        for w in (0x15900000,0xEE010F10,0xE5900000,0xE1A0000F,0xE1A0D000):
            with self.subTest(word=w),self.assertRaises(ValueError):form(w,True,True)

    def test_uninitialized_stack_read_rejected(self):
        inputs,flags=input_cases()[0]
        with self.assertRaisesRegex(ValueError,'uninitialized'):
            evaluate([0xE51D0004]+CALLER,CALLEE,CALLER_ADDRESS-4,CALLEE_ADDRESS,inputs,flags)

    def test_body_overlap_rejected(self):
        inputs,flags=input_cases()[0]
        with self.assertRaisesRegex(ValueError,'overlapping'):
            evaluate(CALLER,CALLEE,CALLER_ADDRESS,CALLER_ADDRESS+4,inputs,flags)


if __name__=='__main__':unittest.main()
