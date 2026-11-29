"""Authored cartridge bytes and mocked compilers; no original input or game run."""
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import build_private_dev_boot as builder
from dev_boot_build_inputs import prepared_build_inputs
from private_dev_rom_binding import ROM_PATH_MIGRATION, migrate_rom_binding, verify_rom_source
from private_dev_host_compat import LEGACY_REPORTER, REPORTER_MIGRATION, WIDE_REPORTER


class PortableRomBinding(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()/'DevBoot'
        self.root.mkdir()
        self.rom = self.root/'authored cartridge.bin'
        self.raw = bytes(range(256))*4
        self.rom.write_bytes(self.raw)
        self.header = self.raw[:0x170]
        self.old = 'C:\\authored input\\original.nds'
        sha = hashlib.sha256(self.raw).hexdigest()
        self.meta = dict(ROM_sha256=sha, card_source=dict(source_file=self.old,
            source_identity_record=sha, file_size=len(self.raw), read_only=True, compiled_code_source=False),
            boot_header=dict(source_file=self.old, source_identity_record=sha, bytes=len(self.header),
                source_offset=0, sha256=hashlib.sha256(self.header).hexdigest()))
        self.binding = ('DevRom* card_rom=dev_rom_open("C:/authored input/original.nds",'
                        'boot_header,sizeof(boot_header),1024ull);').encode()
        self.host = b'/* unchanged before */\r\n' + self.binding + b'\r\n/* unchanged after */\r\n'
        self.prepared = {**prepared_build_inputs(private_main=True), 'private_main.c':self.host, 'boot_header.bin':self.header,
            'boot_header.inc':('static const unsigned char boot_header[] = {'+
                              ','.join(map(str,self.header))+'};\r\n').encode()}

    def migrate(self, host=None):
        return migrate_rom_binding(self.host if host is None else host, self.prepared, self.meta, self.rom)

    def test_exact_path_only_change_and_full_identity_record(self):
        output, record = self.migrate()
        new_path = json.dumps(self.rom.as_posix()).encode()
        self.assertEqual(output, self.host.replace(b'"C:/authored input/original.nds"',new_path))
        self.assertTrue(record['path_changed'])
        self.assertEqual(record['sha256'], hashlib.sha256(self.raw).hexdigest())
        self.assertEqual(record['bytes'], len(self.raw))
        self.assertEqual(self.rom.read_bytes(), self.raw)
        self.assertEqual(self.prepared['private_main.c'], self.host)

    def test_already_portable_binding_records_no_source_edit(self):
        self.meta['card_source']['source_file'] = self.rom.as_posix()
        self.meta['boot_header']['source_file'] = self.rom.as_posix()
        host = self.host.replace(b'"C:/authored input/original.nds"',json.dumps(self.rom.as_posix()).encode())
        output, record = self.migrate(host)
        self.assertEqual(output, host)
        self.assertFalse(record['path_changed'])

    def test_changed_cartridge_size_header_and_later_data_reject(self):
        for data in (self.raw[:-1], b'!'+self.raw[1:], self.raw[:-1]+b'!'):
            self.rom.write_bytes(data)
            with self.subTest(size=len(data)), self.assertRaises(ValueError):
                self.migrate()

    def test_metadata_and_compiled_header_must_match(self):
        for field, value in (('source_identity_record','0'*64), ('read_only',False),
                             ('compiled_code_source',True), ('file_size',True), ('source_file','relative.nds')):
            original = self.meta['card_source'][field]
            self.meta['card_source'][field] = value
            with self.subTest(field=field), self.assertRaises(ValueError):
                self.migrate()
            self.meta['card_source'][field] = original
        self.prepared['boot_header.inc'] += b'void surprise(void) {}'
        with self.assertRaisesRegex(ValueError, 'compiled boot header'):
            self.migrate()

    def test_missing_duplicate_or_changed_binding_never_replaced(self):
        for host in (b'', self.host+self.binding, self.host.replace(b'1024ull',b'1023ull'),
                     self.host.replace(b'original.nds',b'different.nds'), self.host+b'dev_rom_open(other);'):
            with self.subTest(host=host), self.assertRaisesRegex(ValueError, 'exact original'):
                self.migrate(host)

    def build(self, *, relocate=True, legacy=False, mutate=False):
        package = self.root/'startup-20261118-1'
        package.mkdir()
        if legacy:
            self.prepared['private_main.c'] += LEGACY_REPORTER+b';\n'
        for name, data in self.prepared.items():
            (package/name).write_bytes(data)
        metadata = json.dumps(self.meta).encode()
        (package/'preparation.json').write_bytes(metadata)
        cmake = self.root/'authored-cmake'
        cmake.write_bytes(b'not executed')
        def compile(command, **kwargs):
            if '--build' in command:
                binary = Path(command[command.index('--build')+1])/('Debug/ivalice_dev_boot.exe' if os.name=='nt' else 'ivalice_dev_boot')
                binary.parent.mkdir(parents=True,exist_ok=True)
                binary.write_bytes(b'authored executable placeholder, never run')
                if mutate:
                    self.rom.write_bytes(self.raw[:-1]+b'!')
            return SimpleNamespace(returncode=0)
        args = ['build', '--package', str(package), '--private-root', str(self.root),
                '--source', str(self.root/'public'), '--cmake', str(cmake)]
        if relocate:
            args += ['--rom-source', str(self.rom)]
        try:
            with patch.object(sys,'argv',args), patch.object(builder, 'mixer_identity', return_value={'compiled_sha256':'authored-mock'}), patch.object(builder, 'video_identity', return_value={'compiled_sha256':'authored-mock'}), patch.object(builder, 'soft3d_identity', return_value={'compiled_sha256':'authored-mock'}), \
                 patch.object(builder.subprocess,'run',side_effect=compile):
                self.assertEqual(builder.main(),0)
        finally:
            for name,data in self.prepared.items():
                self.assertEqual((package/name).read_bytes(),data)
            self.assertEqual((package/'preparation.json').read_bytes(),metadata)
            self.assertFalse(list(self.root.glob('.ivalice-active-build-*.lock')))
        record = json.loads((package/'native-build-01/build.json').read_text())
        mirror = self.root/'incremental-native-01/source'
        return record, mirror

    def test_build_mirror_records_both_reporter_and_path_migrations(self):
        record,mirror = self.build(legacy=True)
        self.assertEqual(record['source_migrations'],
                         {'private_main.c':REPORTER_MIGRATION+'+'+ROM_PATH_MIGRATION})
        output = (mirror/'private_main.c').read_bytes()
        self.assertIn(WIDE_REPORTER, output)
        self.assertNotIn(b'C:/authored input/original.nds', output)
        self.assertEqual(record['source_sha256']['private_main.c'],hashlib.sha256(output).hexdigest())
        self.assertEqual(record['prepared_source_sha256']['private_main.c'],
                         hashlib.sha256(self.prepared['private_main.c']).hexdigest())
        self.assertEqual(record['rom_source_binding']['sha256'],self.meta['ROM_sha256'])

    def test_default_build_remains_byte_identical_without_new_rom_read(self):
        with patch.object(builder,'migrate_rom_binding') as migrate, patch.object(builder,'verify_rom_source') as verify:
            record,mirror = self.build(relocate=False)
        migrate.assert_not_called()
        verify.assert_not_called()
        self.assertEqual((mirror/'private_main.c').read_bytes(),self.host)
        self.assertEqual(record['source_migrations'],{})
        self.assertNotIn('rom_source_binding',record)

    def test_cartridge_changed_during_build_refuses_success_record(self):
        with self.assertRaisesRegex(ValueError, 'digest differs'):
            self.build(mutate=True)
        self.assertFalse((self.root/'startup-20261118-1/native-build-01/build.json').exists())


if __name__ == '__main__':
    unittest.main()
