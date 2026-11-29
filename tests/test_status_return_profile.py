"""Authored encoding/topology controls; no private reads or native execution."""
import copy
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from prepare_authored_status_route import fixture
from status_return_profile import derive, immediate, SCOPE, check_status_emission


def authored():
    _, _, blocks = fixture()
    rows = [{'pc': pc+4*i, 'raw': word} for _, pc, words in blocks for i, word in enumerate(words)]
    rows += [{'pc': 0x500c, 'raw': 0xe2000080}, {'pc': 0x5010, 'raw': 0xe12fff1e}]
    literals = [{'address': 0x1018, 'source_word': 0x24681000},
                {'address': 0x200c, 'source_word': 0x3000}]
    stops = {0x1010: 0xe1a00000, 0x3018: 0xe1a00000, 0x4104: 0xe1a05000}
    return rows, literals, stops, 0x6000


class Profile(unittest.TestCase):
    def test_exact_emitted_status_block(self):
        # Independently copied normal authored emitter layout, not a generated
        # expected string produced by the validator being tested.
        normal = '''/* 00005008  00005008 A msr cpsr_c,r1 */
g_cpu.R[15] = 0x00005008u;
if (runtime_should_yield()) return;
++g_insn_count[g_nds_active];
if (g_insn_hook_armed) runtime_insn_slow();
uint32_t _cyc_00005008 = 1u;
uint32_t _code_00005008 = nds_code_numc(0x00005008u, NDS_ARM9_CODE_K(0x00005008u, 0));
uint32_t _data_00005008 = 0u;
uint32_t _int_00005008 = 0u;
_cyc_00005008 = 1u;
_int_00005008 = 0u;
uint32_t _msrv_00005008;
_msrv_00005008 = g_cpu.R[1];
if ((g_cpu.cpsr & 0x1Fu) != 0x10u && ((g_cpu.cpsr ^ _msrv_00005008) & 0x1Fu) == 0u) {
g_cpu.cpsr = (g_cpu.cpsr & ~0x000000FFu) | (_msrv_00005008 & 0x000000FFu);
} else { runtime_msr_cpsr(_msrv_00005008, 1u); }
g_cpu.R[15] = 0x0000500Cu;
runtime_tick(1u);'''
        self.assertEqual(check_status_emission(normal, 0x5008), 255)
        self.assertEqual(check_status_emission(normal.replace('\n', '\r\n    '), 0x5008), 255)
        bad = [normal.replace('uint32_t _msrv', 'g_cpu.R[2]=0xDEADBEEFu;\nuint32_t _msrv'),
               normal.replace('if (runtime_should_yield())', 'g_cpu.R[2]=9u;\nif (runtime_should_yield())'),
               normal.replace('runtime_tick(', 'g_cpu.R[2]=9u;runtime_tick('),
               normal+normal, normal.replace('0x000000FFu', '0xFFFFFFFFu'),
               normal.replace('g_cpu.R[15]', 'g_CPU.R[15]', 1),
               normal.replace('if (runtime_should_yield()) return;', ''),
               normal.replace('cpsr_c,r1', 'cpsr_c,r2')]
        for text in bad:
            with self.assertRaises(ValueError): check_status_emission(text, 0x5008)

    def test_closed_authored_shape(self):
        profile = derive(*authored())
        self.assertEqual(len(profile['next']), 25)
        self.assertEqual(profile['next'][-1], 0x4104)
        self.assertEqual(sum(profile['data_per_step']), 16)
        self.assertEqual(profile['event_offsets'], [3, 6, 12, 19, 24])
        self.assertEqual(profile['metadata'][-1]['kind'], 'return')
        self.assertEqual(profile['caller_value'], 2)
        self.assertEqual(SCOPE['local'], [64, 32, 8])

    def test_permuted_copies_and_immediate(self):
        args = list(authored()); rows = args[0]
        rows[1]['raw'] = 0xe3a00401  # independently authored ROR8(1)=0x01000000
        rows[14:18] = [dict(pc=rows[14+i]['pc'], raw=word) for i, word in enumerate(
            (0xe1b06003, 0xe1a04000, 0xe1a05001, 0xe1a07002))]
        p = derive(*args)
        self.assertEqual(p['nested_copy'][0], [6, 3])
        self.assertEqual(p['caller_value'], 0x01000000)
        self.assertEqual(immediate(0), 0)
        self.assertEqual(immediate(0xff), 255)

    def test_mutated_instruction_rejects(self):
        for index, value in ((5, 0xe1a0300a), (18, 0xea000039), (20, 0xe14f0000),
                             (21, 0xe3901080), (22, 0xe129f001),
                             (23, 0xe2100080), (24, 0xe12fff1c),
                             (7, 0xe92d01f0), (13, 0xe92d43f0),
                             (14, 0xe1a04001), (17, 0xe1b06002)):
            with self.subTest(index=index):
                args = copy.deepcopy(authored()); args[0][index]['raw'] = value
                with self.assertRaises(ValueError): derive(*args)

    def test_topology_and_literal_rejects(self):
        for fault in range(6):
            args = copy.deepcopy(authored())
            if fault == 0: args[0][24]['pc'] += 4
            if fault == 1: args[0][4]['pc'] = args[0][0]['pc']
            if fault == 2: args[1][1]['source_word'] += 4
            if fault == 3: args[1][0]['address'] = args[0][0]['pc']
            if fault == 4: args[2][0x4108] = args[2].pop(0x4104)
            if fault == 5: args = list(args); args[3] |= 1
            with self.subTest(fault=fault), self.assertRaises(ValueError): derive(*args)


if __name__ == '__main__': unittest.main()
