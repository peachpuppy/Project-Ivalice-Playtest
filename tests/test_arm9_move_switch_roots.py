"""An independently authored jump table with captured C from the pinned translator."""
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import arm9_move_switch_roots as switch
import arm_inline_switch_roots as adjacent
import prepare_private_overlay_frontier as frontier
import prepare_private_overlay_roots as rooted


BASE = 0x02028000
NAME = 'copy_cpu0_1'
HERE = Path(__file__).resolve().parent / 'fixtures' / 'arm9-move-switch-v1'


def payload():
    # All case branches land at a single authored BX LR after the table.
    words = [0xe352000d, 0xe3a06000, 0x908ff102, 0xe12fff1e]
    words += [0xea000000 | ((12-i) & 0xffffff) for i in range(14)]
    words += [0xe12fff1e]
    return struct.pack('<19I', *words)


def bank(raw, count):
    return dict(id=NAME, cpu=0, source_kind='owned_rom_overlay', entry_count=count,
                root_evidence_kind='static_loader_direct_entry', overlay_table_index=3,
                file_id=11, overlay_id=5, overlay_sha256=hashlib.sha256(raw).hexdigest(),
                runtime_start=BASE, size=len(raw), source_rom_offset=0x1000, source_start=0x1000)


def translate(exe, directory, raw):
    if hashlib.sha256(exe.read_bytes()).hexdigest() != rooted.region.PIN_SHA256:
        raise ValueError('pinned translator binary required')
    cfg, binary = directory / 'input.toml', directory / 'authored.bin'
    binary.write_bytes(raw)
    rooted.write_config(cfg, NAME, bank(raw, 0), raw, [dict(address=BASE, mode='arm')])
    subprocess.run([str(exe), '--config', str(cfg), '--bin', str(binary), '--out', str(directory),
                    '--bank', NAME, '--validate-live-bytes', '--inline-leaf-max-insns', '0'],
                   cwd=directory, env=dict(os.environ, NDSRECOMP_NO_RELOC_SCAN='1'), check=True,
                   capture_output=True, timeout=30)
    return read_fixture(directory)


def read_fixture(directory):
    return tuple((directory / (NAME+suffix)).read_text(encoding='utf-8') for suffix in ('.c', '_dispatch.c'))


class MoveSwitch(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source, cls.dispatch = read_fixture(HERE)
        cls.raw = payload()
        cls.own = switch.inventory._dispatch(NAME, cls.dispatch, cls.raw, BASE)
        cls.bank = bank(cls.raw, len(cls.own))

    def collect(self, *, raw=None, source=None, dispatch=None, known=None, **kwargs):
        raw = self.raw if raw is None else raw
        return switch.plan(bank(raw, len(self.own)), raw, self.source if source is None else source,
                           self.dispatch if dispatch is None else dispatch,
                           self.own if known is None else known, **kwargs)

    def test_exact_fourteen_slots_with_typed_novelty(self):
        targets = {BASE+16+4*i for i in range(14)}
        known = self.own | {(BASE+16, 'arm'), (BASE+20, 'thumb')}
        seeds, sites = self.collect(known=known)
        self.assertEqual(seeds, {(a, 'arm') for a in targets} - known)
        self.assertEqual(len(sites), 1)
        self.assertEqual(sites[0]['cases'], sorted(targets))
        self.assertEqual(sites[0]['case_kinds'], ['direct_branch']*14)
        self.assertEqual(sites[0]['instruction_words'], [0xe352000d, 0xe3a06000, 0x908ff102])
        self.assertEqual(sites[0]['proof_kind'], switch.PROOF_KIND)
        self.assertEqual(adjacent.collect(self.source, known, self.raw, BASE), (set(), []))

    def test_complete_table_and_bounds(self):
        for slot in (0, 7, 13):
            for invalid in (0xeb000009, 0x1a00000a, 0xe8bda010, 0xe8fd8010, 0xe8bd4000):
                raw = bytearray(self.raw)
                struct.pack_into('<I', raw, 16+slot*4, invalid)
                with self.subTest(slot=slot, word=hex(invalid)):
                    self.assertEqual(self.collect(raw=bytes(raw)), (set(), []))
        self.assertEqual(self.collect(raw=self.raw[:71]), (set(), []))
        self.assertEqual(self.collect(max_cases=13), (set(), []))
        for invalid in (0, True, 257):
            with self.assertRaises(ValueError):
                self.collect(max_cases=invalid)
        raw = bytearray(self.raw)
        struct.pack_into('<I', raw, 24, 0xe8bd8010)
        seeds, sites = self.collect(raw=bytes(raw))
        self.assertIn((BASE+24, 'arm'), seeds)
        self.assertEqual(sites[0]['case_kinds'][2], 'stack_return')

    def test_effects_must_execute_in_sequence(self):
        for old, new in (
                ('arm_set_nzcv_sub(', 'different_sub('),
                ('g_cpu.R[6] = _r_02028004;', 'g_cpu.R[2] = _r_02028004;'),
                ('g_cpu.R[6] = _r_02028004;', 'g_cpu.R[6] = _r_02028004; g_cpu.cpsr ^= 4;'),
                ('L_02028004:', 'return;\nL_02028004:'),
                ('L_02028008:', 'if (g_cpu.R[1]) return;\nL_02028008:'),
                ('L_02028004:', '}\nvoid split(void) {\nL_02028004:'),
                ('arm_cond_passes_i(0x9u)', 'arm_cond_passes_i(0x8u)'),
                ('_rm_02028008 << 2;', '_rm_02028008 << 1;'),
                ('runtime_dispatch(_pc_02028008);', '/* runtime_dispatch(_pc_02028008); */')):
            with self.subTest(old=old, new=new):
                self.assertIn(old, self.source)
                self.assertEqual(self.collect(source=self.source.replace(old, new)), (set(), []))

    def test_registration_identity_and_original_bytes_required(self):
        with self.assertRaises(ValueError):
            self.collect(known=self.own-{(BASE+4, 'arm')})
        with self.assertRaises(ValueError):
            switch.plan(dict(self.bank, overlay_sha256='0'*64), self.raw, self.source, self.dispatch, self.own)
        with self.assertRaises(ValueError):
            switch.plan(dict(self.bank, root_evidence_kind=None), self.raw, self.source, self.dispatch, self.own)
        # Mutate a registered word without changing the corresponding retained C byte array.
        raw = bytearray(self.raw)
        raw[4] = 1
        with self.assertRaises(ValueError):
            self.collect(raw=bytes(raw))

    def test_emitting_owner_mode_and_exact_bytes_for_pruned_rows(self):
        target = '    {0x02028004u, 0u, copy_cpu0_1_static_root_0, &g_validation_copy_cpu0_1__0},'
        self.assertIn(target, self.dispatch)
        self.assertEqual(self.collect(dispatch=self.dispatch.replace(
            target, target.replace('static_root_0', 'other_body'))), (set(), []))
        # A mode change means the ARM row is absent from the exact union.
        thumb = self.dispatch.replace(target, target.replace('0u, copy_', '1u, copy_'))
        known = (self.own-{(BASE+4, 'arm')}) | {(BASE+4, 'thumb')}
        self.assertEqual(self.collect(dispatch=thumb, known=known), (set(), []))
        # A pruned ARM row is still a certified instruction when another bank
        # registers it and this exact function's byte guard covers the row.
        pruned = self.dispatch.replace(target, '').replace('_len = 4u;', '_len = 3u;')
        row = bank(self.raw, 3)
        self.assertEqual(switch.plan(row, self.raw, self.source, pruned, self.own), self.collect())
        self.assertEqual(switch.plan(row, self.raw, self.source, pruned, self.own-{(BASE+4, 'arm')}),
                         (set(), []))

    def test_rejects_false_raw_encoding_even_if_registered_and_emitted(self):
        # Replace the validation array as well. The raw opcode must independently match.
        for index, invalid in ((0, 0x1352000d), (0, 0xe35f000d), (1, 0xe3b06000), (1, 0x13a06000),
                               (1, 0xe3a02000), (1, 0xe3a0f000), (1, 0xe3a06100), (1, 0xe3a06001),
                               (1, 0xe1a06004), (2, 0x808ff102), (2, 0x908ff103), (2, 0x908ff082)):
            raw = bytearray(self.raw)
            old = raw[index*4:index*4+4]
            struct.pack_into('<I', raw, 4*index, invalid)
            def cbytes(items):
                return ','.join(f'0x{x:02X}u' for x in items)
            dispatch = self.dispatch.replace(cbytes(old), cbytes(raw[index*4:index*4+4]))
            with self.subTest(word=hex(invalid)):
                self.assertNotEqual(dispatch, self.dispatch)
                self.assertEqual(self.collect(raw=bytes(raw), dispatch=dispatch), (set(), []))

    @unittest.skipUnless(os.environ.get('IVALICE_MOVE_SWITCH_TRANSLATOR'), 'explicit pinned translator required')
    def test_pinned_emission_reproduces_authored_fixture(self):
        with tempfile.TemporaryDirectory() as tmp:
            actual = translate(Path(os.environ['IVALICE_MOVE_SWITCH_TRANSLATOR']), Path(tmp), self.raw)
        self.assertEqual(actual, (self.source, self.dispatch))

    @unittest.skipUnless(os.environ.get('IVALICE_MOVE_SWITCH_TRANSLATOR'), 'explicit pinned translator required')
    def test_typed_seeds_feed_existing_compile_closure(self):
        seeds, _ = self.collect()
        self.assertEqual(len(seeds), 14)
        exe = Path(os.environ['IVALICE_MOVE_SWITCH_TRANSLATOR'])
        self.assertEqual(hashlib.sha256(exe.read_bytes()).hexdigest(), rooted.region.PIN_SHA256)
        with tempfile.TemporaryDirectory() as tmp:
            work, out = Path(tmp) / 'work', Path(tmp) / 'out'
            work.mkdir()
            out.mkdir()
            result = frontier.compile_inline_closure(exe, self.bank, self.raw, seeds, self.own,
                                                     'copy_cpu0_2', work, out, required=seeds)
        self.assertEqual(result['seeds'], seeds)
        self.assertEqual(result['novel'], seeds | {(BASE+72, 'arm')})


if __name__ == '__main__':
    unittest.main()
