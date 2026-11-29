"""Independent reference checks using only authored, non-game instructions."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from find_arm9_leaf import operation, reference
from probe_arm9_function import test_cases as make_cases


class IndependentReferenceTests(unittest.TestCase):
    def test_add_subtract_and_negate_wrap(self):
        self.assertEqual(reference([0xE0800001],0xffffffff,1),0)
        self.assertEqual(reference([0xE0400001],0,1),0xffffffff)
        self.assertEqual(reference([0xE2600000],1,0),0xffffffff)
        self.assertEqual(reference([0xE2600000],0x80000000,0),0x80000000)

    def test_shift_signed_and_unsigned_results(self):
        # The same low 16 bits, sign-extended and zero-extended respectively.
        signed=[0xE1A00800,0xE1A00840]
        unsigned=[0xE1A00800,0xE1A00820]
        self.assertEqual(reference(signed,0x12348000,0),0xffff8000)
        self.assertEqual(reference(unsigned,0x12348000,0),0x8000)
        self.assertEqual(reference(signed,0x12347fff,0),0x7fff)

    def test_rotated_immediate_and_argument_dependence(self):
        self.assertEqual(reference([0xE3A00480],0,0),0x80000000)
        self.assertEqual(reference([0xE20000FF],0x12345678,0),0x78)
        cases=make_cases([0xE1A00080,0xE0800001])
        self.assertEqual(len(cases),16)
        for a,b,result,flags in cases:
            self.assertEqual(result,(2*a+b)&0xffffffff)

    def test_memory_flags_conditions_and_pc_are_excluded(self):
        for word in [0xE5900000,0xE5800000,0xE0900001,0x10800001,
                     0xE1A0F000,0xE1A0000F,0xE12FFF1E,0xEE010F10]:
            self.assertIsNone(operation(word))


if __name__=='__main__':
    unittest.main()
