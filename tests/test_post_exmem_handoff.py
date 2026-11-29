"""Authored host metadata only: no private bytes, decoder or original execution."""
from copy import deepcopy
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from post_exmem_handoff import assess


def rows():
    result = []
    for c in (0, 1):
        for f in (0, 1):
            for q in (1, 2, 4):
                for fixture in 'ABCD':
                    result.append({'case': c, 'first': f, 'quantum': q, 'fixture': fixture,
                        'origin': {'ticks': 100, 'turns': 200, 'steps': [10, 20], 'memory': [30, 40], 'history': 100},
                        'endpoint': {'ticks': 249, 'turns': 349, 'steps': [138, 41], 'memory': [92, 51], 'history': 122},
                        'limits': {'origin_budget': 4096, 'journal': 512, 'world_batch': 256, 'process_seconds': 40},
                        'pending_gap': 10 + q, 'argument_known': [True] * 4,
                        'control_known': True, 'frame_depths': [3, 3], 'actual_state_serialized': False})
    return result


class HandoffTests(unittest.TestCase):
    def test_accounting_envelope_does_not_admit_execution(self):
        result = assess(rows())
        self.assertEqual(result['remaining_cpu_steps'], [3968, 4075])
        self.assertEqual(result['remaining_memory_ops'], [4034, 4085])
        self.assertEqual(result['remaining_journal_min'], 390)
        self.assertEqual(result['local_tick_envelope_without_completion'], 10)
        self.assertFalse(result['execution_admitted'])
        self.assertFalse(result['target_resolved'])
        self.assertTrue(result['requires_actual_native_handoff'])

    def test_exact_one_tick_gap_allows_zero_continuation_ticks(self):
        data = rows(); data[0]['pending_gap'] = 1
        self.assertEqual(assess(data)['local_tick_envelope_without_completion'], 0)

    def test_unknown_argument_is_retained_as_unknown(self):
        data = rows(); data[0]['argument_known'][2] = False
        result = assess(data)
        self.assertEqual(result['missing_argument_indices'], [2])
        self.assertFalse(result['known_arguments_prove_callee_inputs'])

    def test_missing_duplicate_and_unknown_key_reject(self):
        for kind in ('missing', 'duplicate', 'quantum', 'bool'):
            with self.subTest(kind=kind):
                data = rows()
                if kind == 'missing': data.pop()
                if kind == 'duplicate': data[-1] = deepcopy(data[0])
                if kind == 'quantum': data[0]['quantum'] = 3
                if kind == 'bool': data[0]['first'] = False
                with self.assertRaises(ValueError): assess(data)

    def test_renewed_caps_boolean_and_wrong_counters_reject(self):
        for kind in ('budget', 'timeout', 'bool', 'steps', 'memory', 'turns', 'journal'):
            with self.subTest(kind=kind):
                data = rows(); row = data[0]
                if kind == 'budget': row['limits']['origin_budget'] = 8192
                if kind == 'timeout': row['limits']['process_seconds'] = 80
                if kind == 'bool': row['endpoint']['memory'][0] = True
                if kind == 'steps': row['endpoint']['steps'][1] += 1
                if kind == 'memory': row['endpoint']['memory'][0] += 1
                if kind == 'turns': row['endpoint']['turns'] += 1
                if kind == 'journal': row['endpoint']['history'] += 1
                with self.assertRaises(ValueError): assess(data)

    def test_expired_and_out_of_budget_pending_reject(self):
        for gap in (0, -1, True, 3948):
            data = rows(); data[0]['pending_gap'] = gap
            with self.subTest(gap=gap), self.assertRaises(ValueError): assess(data)

    def test_instruction_fields_control_and_seed_claim_reject(self):
        for kind in ('instruction', 'control', 'frames', 'seed'):
            data = rows()
            if kind == 'instruction': data[0]['raw'] = 0
            if kind == 'control': data[0]['control_known'] = False
            if kind == 'frames': data[0]['frame_depths'] = [0, 3]
            if kind == 'seed': data[0]['actual_state_serialized'] = True
            with self.subTest(kind=kind), self.assertRaises(ValueError): assess(data)

    def test_absolute_counter_cap_overflow_rejects(self):
        data = rows(); start = (1 << 64) - 300
        data[0]['origin']['ticks'] = start; data[0]['endpoint']['ticks'] = start + 149
        with self.assertRaisesRegex(ValueError, 'overflow'): assess(data)


if __name__ == '__main__':
    unittest.main()
