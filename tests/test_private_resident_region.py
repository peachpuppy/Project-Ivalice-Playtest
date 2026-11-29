"""Authored image, mode and translator-failure fixtures for multi-bank ARM/Thumb preparation."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import extend_private_resident_region as region

BASE = 0x02000000
PC = BASE + 28


def dispatch(name, rows, invalid=()):
    defs = ['/* authored literal dependency */']
    table = []
    for i, (address, mode) in enumerate(sorted(rows)):
        symbol = f'g_validation_{name}_{i}'
        width = 0 if address in invalid else 4 if mode == 'arm' else 2
        defs.append(f'static const NdsStaticValidation {symbol} = {{0x{address:x}u, {width}u, bytes, dependencies, 1u}};')
        table.append('{0x%xu, %du, fn_%d, &%s},' % (address, mode=='thumb', i, symbol))
    return ('\n'.join(defs) + f'\nconst NdsDispatchEntry g_dispatch_{name}[] = {{\n' + '\n'.join(table) +
            f'\n}};\nconst unsigned g_dispatch_{name}_len = {len(table)}u;\n')


class RegionTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.pkg = self.root/'parent'
        run = self.pkg/'run'
        run.mkdir(parents=True)
        self.args = SimpleNamespace(package=self.pkg, run=run, out=self.root/'child', source=self.root/'pin',
                                    region_alignment=128, region_bytes=128, max_new_entries=16, chunk_entries=4)
        self.mode = 'arm'
        (run/'process.json').write_text(json.dumps(dict(status='RETURNED', exit=86)))
        (run/'stderr.log').write_text('DEV_BOOT_STOP reason=missing native code cpu=0 pc=%08x mode=ARM instructions=34\n' % PC)
        self.raw = bytes(range(8)) + b'\x00\xf0\x01\xf8' + bytes(range(12, 128))  # Authored Thumb BL halves.
        self.meta = dict(ROM_sha256='authored ROM reference', card_source={'evidence':'authored card reference'},
                         images=[], extra_banks=[], copy_diagnostic_run='authored parent run')
        for cpu in (0, 1):
            load, raw = (BASE, self.raw) if cpu == 0 else (0x03800000, self.raw[::-1])
            name = f'authored_cpu{cpu}'
            keys = {(load, 'arm')}
            self.meta['images'].append(dict(cpu=cpu, load=load, bytes=len(raw)))
            (self.pkg/f'image{cpu}.bin').write_bytes(raw)
            self.make_config(name, f'cpu{cpu}.toml', cpu, load, raw, keys)
            if cpu == 0:
                keys.add((BASE+8, 'arm'))  # Native helper rows absent from config are real keys.
            (self.pkg/(name+'_dispatch.c')).write_text(dispatch(name, keys))
            for filename in (f'image{cpu}.inc', f'cpu{cpu}_identity.c', name+'.h', name+'.c'):
                (self.pkg/filename).write_text('/* parent fixture */')
        self.old = 'copy_cpu0_0'
        self.meta['extra_banks'].append(dict(id=self.old, cpu=0, source_image=0, source_kind='resident_initial_image',
                                             source_start=BASE, runtime_start=BASE, size=128, entry_count=2,
                                             source_sha256=hashlib.sha256(self.raw).hexdigest()))
        keys = {(BASE+6, 'thumb'), (PC+2, 'thumb')}
        self.make_config(self.old, self.old+'.toml', 0, BASE, self.raw, keys)
        for suffix in ('.c', '.h', '_identity.c'):
            (self.pkg/(self.old+suffix)).write_text('/* immutable parent */')
        (self.pkg/(self.old+'.bin')).write_bytes(self.raw)
        (self.pkg/(self.old+'_dispatch.c')).write_text(dispatch(self.old, keys))
        self.save_meta()
        (self.pkg/'private_main.c').write_bytes(b'#include "extra_banks.inc"\r\nprivate_bind_banks(&p);p.wall_seconds=180;'
                                                b'p.instruction_limit=800000000;private_release_banks();\r\n')
        for file in ('abi_globals.inc','card_boot.bin','card_boot.inc','profile.cmake','extra_banks.inc'):
            (self.pkg/file).write_bytes(b'authored parent bytes\r\n')
        self.calls = []
        self.rendered = {}
        self.behavior = lambda keys: ()
        for mock in (patch.object(region, 'DEFAULT_ROOT', self.root), patch.object(region, 'pinned_translator', return_value='stand-in'),
                     patch.object(region.subprocess, 'run', side_effect=self.emit)):
            mock.start()
            self.addCleanup(mock.stop)

    def make_config(self, name, file, cpu, load, raw, keys):
        header = f'[program]\nid="{name}"\ncpu="arm{7 if cpu else 9}"\nload_address={load}\nsize={len(raw)}\n'
        header += f'entry_pc={load}\nauthoritative_entry_points=true\n[identity]\nsha1="{hashlib.sha1(raw).hexdigest()}"\n'
        entries = ''.join(f'[[entry_point]]\naddr={a}\nmode="{m}"\nname="author"\nsize={4 if m=="arm" else 2}\n'
                          for a, m in sorted(keys))
        (self.pkg/file).write_text(header+entries)

    def emit(self, command, **kwargs):
        def option(name):
            return command[command.index(name)+1]
        self.assertEqual(kwargs['env']['NDSRECOMP_NO_RELOC_SCAN'], '1')
        self.assertIn('--validate-live-bytes', command)
        self.assertEqual(option('--inline-leaf-max-insns'), '0')
        self.assertEqual(Path(option('--bin')).read_bytes(), self.raw)
        stage, name = Path(option('--out')), option('--bank')
        config = Path(option('--config')).read_text()
        width = '4' if self.mode == 'arm' else '2'
        keys = [int(a) for a, m, size in region.ENTRY.findall(config) if m==self.mode and size==width]
        self.assertEqual(len(keys), config.count('[[entry_point]]'))
        self.assertTrue(all(f'name="dev_{address:x}_{self.mode}"' in config for address in keys))
        self.assertEqual(len(keys), len(set(keys)))
        self.assertGreater(len(keys), 0)
        self.assertLessEqual(len(keys), self.args.chunk_entries)
        self.calls.append(keys)
        invalid = self.behavior(keys)
        text = dispatch(name, {(a, self.mode) for a in keys} | {(BASE+8, 'arm')}, invalid)
        self.rendered[name] = text
        (stage/(name+'_dispatch.c')).write_text(text)
        (stage/(name+'.c')).write_text('/* authored functions */')
        (stage/(name+'.h')).write_text('/* authored declarations */')

    def save_meta(self):
        (self.pkg/'preparation.json').write_text(json.dumps(self.meta))

    def prepare(self):
        region.prepare(self.args)
        return json.loads((self.args.out/'preparation.json').read_text())

    def thumb_stop(self, pc):
        self.mode = 'thumb'
        (self.args.run/'stderr.log').write_text(f'DEV_BOOT_STOP reason=missing native code cpu=0 pc={pc:08x} mode=Thumb\n')

    def test_multiple_chunks_copy_once_and_preserve_source_and_dispatch_validation(self):
        files = {p.relative_to(self.pkg):p.read_bytes() for p in self.pkg.rglob('*') if p.is_file()}
        with patch.object(region.shutil, 'copyfile', wraps=region.shutil.copyfile) as copied:
            result = self.prepare()
        names = region.parent_files(self.meta)
        self.assertCountEqual([call.args[0].name for call in copied.call_args_list], names)
        self.assertTrue(all((self.pkg/f).read_bytes()==b for f,b in files.items()))
        self.assertEqual(files, {p.relative_to(self.pkg):p.read_bytes() for p in self.pkg.rglob('*') if p.is_file()})
        self.assertTrue(all((self.args.out/n).read_bytes()==files[Path(n)] for n in names))
        self.assertEqual(self.calls[0][0], PC)
        self.assertEqual(len(self.calls), 4)
        keys = [a for batch in self.calls for a in batch]
        self.assertEqual(len(set(keys)), 16)
        self.assertTrue({BASE, BASE+4, BASE+8}.isdisjoint(keys))
        self.assertIn(PC, keys)
        report = result['resident_region']
        self.assertEqual(report['region']['eligible_words'], 29)
        self.assertEqual(report['added_instructions'], 16)
        self.assertEqual(report['filtered_unrequested_dispatch_entries'], 4)
        self.assertEqual((result['copy_diagnostic_run'], result['ROM_sha256'], result['card_source']),
                         (self.meta['copy_diagnostic_run'], self.meta['ROM_sha256'], self.meta['card_source']))
        for bank, planned in zip(result['extra_banks'][1:], self.calls):
            name = bank['id']
            final = (self.args.out/(name+'_dispatch.c')).read_text()
            original = self.rendered[name]
            self.assertEqual(final.partition('const NdsDispatchEntry')[0], original.partition('const NdsDispatchEntry')[0])
            self.assertEqual(region.ext.dispatch_keys(final), {(a,'arm') for a in planned})
            self.assertEqual((self.args.out/(name+'.bin')).read_bytes(), self.raw)
            self.assertTrue(all((self.args.out/(name+s)).is_file() for s in region.BANK_FILES))
        for bank in result['extra_banks']:
            self.assertIn('g_dispatch_'+bank['id'], (self.args.out/'extra_banks.inc').read_text())
            self.assertIn(bank['id']+'_dispatch.c', (self.args.out/'profile.cmake').read_text())

    def test_failed_mixed_frontier_and_failed_speculation_are_split_and_filtered(self):
        unsupported = BASE+16
        def behavior(keys):
            if PC in keys and len(keys)>1 or unsupported in keys:
                raise subprocess.CalledProcessError(1, 'fixture')
            return {BASE+24}
        self.behavior = behavior
        result = self.prepare()['resident_region']
        self.assertEqual(self.calls[1], [PC])
        dropped = {a for item in result['dropped'] for a in item['addresses']}
        self.assertEqual(dropped, {unsupported,BASE+24})
        self.assertEqual(result['added_instructions'], 14)
        self.assertLessEqual(len(self.calls), region.MAX_CALLS)
        self.assertEqual(len(list((self.args.out/'region-translation').iterdir())), len(self.calls))

    def test_empty_actual_frontier_is_fatal_even_alone(self):
        self.behavior = lambda keys: {PC}
        with self.assertRaisesRegex(ValueError, 'actual resident ARM frontier'):
            self.prepare()
        self.assertEqual(self.calls[1], [PC])
        self.assertFalse((self.args.out/'preparation.json').exists())

    def test_resource_limits_and_clipping(self):
        with patch.object(region.ext, 'MAX_BANK_ENTRIES', 5):
            report = self.prepare()['resident_region']
            self.assertEqual(report['resident_keys_before'], 4)
            self.assertEqual(report['resident_keys_after'], 5)
            self.assertEqual(self.calls, [[PC]])
        self.args.out = self.root/'fewer'
        with patch.object(region, 'MAX_BANKS', 6), self.assertRaisesRegex(ValueError, 'bank slots'):
            self.prepare()
        self.assertFalse(self.args.out.exists())
        with patch.object(region, 'MAX_CALLS', 2):
            report = self.prepare()['resident_region']
            self.assertEqual(report['translator_calls'], 2)
            self.assertEqual(report['dropped_speculative_entries'], 8)
        with self.assertRaises(ValueError):
            region.plan_region(set(), BASE, 12, BASE+4, 8, 16, 65537)
        with self.assertRaisesRegex(ValueError, 'at most'):
            region.plan_region(set(), BASE, 12, BASE+4, 8, region.REGION_BYTES+4, 32)
        planned, info = region.plan_region(set(), BASE+3, 10, BASE+8, 16, 32, 32)
        self.assertEqual(planned, [BASE+8, BASE+4])
        self.assertEqual(info['end_exclusive'], BASE+13)

    def test_reject_wrong_image_or_config_identity_before_generation(self):
        binary = self.pkg/(self.old+'.bin')
        binary.write_bytes(self.raw[::-1])
        with self.assertRaisesRegex(ValueError, 'bytes differ'):
            self.prepare()
        binary.write_bytes(self.raw)
        config = self.pkg/(self.old+'.toml')
        config.write_text(config.read_text().replace('cpu="arm9"', 'cpu="arm7"'))
        with self.assertRaisesRegex(ValueError, 'config identity'):
            self.prepare()
        self.assertFalse(self.calls)

    def test_existing_output_and_peer_cpu_stop_rejected(self):
        self.args.out.mkdir()
        with self.assertRaisesRegex(ValueError, 'fresh'):
            self.prepare()
        self.args.out = self.root/'other'
        (self.args.run/'stderr.log').write_text('DEV_BOOT_STOP reason=missing native code cpu=1 pc=0200001c mode=Thumb')
        with self.assertRaisesRegex(ValueError, 'CPU0 ARM'):
            self.prepare()
        self.assertFalse(self.calls)

    def test_row_checks_follow_shared_validation_descriptor(self):
        source = ('static const NdsStaticValidation g_validation_X = {0x1000u, 8u, expected, dependencies, 1u};\n'
                  '{0x1004u, 0u, fn, &g_validation_X},\n{0x1008u, 0u, fn, &g_validation_X},')
        self.assertEqual(region.rejected_rows(source, {0x1004,0x1008,0x100c}), {0x1008,0x100c})

    def test_thumb_default_fence_then_explicit_overlap_and_both_bl_halves(self):
        self.thumb_stop(BASE+8)  # Existing ARM row at this exact address.
        initial, _ = region.existing_keys(self.pkg, self.meta['images'], self.meta['extra_banks'], 0)
        self.assertIn((BASE+8,'arm'), initial)
        fenced = self.prepare()['resident_region']
        self.assertEqual(self.calls[0][0], BASE+8)
        self.assertEqual(fenced['mode'], 'thumb')
        self.assertFalse(fenced['region']['allow_mode_overlap'])
        self.assertEqual(fenced['region']['opposite_mode_fenced_entries'], 3)
        self.assertTrue({BASE, BASE+2, BASE+10}.isdisjoint(a for batch in self.calls for a in batch))

        self.args.out = self.root/'overlap'
        self.args.allow_mode_overlap = True
        self.calls.clear()
        result = self.prepare()
        self.assertEqual(self.calls[0][0], BASE+8)
        report = result['resident_region']
        self.assertEqual(report['region']['entry_bytes'], 2)
        self.assertEqual(report['region']['opposite_mode_fenced_entries'], 0)
        self.assertTrue(report['region']['allow_mode_overlap'])
        final, _ = region.existing_keys(self.args.out, result['images'], result['extra_banks'], 0)
        wanted = {(BASE+i, 'thumb') for i in (0,2,8,10)}
        self.assertTrue(wanted <= final-initial)
        self.assertEqual(self.raw[8:12], b'\x00\xf0\x01\xf8')
        for chunk in report['chunks']:
            text = (self.args.out/(chunk['id']+'_dispatch.c')).read_text()
            self.assertEqual(chunk['mode'], 'thumb')
            self.assertTrue(region.ext.dispatch_keys(text).isdisjoint(initial))
            self.assertTrue(all(m=='thumb' for _,m in region.ext.dispatch_keys(text)))
            self.assertIn('2u, bytes, dependencies, 1u', text)
        self.assertEqual(len(final)-len(initial), 16)

    def test_thumb_fatal_if_actual_entry_has_only_opposite_mode_validation(self):
        self.thumb_stop(BASE+8)
        def wrong_mode(command, **kwargs):
            self.emit(command, **kwargs)
            directory = Path(command[command.index('--out')+1])
            name = command[command.index('--bank')+1]
            file = directory / (name+'_dispatch.c')
            text = file.read_text().replace('{0x%xu, 1u, fn_' % (BASE+8), '{0x%xu, 0u, fn_' % (BASE+8))
            file.write_text(text)
        with patch.object(region.subprocess, 'run', side_effect=wrong_mode), self.assertRaisesRegex(ValueError, 'actual resident THUMB'):
            self.prepare()
        self.assertEqual(self.calls[1], [BASE+8])
        self.assertFalse((self.args.out/'preparation.json').exists())

    def test_shared_two_byte_validation_width_and_final_halfword(self):
        source = ('static const NdsStaticValidation g_validation_X = {0x1000u, 2u, bytes, deps, 1u};\n'
                  '{0x1000u, 0u, fn, &g_validation_X},\n{0x1000u, 1u, fn, &g_validation_X},')
        self.assertEqual(region.rejected_rows(source, {0x1000}, 'arm'), {0x1000})
        self.assertEqual(region.rejected_rows(source, {0x1000}, 'thumb'), set())
        planned, info = region.plan_region(set(), BASE, 6, BASE+4, 4, 4, 8, 'thumb')
        self.assertEqual(planned, [BASE+4])
        self.assertEqual(info['end_exclusive'], BASE+6)
        with self.assertRaisesRegex(ValueError, 'aligned'):
            region.plan_region(set(), BASE, 6, BASE+5, 4, 4, 8, 'thumb')
        with self.assertRaisesRegex(ValueError, 'aligned'):
            region.plan_region({(BASE+4, 'thumb')}, BASE, 6, BASE+4, 4, 4, 8, 'thumb', True)


if __name__ == '__main__':
    unittest.main()
