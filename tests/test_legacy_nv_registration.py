"""Verify standalone ARM NV registration against the pinned translator and invented ROM bytes."""
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import legacy_overlay_registration as legacy


TRANSLATOR = os.environ.get('IVALICE_CALLBACK_TEST_TRANSLATOR')


class DecodeTests(unittest.TestCase):
    def test_armv5_nv_space_overrides_and_undefined_words(self):
        for word in (0xf1a00000, 0xf12fff1e, 0xf2903001, 0xf0000090, 0xf0800090, 0xf1000090):
            with self.subTest(word=f'{word:08x}'):
                self.assertTrue(legacy._decodes_arm_nv(word))
        for word in (0xe1a00000, 0xfa000000, 0xf5dff000, 0xfc000000, 0xf6000010, 0xf1100090):
            with self.subTest(word=f'{word:08x}'):
                self.assertFalse(legacy._decodes_arm_nv(word))


@unittest.skipUnless(TRANSLATOR, 'explicit pinned emitter required')
class MappedRegistrationTests(unittest.TestCase):
    base = 0x02018000
    name = 'copy_cpu0_8'
    raw = struct.pack('<4I', 0xf1a00000, 0xf12fff1e, 0xf2903001, 0xe12fff1e)

    def setUp(self):
        exe = Path(TRANSLATOR)
        self.assertEqual(hashlib.sha256(exe.read_bytes()).hexdigest(), legacy.proof.links.region.PIN_SHA256)
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.package = self.root/'authored-package'
        self.package.mkdir()
        self.config_path = self.package/(self.name+'.toml')
        self.bin_path = self.package/(self.name+'.bin')
        self.source_path = self.package/(self.name+'.c')
        self.dispatch_path = self.package/(self.name+'_dispatch.c')
        self.rom_path = self.root/'authored.nds'
        self.bin_path.write_bytes(self.raw)
        self.config = (f'[program]\nid="{self.name}"\ncpu="arm9"\nload_address={self.base}\n'
                       f'size={len(self.raw)}\nentry_pc={self.base}\nauthoritative_entry_points=true\n'
                       f'[identity]\nsha1="{hashlib.sha1(self.raw).hexdigest()}"\n')
        self.config += ''.join(f'[[entry_point]]\naddr={pc}\nmode="arm"\nname="mapped_{pc:x}_arm"\nsize=4\n'
                               for pc in range(self.base, self.base+len(self.raw), 4))
        self.config_path.write_text(self.config)
        subprocess.run([str(exe), '--config', str(self.config_path), '--bin', str(self.bin_path),
                        '--out', str(self.package), '--bank', self.name, '--validate-live-bytes',
                        '--inline-leaf-max-insns', '0'], check=True, timeout=20, capture_output=True,
                       env=dict(os.environ, NDSRECOMP_NO_RELOC_SCAN='1'))
        self.emitted = self.source_path.read_text()
        self.dispatch = self.dispatch_path.read_text()

    def inspect(self, raw=None):
        raw = self.raw if raw is None else raw
        rom = bytearray(4096)
        struct.pack_into('<4I', rom, 0x20, 0x200, 0x02000000, 0x02000000, 64)
        struct.pack_into('<4I', rom, 0x30, 0x240, 0x03800000, 0x03800000, 64)
        struct.pack_into('<4I', rom, 0x48, 0x300, 8, 0x320, 32)
        struct.pack_into('<2I', rom, 0x300, 0x400, 0x400+len(raw))
        struct.pack_into('<8I', rom, 0x320, 7, self.base, len(raw), 0, 0, 0, 0, 0)
        rom[0x400:0x400+len(raw)] = raw
        rom_sha = legacy.source.sha256(rom)
        bank = dict(id=self.name, cpu=0, source_kind='owned_rom_overlay', overlay_id=7, file_id=0,
                    runtime_start=self.base, source_rom_offset=0x400, source_start=0x400, size=len(raw),
                    overlay_sha256=legacy.source.sha256(raw), coverage_mode='arm', entry_count=4)
        meta = dict(ROM_sha256=rom_sha, images=[dict(cpu=0, load=0x02000000, bytes=64)], extra_banks=[bank])
        self.rom_path.write_bytes(rom)
        (self.package/'boot_header.bin').write_bytes(rom[:0x170])
        (self.package/'image0.bin').write_bytes(rom[0x200:0x240])
        (self.package/'preparation.json').write_text(json.dumps(meta))
        with patch.object(legacy.source, 'ROM_SHA256', rom_sha):
            return legacy.inspect(self.package, self.rom_path, self.root)

    def assert_deferred(self, report):
        self.assertEqual(report['statuses'], {'deferred': 1})
        record, = report['banks']
        self.assertEqual([(r['address'], r['mode']) for r in record['missing_emitted_rows']], [(self.base, 'arm')])
        self.assertEqual(report['by_identity'], [])

    def test_exact_mapped_entries_contribute_membership_only(self):
        ctx = legacy.proof._context(self.package, self.name, self.raw, self.base)
        owners = legacy.emitted._owners(self.package, ctx)
        nodes = legacy.emitted._nodes(ctx['source'], owners, self.base, len(self.raw))
        self.assertEqual(set(nodes), {(self.base+12, 'arm')})
        report = self.inspect()
        self.assertEqual(report['statuses'], {'verified_registration_only': 1})
        self.assertEqual(report['added_origins'], 0)
        self.assertEqual(report['execution'], 'NOT_RUN')
        self.assertEqual(report['policy'], 'original-overlay-table-registration-v2')
        record, = report['banks']
        self.assertEqual(record['arm_nv_fetch_rows'], 3)
        group, = report['by_identity']
        self.assertEqual(group['registered_ranges'], [dict(start=self.base, end_exclusive=self.base+16, mode='arm')])

    def test_tampered_effect_control_flow_and_inactive_or_duplicate_rows_defer(self):
        nv = next(fn for fn in legacy.emitted.FUNCTION.finditer(self.emitted) if int(fn[1], 16) == self.base)
        mutations = (
            ('    ++g_insn_count', '    + +g_insn_count'),
            ('runtime_insn_slow();', 'runtime_insn_slow(); g_cpu.R[0] = 1u;'),
            ('NDS_ARM9_CODE_K(0x02018000u, 0)', 'NDS_ARM9_CODE_K(0x02018000u, 1)'),
            ('g_cpu.R[15] = 0x02018004u;', 'g_cpu.R[15] = 0x02018008u;'),
            ('runtime_link_fallthrough(&_lnk_02018004_f);', 'runtime_dispatch_with_exchange(0x02018004u);'),
            ('default: runtime_dispatch_bad_entry', 'default: g_cpu.R[0] = 1u; runtime_dispatch_bad_entry'),
            (' A movnv ', ' A moval '),
            ('mode=arm  end=', 'mode=thumb  end='),
        )
        for before, after in mutations:
            with self.subTest(fragment=before):
                self.assertIn(before, nv[0])
                self.source_path.write_text(self.emitted.replace(nv[0], nv[0].replace(before, after, 1), 1))
                self.assert_deferred(self.inspect())
        for replacement in ('/*\n'+nv[0]+'\n*/', nv[0]+'\n\n'+nv[0]):
            with self.subTest(replacement_length=len(replacement)):
                self.source_path.write_text(self.emitted.replace(nv[0], replacement, 1))
                self.assert_deferred(self.inspect())

    def test_dispatch_or_config_must_own_the_same_single_instruction(self):
        own = f'{self.name}_mapped_{self.base:x}_arm'
        other = f'{self.name}_mapped_{self.base+4:x}_arm'
        self.dispatch_path.write_text(self.dispatch.replace(f', {own},', f', {other},', 1))
        self.assert_deferred(self.inspect())
        self.dispatch_path.write_text(self.dispatch)
        self.config_path.write_text(self.config.replace('size=4\n', 'size=8\n', 1))
        self.assert_deferred(self.inspect())

    def test_display_mnemonic_does_not_replace_the_bound_rom_decode(self):
        self.assertIn(' A movnv r0,r0 ', self.emitted)
        self.source_path.write_text(self.emitted.replace(' A movnv r0,r0 ', ' A addnv r1,r2,r3 ', 1))
        report = self.inspect()
        self.assertEqual(report['statuses'], {'verified_registration_only': 1})
        self.assertEqual(report['banks'][0]['arm_nv_fetch_rows'], 3)

    def test_non_nv_bytes_with_valid_guards_cannot_borrow_the_emission(self):
        def byte_literals(raw):
            return ''.join(f'0x{byte:02X}u,' for byte in raw)

        original = self.raw[:4]
        for word in (0xe1a00000, 0xfa000000, 0xf5dff000, 0xfc000000, 0xf6000010, 0xf1100090):
            with self.subTest(word=f'{word:08x}'):
                raw = struct.pack('<I', word)+self.raw[4:]
                self.bin_path.write_bytes(raw)
                self.config_path.write_text(self.config.replace(hashlib.sha1(self.raw).hexdigest(),
                                                                 hashlib.sha1(raw).hexdigest()))
                self.assertIn(byte_literals(original), self.dispatch)
                self.dispatch_path.write_text(self.dispatch.replace(byte_literals(original), byte_literals(raw[:4]), 1))
                self.assert_deferred(self.inspect(raw))


if __name__ == '__main__':
    unittest.main()
