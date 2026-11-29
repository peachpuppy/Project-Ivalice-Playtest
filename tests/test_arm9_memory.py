"""Authored-only independent copy proof and private-path checks."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from arm9_copy_reference import prove_copy,expected_registers
import arm9_memory_probe as probe


class CopyTests(unittest.TestCase):
    def test_block_copy_closed_form_and_register_state(self):
        words=[0xE8B0003C,0xE8A1003C]*4+[0xE12FFF1E]
        proof=prove_copy(words)
        self.assertEqual(proof['copy_bytes'],64)
        self.assertEqual(proof['transfers'],[(n,n,4) for n in range(0,64,4)])
        regs=expected_registers(proof,bytes(range(128)),0x1000,0x2000)
        self.assertEqual(regs[0],0x1040)
        self.assertEqual(regs[1],0x2040)
        self.assertEqual(regs[2],int.from_bytes(bytes(range(48,52)),'little'))

    def test_single_word_copy_return_and_no_writeback(self):
        proof=prove_copy([0xE5902000,0xE5812000,0xE1A0F00E])
        self.assertEqual(proof['copy_bytes'],4)
        self.assertEqual(expected_registers(proof,b'\x78\x56\x34\x12',0x1000,0x2000)[2],0x12345678)

    def test_conditions_flags_pc_and_unknown_pointers_rejected(self):
        for word in (0x15902000,0xE2900001,0xE590F000,0xE5922000,0xEE010F10):
            with self.subTest(word=word),self.assertRaises(ValueError):
                prove_copy([word,0xE5812000,0xE12FFF1E])

    def test_holes_and_nonidentity_copy_rejected(self):
        for words in ([0xE5902004,0xE5812000,0xE12FFF1E], [0xE5902004,0xE5812004,0xE12FFF1E]):
            with self.assertRaises(ValueError):prove_copy(words)

    def test_incomplete_or_wrong_return_rejected(self):
        for words in ([0xE5902000,0xE5812000], [0xE5902000,0xE5812000,0xE12FFF13], [0xE12FFF1E]):
            with self.assertRaises(ValueError):prove_copy(words)

    def test_ancestor_private_root_does_not_allow_repository_data(self):
        with tempfile.TemporaryDirectory(prefix='ivalice-memory-paths-') as tmp:
            root=Path(tmp).resolve();repo=root/'repo';repo.mkdir()
            with mock.patch.object(probe,'REPO',repo):
                for path in (repo/'dummy',repo/'..'/'repo'/'dummy'):
                    with self.assertRaisesRegex(RuntimeError,'outside repository'):
                        probe.private_paths(root,[path])
                self.assertEqual(probe.private_paths(root,[root/'private'/'dummy']),[root/'private'/'dummy'])


if __name__=='__main__':unittest.main()
