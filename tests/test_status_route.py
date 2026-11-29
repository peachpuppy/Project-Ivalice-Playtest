"""Authored emission/identity guards only; no translator or guest execution."""
import hashlib
import json
from pathlib import Path
import sys
import unittest
import tempfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_authored_status_route as route


class StatusRouteSources(unittest.TestCase):
    def test_independent_frozen_oracle_matches_authored_shape(self):
        raw = (route.ROOT/'tests/fixtures/status-route-v1/vectors.json').read_bytes()
        self.assertEqual(hashlib.sha256(raw).hexdigest(),
                         '123d9b7bef73df8ccdb51a924836d4a7e4f35f5b77a0c152a24a2a6ee8669956')
        oracle = json.loads(raw)
        _, _, blocks = route.fixture()
        pcs = [pc+4*i for _, pc, words in blocks for i in range(len(words))]
        self.assertEqual(pcs, [int(v, 16) for v in oracle['retired_pcs']])
        self.assertEqual(len(pcs), 23)
        self.assertEqual(len(bytes.fromhex(oracle['stack']['little_endian_hex'])), 56)

    def test_inline_byte_mask_and_unreachable_field_selector_are_distinct(self):
        text = ('/* 00005008 body */\nuint32_t _msrv_00005008;\n'
                '_msrv_00005008 = g_cpu.R[1];\n'
                'if ((g_cpu.cpsr & 0x1Fu) != 0x10u && ((g_cpu.cpsr ^ _msrv_00005008) & 0x1Fu) == 0u) {\n'
                'g_cpu.cpsr = (g_cpu.cpsr & ~0x000000FFu) | (_msrv_00005008 & 0x000000FFu);\n'
                '} else { runtime_msr_cpsr(_msrv_00005008, 1u); }\n'
                'g_cpu.R[15] = 0x0000500Cu;\nruntime_tick(')
        self.assertEqual(route.check_emitted_status(text), 255)
        for before, after in (('0x000000FFu', '0xFFFFFFFFu'), ('1u);', '255u);'),
                              ('!= 0x10u', '== 0x10u'), ('== 0u)', '!= 0u)'),
                              ('g_cpu.R[1]', 'g_cpu.R[0]'),
                              ('} else {', '} else { g_cpu.cpsr = 0;'),
                              ('0x0000500Cu', '0x00005010u')):
            with self.assertRaises(ValueError):
                route.check_emitted_status(text.replace(before, after))
        with self.assertRaises(ValueError):
            route.check_emitted_status(text+text)

    def test_msr_source_selector_is_control_only_and_orr_is_non_s(self):
        _, _, blocks = route.fixture()
        status = blocks[-1][2]
        self.assertEqual(status, [0xe10f0000, 0xe3801080, 0xe121f001])
        self.assertEqual((status[1] >> 20) & 1, 0)
        self.assertEqual((status[2] >> 16) & 15, 1)
        self.assertEqual(blocks[1][2][1], 0xe3a03000)

    def test_changed_oracle_rejects_even_with_cached_manifest_before_generator(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            oracle = root/'tests/fixtures/status-route-v1/vectors.json'
            oracle.parent.mkdir(parents=True)
            oracle.write_text('{"changed":true}\n')
            out = root/'cached';out.mkdir()
            (out/'status-route-manifest.json').write_text('{"sources":{},"files":{}}')
            with patch.object(route, 'ROOT', root), patch.object(route.banks, 'prepare') as generate:
                with self.assertRaisesRegex(ValueError, 'oracle identity'):
                    route.main(root/'unused-source', out)
                generate.assert_not_called()


if __name__ == '__main__':
    unittest.main()
