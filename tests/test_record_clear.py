"""Public/authored source facts and strict transcript counterexamples only."""
import importlib.util
from pathlib import Path
import struct
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
import prepare_authored_record_clear as fixture
spec = importlib.util.spec_from_file_location('record_check', Path(__file__).with_name('check_record_clear.py'))
checker = importlib.util.module_from_spec(spec)
spec.loader.exec_module(checker)


class RecordClearChecks(unittest.TestCase):
    def transcript(self, mode):
        lines = []
        requests = {(0, 1):86, (0, 2):87, (0, 4):89, (1, 1):85, (1, 2):85, (1, 4):85}
        for c in (0, 1):
            for first in (0, 1):
                for q in (1, 2, 4):
                    for f in range(4):
                        key = 'case=%u first=%u quantum=%u fixture=%u' % (c, first, q, f)
                        deadline = 2026+requests[first, q]
                        history = (501, 505) if mode == 4 else (6, 10)
                        lines.append('AUTHORED_EXMEM_OLD_CHECKPOINT_PASS '+key+' steps=141 history=%u now=1143 deadline=%u pending=1' % (history[0], deadline))
                        lines.append('AUTHORED_EXMEM_CASE_PASS '+key+' steps=149 cpu0=128 cpu1=21 io=4 history=%u now=1151 deadline=%u pending=1' % (history[1], deadline))
                        values = (8, 14, 3, 0) if mode == 2 else (32, 16, 7, 2)
                        lines.append('RECORD_CLEAR_CASE '+key+' retired=%u data=%u events=%u helpers=%u pending=1 mode=%u' % (*values, mode))
        return lines+['AUTHORED_EXMEM_HANDOFF_PASS cases=48 root_unchanged=1 unknown_not_inputs=1',
                      'AUTHORED_RECORD_CLEAR_PASS cases=48 mode=%u original_execution=0' % mode]

    def test_all_four_authored_matrices(self):
        for mode in (1, 2, 4, 5):
            self.assertEqual(len(checker.validate('\n'.join(self.transcript(mode)), mode)), 48)

    def test_missing_duplicate_out_of_order_and_original_markers_reject(self):
        rows = self.transcript(1)
        bad = [rows[:-1], rows+rows[-1:], rows[1:], ['noise']+rows,
               rows[:3]+rows, rows[:3]+rows[6:]+rows[-3:], rows[:]]
        bad[-1][2], bad[-1][5] = bad[-1][5], bad[-1][2]
        for old, new in [('retired=32','retired=31'), ('data=16','data=15'),
                         ('events=7','events=6'), ('helpers=2','helpers=1'),
                         ('pending=1','pending=0'), ('history=10','history=9'),
                         ('original_execution=0','original_execution=1'), ('AUTHORED_','NATIVE_')]:
            bad.append([line.replace(old, new) for line in rows])
        for lines in bad:
            with self.assertRaises(ValueError): checker.validate('\n'.join(lines), 1)
        for mode in (False, None, 3, 0):
            with self.assertRaises(ValueError): checker.validate('\n'.join(rows), mode)

    def test_fixture_has_authored_call_literal_stack_and_untranslated_stop(self):
        image, entries, blocks = fixture.fixture()
        self.assertEqual(len(image), 1024)
        self.assertEqual(struct.unpack_from('<I', image, 1020)[0], fixture.BASE+832)
        self.assertEqual(struct.unpack_from('<I', image, 832)[0], 0xe92d41f0)
        self.assertEqual(struct.unpack_from('<I', image, 896)[0], 0xe8bd81f0)
        self.assertEqual(struct.unpack_from('<I', image, 772)[0], 0xe7f000f0)
        self.assertFalse(any(pc <= fixture.BASE+772 < pc+size for _, pc, _, size in entries))
        self.assertEqual([len(w) for _, _, w in blocks[-6:]], [1, 3, 4, 13, 5, 6])
        self.assertEqual(fixture.capture(ROOT, fixture.ROOTS), fixture.SNAPSHOT)

    def test_continuation_inputs_are_in_both_source_inventories(self):
        import prepare_exmem_proposal
        import prepare_native_exmem
        for module in (prepare_exmem_proposal, prepare_native_exmem):
            snapshot = module.source_snapshot()
            for name in ('tests/authored_record_clear.inc', 'tests/check_record_clear.py',
                         'tests/test_record_clear.py', 'tests/RECORD_CLEAR_CASES.md',
                         'runtime/ivalice_native_continuation.c', 'runtime/ivalice_native_continuation.h'):
                self.assertIn(name, snapshot['support'])
            self.assertIn('tools/prepare_authored_record_clear.py', snapshot['python']['sources'])


if __name__ == '__main__': unittest.main()
