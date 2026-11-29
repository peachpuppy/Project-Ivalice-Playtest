import contextlib
import io
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import legacy_overlay_registration as legacy
import legacy_registration_fixtures as fixture
import test_arm9_inline_switch_inventory as inline_fixture


def return_source(pc, name='case_fn'):
    return (f'/* 0x{pc:08X}  mode=arm  end=0x{pc+4:08X}  branches=1 */\nvoid {name}(void) {{\n'
            f'L_{pc:08X}:\n    /* {pc:08X}  {pc:08X} A bx r14 */\n'
            f'g_cpu.R[15]=0x{pc:08X}u;if(runtime_should_yield())return;\n}}\n')


class LegacyTests(unittest.TestCase):
    write = inline_fixture.InventoryTests.write

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.package = self.root/'prepared'
        self.package.mkdir()
        self.raw = fixture.authored_bytes(fixture.TARGET)
        self.rom = bytearray(4096)
        struct.pack_into('<4I', self.rom, 0x20, 0x200, 0x02000000, 0x02000000, 64)
        struct.pack_into('<4I', self.rom, 0x30, 0x240, 0x03800000, 0x03800000, 64)
        struct.pack_into('<4I', self.rom, 0x48, 0x300, 8, 0x320, 32)
        struct.pack_into('<2I', self.rom, 0x300, 0x400, 0x480)
        struct.pack_into('<8I', self.rom, 0x320, 7, fixture.O, 128, 0, 0, 0, 0, 0)
        self.rom[0x400:0x480] = self.raw
        self.rom_path = self.root/'authored.nds'
        self.bank = dict(id='copy_cpu0_4', cpu=0, source_kind='owned_rom_overlay', overlay_id=7, file_id=0,
                         runtime_start=fixture.O, source_rom_offset=0x400, source_start=0x400,
                         size=128, overlay_sha256=legacy.source.sha256(self.raw), coverage_mode='arm', entry_count=8)
        self.meta = dict(images=[dict(cpu=0, load=0x02000000, bytes=64)], extra_banks=[self.bank])
        self.name = self.bank['id']
        pcs = range(fixture.O, fixture.O+32, 4)
        source = ''.join(return_source(pc, f'fn_{i}') for i, pc in enumerate(pcs))
        self.write(self.name, self.raw, fixture.O, {(pc, 'arm') for pc in pcs}, source)

    def bind(self):
        sha = legacy.source.sha256(self.rom)
        self.meta['ROM_sha256'] = sha
        self.rom_path.write_bytes(self.rom)
        (self.package/'boot_header.bin').write_bytes(self.rom[:0x170])
        (self.package/'image0.bin').write_bytes(self.rom[0x200:0x240])
        fixture.save(self.package/'preparation.json', self.meta)
        return patch.object(legacy.source, 'ROM_SHA256', sha)

    def inspect(self):
        with self.bind():
            return legacy.inspect(self.package,self.rom_path,self.root)

    def test_cli_verified_rows_only_and_no_package_change(self):
        self.meta['extra_banks'].append(dict(self.bank, id='copy_cpu0_9', root_evidence_kind='observed_frontier_cfg_entry'))
        with self.bind():
            def snapshot():
                return {p:legacy.source.sha256(p.read_bytes()) for p in self.root.rglob('*') if p.is_file()}
            before = snapshot()
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                legacy.main(['--package',str(self.package),'--private-root',str(self.root),'--rom',str(self.rom_path)])
            report = json.loads(out.getvalue())
            self.assertEqual(before,snapshot())
        self.assertEqual(report['statuses'], {'verified_registration_only':1})
        self.assertEqual(report['added_origins'],0)
        group, = report['by_identity']
        self.assertEqual(group['identity']['overlay_table_index'],0)
        self.assertEqual(group['registered_ranges'],[dict(start=fixture.O,end_exclusive=fixture.O+32,mode='arm')])
        self.assertNotIn('overlay_table_index',self.bank)

    def test_ambiguous_duplicate_descriptors(self):
        self.rom[0x340:0x360] = self.rom[0x320:0x340]
        struct.pack_into('<I',self.rom,0x54,64)
        r = self.inspect()
        self.assertEqual(r['by_identity'], [])
        self.assertIn('2 matching',r['banks'][0]['reason'])

    def test_different_version_rejects_even_if_same_virtual_address(self):
        self.rom[0x400+96] ^= 0x10
        r = self.inspect()
        self.assertEqual(r['by_identity'],[])
        self.assertIn('digest differs',r['banks'][0]['reason'])

    def test_original_rom_and_retained_bank_bytes_must_match(self):
        (self.package/(self.name+'.bin')).write_bytes(bytes(128))
        self.assertIn('compiler input differs', self.inspect()['banks'][0]['reason'])

    def test_absent_original_table_fails_closed(self):
        struct.pack_into('<I',self.rom,0x54,0)
        with self.assertRaisesRegex(ValueError,'table sizes'):
            self.inspect()

    def test_missing_guard_table_or_wrong_c_owner_defers(self):
        path = self.package/(self.name+'_dispatch.c')
        text = path.read_text()
        path.write_text(text.replace('0x04u,0x00u,0xA0u,0xE1u','0x05u,0x00u,0xA0u,0xE1u',1))
        self.assertIn('validation bytes',self.inspect()['banks'][0]['reason'])
        path.write_text(text.replace(', fn_0,',', unrelated_body,',1))
        self.assertIn('lack their own emitted row',self.inspect()['banks'][0]['reason'])
        path.unlink()
        self.assertEqual(self.inspect()['statuses'],{'deferred':1})

    def test_original_file_id_and_fat_offset_cannot_be_inferred_from_hash(self):
        self.bank['file_id'] = 1
        self.assertIn('0 matching',self.inspect()['banks'][0]['reason'])
        self.bank.update(file_id=0, source_start=0x410, source_rom_offset=0x410)
        self.assertIn('FAT offset',self.inspect()['banks'][0]['reason'])

    def test_inactive_c_rows_cannot_corroborate_a_dispatch(self):
        path = self.package/(self.name+'.c')
        path.write_text('#if 0\n'+path.read_text()+'\n#endif\n')
        self.assertIn('conditional',self.inspect()['banks'][0]['reason'])
