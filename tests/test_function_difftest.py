"""Checks for the function-level differential-test tools. Authored data only.

The end-to-end synthetic run needs the pinned translator build and a C
compiler, so it only runs when IVALICE_RUN_DIFFTEST=1 is set.
"""
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools' / 'difftest'))
sys.path.insert(0, str(ROOT / 'tools'))

import armasm  # noqa: E402
import guest_functions as gf  # noqa: E402
from synthetic_suite import build_suite  # noqa: E402


class EncoderTests(unittest.TestCase):
    def test_known_encodings(self):
        self.assertEqual(armasm.dp('add', 0, 1, rm=2, s=True), 0xE0910002)
        self.assertEqual(armasm.dp('mov', 0, 0, rm=1, shift='lsr', amt=0, s=True), 0xE1B00021)
        self.assertEqual(armasm.mem(True, 0, 1), 0xE5910000)
        self.assertEqual(armasm.memh('ldrsh', 0, 1), 0xE1D100F0)
        self.assertEqual(armasm.push([0, 1, 14]), 0xE92D4003)
        self.assertEqual(armasm.clz(0, 1), 0xE16F0F11)
        self.assertEqual(armasm.t_addsub(False, 0, 1, imm=3), 0x1CC8)
        self.assertEqual(armasm.t_pop([0], pc=True), 0xBD01)

    def test_immediate_must_be_encodable(self):
        self.assertEqual(armasm.encode_imm(0xff000000), 0x4ff)
        with self.assertRaises(ValueError):
            armasm.encode_imm(0x101)


class DiscoveryTests(unittest.TestCase):
    def setUp(self):
        self.image, self.base, self.functions = build_suite(random_blocks=2)
        # Every payload instruction is "translated" for this test.
        self.entries = {}
        for start, end, thumb, _ in self.functions:
            for a in range(start, end, 2 if thumb else 4):
                self.entries[(a, thumb)] = 4

    def test_finds_prologue_functions_and_shapes(self):
        found = {(f['start'], f['thumb']): f for f in gf.discover(self.image, self.base, self.entries)}
        by_name = {name: (start, thumb) for start, end, thumb, name in self.functions}
        frame = found[by_name['stack_frame_roundtrip']]
        self.assertEqual(frame['class'], 'leaf')
        self.assertEqual(found[by_name['direct_calls_stubbed']]['class'], 'calls')
        self.assertEqual(found[by_name['thumb_bl_calls']]['class'], 'calls')

    def test_jump_table_is_indirect(self):
        start = [s for s, e, t, n in self.functions if n == 'jump_table_ldr_pc'][0]
        instructions, halves, end, props = gf.explore(gf.Image(self.image, self.base), start, False, set(),
                                                      self.entries)
        self.assertEqual(gf.classify(props), 'indirect')

    def test_untranslated_call_sites_are_ignored(self):
        word = armasm.branch(0x02000000, 0x02000010, link=True)
        image = struct.pack('<5I', word, armasm.BX_LR, 0, 0, armasm.BX_LR)
        self.assertEqual(gf.call_targets(gf.Image(image, 0x02000000), {}), {})
        weak = {}
        gf.call_targets(gf.Image(image, 0x02000000), {}, weak)
        self.assertIn((0x02000010, False), weak)


@unittest.skipUnless(os.environ.get('IVALICE_RUN_DIFFTEST') == '1', 'set IVALICE_RUN_DIFFTEST=1 to build and run')
class SyntheticEndToEnd(unittest.TestCase):
    def test_translated_payloads_agree_with_reference(self):
        import subprocess
        out = Path(tempfile.mkdtemp(prefix='ivalice-difftest-'))
        result = subprocess.run([sys.executable, '-B', str(ROOT / 'tools' / 'function_difftest.py'), 'synthetic',
                                 '--out', str(out), '--cases', '16', '--unaligned-rule', 'armv4'])
        self.assertEqual(result.returncode, 0)


if __name__ == '__main__':
    unittest.main()
