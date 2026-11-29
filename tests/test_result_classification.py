"""Public synthetic arithmetic/source checks, never a guest evaluator."""
import hashlib
import json
from pathlib import Path
import re
import struct
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import prepare_authored_result_classification as authored
from native_arm_admission import metadata


class ResultClassificationTests(unittest.TestCase):
    def test_literal_oracle(self):
        raw = (ROOT / 'tests/fixtures/result-classification-v1/oracle.inc').read_bytes()
        self.assertEqual(hashlib.sha256(raw).hexdigest(), authored.ORACLE_SHA)
        rows = re.findall(r'\{(0x[0-9a-f]+|[0-9]+)u, (0x[0-9a-f]+|[0-9]+)u, ([01])u\}', raw.decode())
        self.assertEqual(len(rows), 6)
        for word, nz, edge in rows:
            value = int(word, 0)
            expected_nz = (0x80000000 if value >= 2**31 else 0) | (0x40000000 if not value else 0)
            self.assertEqual(int(nz, 0), expected_nz)
            self.assertEqual(int(edge), int(value != 0))
            for flags in range(16):
                for known in range(16):
                    old = flags * 2**28
                    result = (old & 0x3fffffff) | int(nz, 0)
                    self.assertEqual(result & 0x30000000, old & 0x30000000)
                    new_known = known * 2**28 | 0xc0000000
                    self.assertEqual(new_known & 0x30000000, known * 2**28 & 0x30000000)

    def test_fixed_authored_coverage(self):
        image, entries = authored.fixture()
        self.assertEqual(entries, [('classify_copy', 0x1000, 'arm', 4),
                                  ('classify_branch', 0x1004, 'arm', 4),
                                  ('unused_delay', 0x6000, 'thumb', 4)])
        copy, branch = struct.unpack_from('<II', image)
        self.assertEqual(metadata(copy), dict(reads=1, writes=64, flags_required=0,
            kind='data', memory_width=0, register_list=0))
        self.assertEqual(metadata(branch), dict(reads=0, writes=0, flags_required=0x40000000,
            kind='branch', memory_width=0, register_list=0))
        self.assertEqual(0x1004 + 8 + 4 * (branch & 0xffffff), 0x1040)
        self.assertEqual(struct.unpack_from('<I', image, 8)[0], 0xe3500000)
        self.assertEqual(struct.unpack_from('<I', image, 0x40)[0], 0xe3500000)

    def test_emission_rejects_extra_site_and_wrong_flags(self):
        prefix = '/* 00001000 00001000 A */ '
        suffix = '\n/* 00001004 00001004 A */\n/* 00006000 00006000 T */\n/* 00006002 00006002 T */'
        good = prefix + authored.COPY_TAIL + 'runtime_tick(1);' + suffix
        authored.check_copy_tail(good)
        for text in [good.replace('arm_set_nzc_logic', 'arm_set_nzcv_add'),
                     good.replace('g_cpu.R[6]', 'g_cpu.R[7]'),
                     good.replace('_op2_00001000 = _rm_00001000;', '_op2_00001000 = _rm_00001000 << 1;'),
                     good + '\n/* 00001040 00001040 A */']:
            with self.assertRaises(ValueError):
                authored.check_copy_tail(text)

    def test_accounting_oracle_and_full_body_rejection(self):
        raw = (ROOT / authored.ACCOUNTING_PATH).read_bytes()
        self.assertEqual(hashlib.sha256(raw).hexdigest(), authored.ACCOUNTING_SHA)
        model = json.loads(raw)
        # Independently recompute this published checked model, not measured output.
        for pc, name in [(0x1000, 'copy'), (0x1004, 'branch')]:
            packed = 0x08120001 | (0x100 if (pc + 8) % 32 else 0x300)
            self.assertEqual(packed, int(model['code_fetch']['packed_' + name], 0))
            self.assertEqual(packed & 255, 1)  # Published class shift0, no ITCM override.
        num_c, num_d, num_i, has_data = 1, 0, 0, 0
        combined = num_c + num_i if num_i else num_c
        self.assertEqual((num_d, has_data), (0, 0))
        self.assertEqual(combined + combined, model['zero_outcome_cycle_delta'])
        self.assertEqual(combined + model['taken_refill_model_constant'], model['nonzero_outcome_cycle_delta'])
        path = 0x12345678
        for pc in (0x1000, 0x1004):
            path = ((path ^ pc) * 16777619) % 2**32
            key = 'after_copy_path_cpu0' if pc == 0x1000 else 'final_path_cpu0'
            self.assertEqual(path, int(model['expected'][key], 0))
        self.assertEqual(path, 0xc20f4d84)
        incomplete = '/* 00001000 00001000 A */' + authored.COPY_TAIL + 'runtime_tick(99);' + \
            '\n/* 00001004 00001004 A */\n/* 00006000 00006000 T */\n/* 00006002 00006002 T */'
        authored.check_copy_tail(incomplete)
        with self.assertRaises(ValueError):
            authored.check_emission(incomplete)

    def test_checkout_line_ending_identity(self):
        raw = (ROOT / 'tests/fixtures/result-classification-v1/oracle.inc').read_bytes()
        self.assertNotIn(b'\r', raw)
        self.assertIn('tests/fixtures/result-classification-v1/** text eol=lf',
                      (ROOT / '.gitattributes').read_text())
        self.assertEqual(authored.canonical_source_digest(raw), authored.ORACLE_SHA)
        self.assertEqual(authored.canonical_source_digest(raw.replace(b'\n', b'\r\n')), authored.ORACLE_SHA)
        model = authored.accounting()
        self.assertIn('checked_runtime_header_canonical_lf_sha256', model)
        self.assertNotIn('checked_runtime_header_sha256', model)


if __name__ == '__main__':
    unittest.main()
