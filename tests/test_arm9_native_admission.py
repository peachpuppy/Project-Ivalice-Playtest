"""Authored encodings only: admission metadata cannot execute instructions."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from native_arm_admission import metadata,require_inputs
from arm7_admission_rules import ALL,C,Z
from audit_arm7_sync_entry import entry_registers

class NativeAdmissionTests(unittest.TestCase):
    def test_unknown_pointer_and_data(self):
        for word,mask in ((0xe5910000,2),(0xe5810000,3),(0xe1d100b0,2),(0xe5d10000,2)):
            self.assertEqual(metadata(word)['reads'],mask)
            require_inputs(word,mask,ALL)
            with self.assertRaisesRegex(ValueError,'input'):require_inputs(word,0,ALL)
    def test_conditions_carry_and_status(self):
        for word,need in ((0x03a00000,Z),(0xe2a00000,C),(0xe1a00061,C),(0xe10f4000,ALL)):
            self.assertEqual(metadata(word)['flags_required'],need)
            with self.assertRaisesRegex(ValueError,'predicate'):require_inputs(word,0xffff,0)
        for word in (0xe14f4000,0xe169f004,0xef000003,0xfa000000):
            with self.assertRaises(ValueError):metadata(word)
    def test_operand_roles(self):
        self.assertEqual(metadata(0xe3a01000)['reads'],0)
        self.assertEqual(metadata(0xe0210293)['reads'],(1<<3)|(1<<2)|(1<<0)) # MLA
        self.assertEqual(metadata(0xe1a00211)['reads'],6) # register-controlled shift
        self.assertEqual(metadata(0xe121f004)['reads'],1<<4)
        self.assertEqual(metadata(0xe2811004)['writes'],2)
    def test_stack_unknown_save_is_not_generic_store(self):
        self.assertEqual(metadata(0xe92d4010)['reads'],1<<13)
        self.assertEqual(metadata(0xe8bd8010)['kind'],'return')
        self.assertEqual(metadata(0xe8a04010)['reads'],1|(1<<4)|(1<<14))
        with self.assertRaises(ValueError):metadata(0xe8b18001)
    def test_calls_and_returns_are_typed(self):
        self.assertEqual(metadata(0xeb000000)['kind'],'call')
        self.assertEqual(metadata(0xe12fff1e)['kind'],'return')
        self.assertEqual(metadata(0xe12fff10)['kind'],'tail')
        self.assertEqual(metadata(0xeafffffe)['kind'],'branch')
    def test_root_sentinel_is_not_known_original_lr(self):
        summary={'registers':list(range(16)),'known_registers':[0,13,14,15]}
        initial=entry_registers(summary)
        self.assertIsNone(initial[14]);self.assertIsNone(initial[1])
        self.assertEqual(initial[13],13);self.assertIn(14,summary['known_registers'])

if __name__=='__main__':unittest.main()
