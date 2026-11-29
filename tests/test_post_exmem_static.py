"""Authored decoder-shaped data, never original words or private inputs."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from post_exmem_static import graph, zero_comparison_edges, stack_contract, checked_buffer_offset


def row(pc, op='mov', **fields):
    data = dict(pc=pc, op=op, cond=14, undefined=0, call=0, indirect=0,
                ret=0, pcwrite=0, brn=0, regs=0, target=0)
    data.update(fields)
    return data


class StaticGraphTests(unittest.TestCase):
    def test_conditional_return_keeps_false_path_without_deciding_predicate(self):
        rows = {0: row(0, 'LDM', cond=1, brn=13, regs=0x8010),
                4: row(4), 8: row(8, 'bx', indirect=1, ret=1)}
        result = graph(rows, 0, 0, 32)
        self.assertEqual(result['visited'], [0, 4, 8])
        self.assertEqual(len(result['exits']), 2)
        self.assertIn({'source': 0, 'target': 4, 'kind': 'predicate_false'}, result['edges'])
        self.assertFalse(result['dynamic_path_proved'])

    def test_branch_edges_loops_and_unreachable_pool(self):
        rows = {0: row(0, 'b', cond=1, target=8), 4: row(4, 'b', target=0),
                8: row(8, 'bx', indirect=1, ret=1), 12: row(12, undefined=1)}
        result = graph(rows, 0, 0, 32)
        self.assertEqual(result['visited'], [0, 4, 8])
        self.assertEqual(result['missing'], [])

    def test_call_records_dependency_without_expanding_target_or_proving_return(self):
        rows = {0: row(0, 'bl', call=1, target=64), 4: row(4, ret=1)}
        result = graph(rows, 0, 0, 128)
        self.assertEqual(result['visited'], [0, 4])
        self.assertFalse(result['calls'][0]['callee_return_proved'])
        self.assertFalse(result['function_ownership_proved'])

    def test_only_explicitly_supplied_tail_edge_is_followed(self):
        rows = {0: row(0, 'bx', indirect=1), 16: row(16, ret=1)}
        self.assertEqual(graph(rows, 0, 0, 32)['exits'][0]['kind'], 'unresolved_indirect')
        result = graph(rows, 0, 0, 32, {0: 16})
        self.assertEqual(result['visited'], [0, 16])
        self.assertFalse(result['original_execution_admitted'])

    def test_frontier_and_unknown_exit_are_not_function_end_proof(self):
        result = graph({0: row(0)}, 0, 0, 16)
        self.assertEqual(result['missing'], [4])
        result = graph({0: row(0, 'b', target=128)}, 0, 0, 16)
        self.assertEqual(result['exits'][0]['kind'], 'outside_window')

    def test_size_mode_row_identity_and_fact_budget_reject(self):
        rows = {0: row(0), 4: row(4, ret=1)}
        for low, size in ((0, 1028), (1, 16), (0, True)):
            with self.assertRaises(ValueError): graph(rows, 0, low, size)
        with self.assertRaises(ValueError): graph(rows, 0, 0, 16, maximum=1)
        with self.assertRaises(ValueError): graph({0: row(4)}, 0, 0, 16)
        with self.assertRaises(ValueError): graph({0: row(0, cond=15)}, 0, 0, 16)
        with self.assertRaises(ValueError): graph({0: row(0, 'b', target=3)}, 0, 0, 16)

    def test_swi_is_an_unproved_service_dependency(self):
        result = graph({0: row(0, 'swi'), 4: row(4, ret=1)}, 0, 0, 16)
        self.assertFalse(result['services'][0]['completion_proved'])
        self.assertEqual(result['edges'][0]['kind'], 'requires_service_completion')

    def test_zero_branch_preserving_move_and_ne_are_labels_not_evaluation(self):
        rows = {0: row(0, 'CMP', immediate=1, imm=0),
                4: row(4, rd=0, flags=0), 8: row(8, 'b', cond=0, target=24)}
        result = zero_comparison_edges(rows, 0)
        self.assertEqual(result['zero_edge'], 24)
        self.assertEqual(result['nonzero_edge'], 12)
        self.assertEqual(result['intervening'], [4])
        self.assertFalse(result['predicate_evaluated'])
        rows[8]['cond'] = 1
        self.assertEqual(zero_comparison_edges(rows, 0)['zero_edge'], 12)
        for bad in (dict(flags=1), dict(op='bl', call=1), dict(rd=15)):
            original = dict(rows[4]); rows[4].update(bad)
            with self.assertRaises(ValueError): zero_comparison_edges(rows, 0)
            rows[4] = original
        rows[4]['pc'] = 12
        with self.assertRaises(ValueError): zero_comparison_edges(rows, 0)
        rows[4]['pc'] = 4; rows[8]['target'] = 3
        with self.assertRaises(ValueError): zero_comparison_edges(rows, 0)

    def test_intervening_move_requires_explicit_integer_zero_flags(self):
        class IntegerLike(int):
            pass

        invalid = (None, [], {}, (), set(), False, True, 0.0, 1.0,
                   '', '0', b'', 1, -1, 2, IntegerLike(0))
        for condition in (0, 1):
            rows = {0: row(0, 'cmp', immediate=1, imm=0),
                    4: row(4, rd=0, flags=0),
                    8: row(8, 'b', cond=condition, target=24)}
            del rows[4]['flags']
            with self.subTest(condition=condition, flags='omitted'), self.assertRaises(ValueError):
                zero_comparison_edges(rows, 0)
            for flags in invalid:
                rows[4]['flags'] = flags
                with self.subTest(condition=condition, flags=repr(flags), kind=type(flags).__name__), self.assertRaises(ValueError):
                    zero_comparison_edges(rows, 0)

    def test_explicit_preserving_metadata_keeps_both_associations(self):
        for condition, zero, nonzero in ((0, 24, 16), (1, 16, 24)):
            rows = {0: row(0, 'cmp', immediate=1, imm=0),
                    4: row(4, rd=0, flags=0), 8: row(8, 'MOV', rd=1, flags=0),
                    12: row(12, 'b', cond=condition, target=24)}
            result = zero_comparison_edges(rows, 0)
            self.assertEqual(result['intervening'], [4, 8])
            self.assertEqual((result['zero_edge'], result['nonzero_edge']), (zero, nonzero))
            self.assertFalse(result['predicate_evaluated'])
            # Every intervening move needs evidence; the first cannot certify the second.
            del rows[8]['flags']
            with self.assertRaises(ValueError): zero_comparison_edges(rows, 0)
        direct = {0: row(0, 'cmp', immediate=1, imm=0),
                  4: row(4, 'b', cond=0, target=24)}
        self.assertEqual(zero_comparison_edges(direct, 0)['intervening'], [])

    def test_preserving_flag_marker_does_not_admit_other_steps(self):
        for changes in (dict(flags=1), dict(op='movs'), dict(op='add'),
                        dict(cond=1), dict(rd=15), dict(pcwrite=1),
                        dict(call=1), dict(indirect=1), dict(undefined=1)):
            rows = {0: row(0, 'cmp', immediate=1, imm=0),
                    4: row(4, rd=0, flags=0), 8: row(8, 'b', cond=0, target=24)}
            rows[4].update(changes)
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                zero_comparison_edges(rows, 0)

    def test_stack_slots_and_status_rejections_are_structural_only(self):
        save = row(0, 'stm', brn=13, regs=0x4070, bl_load=0, bl_wb=1,
                   bl_pre=1, bl_add=0, raw=0)
        restore = row(4, 'ldm', brn=13, regs=0x8070, bl_load=1, bl_wb=1,
                      bl_pre=0, bl_add=1, raw=0)
        result = stack_contract(save, [restore, dict(restore, cond=1)])
        self.assertEqual(result['save_bytes'], 16)
        self.assertEqual(result['return_shapes'], 2)
        self.assertFalse(result['function_ownership_proved'])
        for bad in (dict(regs=0x8010), dict(raw=1 << 22), dict(bl_wb=0), dict(bl_add=0)):
            invalid = dict(restore); invalid.update(bad)
            with self.assertRaises(ValueError): stack_contract(save, [invalid])
        with self.assertRaises(ValueError): stack_contract(dict(save, regs=0x6070), [restore])
        with self.assertRaises(ValueError): stack_contract(dict(save, cond=1), [restore])

    def test_existing_saved_buffer_mapping_keeps_mirror_and_TCM_priority(self):
        self.assertEqual(checked_buffer_offset(0x023ffff0), 0x3ffff0)
        self.assertEqual(checked_buffer_offset(0x027ffff0), 0x3ffff0)
        self.assertEqual(checked_buffer_offset(0x027e0000), 0x400000)
        self.assertEqual(checked_buffer_offset(0x01ff8000), 0x404000)
        for bad in (True, -1, 1 << 32, 0x04000000):
            with self.subTest(address=bad), self.assertRaises(ValueError): checked_buffer_offset(bad)


if __name__ == '__main__':
    unittest.main()
