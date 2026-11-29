"""Authored ARM signed-load cases for the offline reference."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from arm9_init_reference import evaluate


class SignedLoadTests(unittest.TestCase):
    def run_word(self, instruction, data, **options):
        return evaluate([{'pc': 0x1000, 'raw': instruction}], [], 0x1000,
                        0x1004, [], data, 0x8000, initial_regs={1: 0x8012},
                        initial_psr=0xA00000DF, step_limit=1, **options)

    def test_offset_width_and_sign(self):
        # LDRSB r0,[r1,#0x12] and LDRSH r0,[r1,#-0x12].
        for word, offset, width, value, expected in (
            (0xE1D101D2, 0x24, 1, 0x7f, 0x7f),
            (0xE1D101D2, 0x24, 1, 0x80, 0xffffff80),
            (0xE1D101D2, 0x24, 1, 0xff, 0xffffffff),
            (0xE15101F2, 0, 2, 0x7fff, 0x7fff),
            (0xE15101F2, 0, 2, 0x8000, 0xffff8000),
            (0xE15101F2, 0, 2, 0xffff, 0xffffffff),
        ):
            with self.subTest(word=hex(word), value=hex(value)):
                data = bytearray(0x26)
                data[offset:offset + width] = value.to_bytes(width, 'little')
                result = self.run_word(word, data, analysis_signed_offset_loads=True)
                self.assertEqual(result['registers'][:2], [expected, 0x8012])
                self.assertEqual(result['reads'], [
                    {'address': 0x8000 + offset, 'width': width, 'value': value}])
                self.assertEqual(result['write_ranges'], [])
                self.assertEqual(result['flags'], 0xA00000DF)

    def test_excluded_encodings_and_alignment(self):
        for word in (0xE1C101D2, 0xE1F101D2, 0xE0D101D2, 0xE19100D2, 0xE1D1F1D2,
                     0xE1D100F1):
            with self.subTest(word=hex(word)), self.assertRaises(ValueError):
                self.run_word(word, bytes(0x26), analysis_signed_offset_loads=True)

    def test_default_reference_scope(self):
        for word in (0xE1D101D2, 0xE15101F2):
            with self.subTest(word=hex(word)), self.assertRaisesRegex(ValueError, 'unsupported'):
                self.run_word(word, bytes(0x26))


if __name__ == '__main__':
    unittest.main()
