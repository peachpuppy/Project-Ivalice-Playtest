"""Authored checks for literal-callback overlay roots; no guest inputs."""
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import prepare_private_overlay_literal_roots as literal

LOAD = 0x02132fc0
PUSH = 0xe92d4008   # stmdb sp!,{r3,lr}
POP = 0xe8bd8008    # ldmia sp!,{r3,pc}
NOP = 0xe1a00000


def image(*values):
    return b''.join(struct.pack('<I', value) for value in values)


def ldr_literal(pc, literal_address, rd=0, cond=0xe):
    offset = literal_address - (pc + 8)
    up = 1 if offset >= 0 else 0
    return (cond << 28) | 0x051f0000 | (up << 23) | (rd << 12) | (abs(offset) & 0xfff)


class LiteralRoots(unittest.TestCase):
    def test_loaded_literal_to_prologue_is_a_root(self):
        # 0: ldr r0,[pc,#..] -> literal at +12 ; 4: nop ; 8: pop ; 12: literal -> function at +16
        words = [ldr_literal(LOAD, LOAD + 12), NOP, POP, LOAD + 16, PUSH, POP]
        roots = literal.literal_roots(image(*words), LOAD)
        self.assertEqual(sorted(roots), [LOAD + 16])
        self.assertEqual(roots[LOAD + 16], [dict(ldr=LOAD, literal=LOAD + 12)])

    def test_unreferenced_pointer_word_is_not_a_root(self):
        words = [NOP, NOP, LOAD + 12, PUSH, POP]
        self.assertEqual(literal.literal_roots(image(*words), LOAD), {})

    def test_target_without_prologue_is_not_a_root(self):
        words = [ldr_literal(LOAD, LOAD + 8), POP, LOAD + 12, NOP, POP]
        self.assertEqual(literal.literal_roots(image(*words), LOAD), {})

    def test_out_of_image_and_misaligned_targets_are_rejected(self):
        words = [ldr_literal(LOAD, LOAD + 12), ldr_literal(LOAD + 4, LOAD + 16), POP,
                 LOAD + 0x100000, LOAD + 18, PUSH]
        self.assertEqual(literal.literal_roots(image(*words), LOAD), {})

    def test_negative_offset_literal(self):
        words = [LOAD + 8, POP, PUSH, ldr_literal(LOAD + 12, LOAD), POP]
        self.assertEqual(sorted(literal.literal_roots(image(*words), LOAD)), [LOAD + 8])

    def test_unconditional_space_and_store_are_not_loads(self):
        self.assertFalse(literal.is_ldr_literal(0xf51f0000))
        self.assertFalse(literal.is_ldr_literal(0xe50f0000))   # STR to pc-relative
        self.assertFalse(literal.is_ldr_literal(0xe55f0000))   # LDRB literal
        self.assertTrue(literal.is_ldr_literal(0x051f1004))

    def test_push_requires_lr_and_al_condition(self):
        self.assertTrue(literal.is_push_lr(0xe92d4ff8))
        self.assertFalse(literal.is_push_lr(0xe92d0ff8))   # no LR
        self.assertFalse(literal.is_push_lr(0x092d4008))   # conditional


if __name__ == '__main__':
    unittest.main()
