"""Authored source and simulated translator output. Run with tools/ on PYTHONPATH."""
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import add_private_wram_bank as writer
import private_overlay_source as overlays
from extend_private_dev_boot import dispatch_keys
from private_overlay_coverage import prune_unused_empty_validations


BASE = 0x02300000
SIZE = 20608
ENTRY = BASE + 0x1200
OFFSET = 0x400


class MediumOverlayTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.package = self.root / 'parent'
        self.run = self.package / 'run'
        self.run.mkdir(parents=True)
        self.out = self.root / 'candidate'
        source = self.root / 'translator'
        self.compiler = source / 'recompiler/build-ivalice/nds_recompile.exe'
        self.compiler.parent.mkdir(parents=True)
        self.compiler.write_bytes(b'authored translator stand-in')
        self.rom = self.root / 'authored.nds'
        raw = bytes((i * 17 + 31) & 255 for i in range(SIZE))
        rom = bytearray(OFFSET + SIZE)
        struct.pack_into('<4I', rom, 0x48, 0x300, 8, 0x320, 32)
        struct.pack_into('<2I', rom, 0x300, OFFSET, OFFSET + SIZE)
        struct.pack_into('<8I', rom, 0x320, 7, BASE, SIZE, 256, 0, 0, 0, 0)
        rom[OFFSET:] = raw
        self.rom.write_bytes(rom)
        window = raw[ENTRY-BASE:ENTRY-BASE+32]
        hashes = [overlays.fnv32(window[:4]), overlays.fnv32(window[:8]), overlays.fnv32(window)]
        self.log = ('DEV_BOOT_STOP reason=missing native code cpu=0 pc=%08x mode=Thumb\n'
                    'native copy prefix hashes=%x,%x,%x\nnative copy mapping unresolved available=32\n') % (ENTRY, *hashes)
        (self.run/'stderr.log').write_text(self.log)
        (self.run/'process.json').write_text(json.dumps(dict(status='RETURNED', exit=86)))
        self.evidence = self.package/'overlay.json'
        ev = dict(schema='ivalice-owned-rom-overlay-frontier-v1', cpu=0, ROM_path=str(self.rom),
                  ROM_sha256=overlays.sha256(rom), ROM_size=len(rom), header_sha256=overlays.sha256(rom[:0x170]),
                  overlay_table_sha256=overlays.sha256(rom[0x320:0x340]), fat_table_sha256=overlays.sha256(rom[0x300:0x308]),
                  runtime_start=BASE, source_rom_offset=OFFSET, size=SIZE, overlay_id=7, file_id=0, overlay_table_index=0,
                  overlay_sha256=overlays.sha256(raw), observation_kind='live_frontier_prefix', observed_transform='identity_copy',
                  origin_run=str(self.run), frontier_prefix=overlays.frontier_prefix(self.log), matched_window_runtime_start=ENTRY,
                  matched_window_rom_start=OFFSET+ENTRY-BASE, matched_window_size=32, matched_window_sha256=overlays.sha256(window),
                  matched_prefix_hashes=hashes, matched_window_unique=True)
        self.evidence.write_text(json.dumps(ev))
        for name in ('image0.bin','image1.bin','image0.inc','image1.inc','cpu0_identity.c','cpu1_identity.c','abi_globals.inc',
                     'authored_cpu0.c','authored_cpu0_dispatch.c','authored_cpu0.h','authored_cpu1.c','authored_cpu1_dispatch.c',
                     'authored_cpu1.h','cpu0.toml','cpu1.toml','private_main.c'):
            (self.package/name).write_text('/* authored */\n')
        (self.package/'boot_header.bin').write_bytes(rom[:0x170])
        (self.package/'preparation.json').write_text(json.dumps(dict(ROM_sha256=ev['ROM_sha256'])))
        self.args = SimpleNamespace(out=self.out, package=self.package, run=self.run, source=source,
                                    rom_overlay=self.evidence, overlay_coverage='both')
        for obj, key, value in [(writer, 'DEFAULT_ROOT', self.root), (overlays, 'PRIVATE_ROOT', self.root),
                                (overlays, 'OWNED_ROM', self.rom), (overlays, 'ROM_SHA256', ev['ROM_sha256'])]:
            p = patch.object(obj, key, value)
            p.start(); self.addCleanup(p.stop)
        self.requests = []
        self.rejected = []
        self.raw = raw

    def previous(self, raw, identity, old_key, overlay_id=7):
        meta = json.loads((self.package/'preparation.json').read_text())
        banks = meta.setdefault('extra_banks', [])
        key = 'copy_cpu0_%d' % len(banks)
        banks.append(dict(id=key, cpu=0, source_kind='owned_rom_overlay', overlay_sha256=identity,
                          source_rom_offset=OFFSET, runtime_start=BASE, overlay_id=overlay_id, file_id=0, size=len(raw)))
        for suffix in ('.c', '.h', '_dispatch.c', '_identity.c'):
            (self.package/(key+suffix)).write_text('/* authored */')
        (self.package/(key+'.bin')).write_bytes(raw)
        (self.package/(key+'_dispatch.c')).write_text('{0x%xu, %du, guest, &g_validation_old},' % (old_key[0],old_key[1]=='thumb'))
        (self.package/(key+'.toml')).write_text('addr=%d\nmode="%s"\n' % old_key)
        (self.package/'preparation.json').write_text(json.dumps(meta))

    def generate(self):
        real_digest = hashlib.sha256
        def pinned_or_real(data=b''):
            if data == self.compiler.read_bytes():
                return SimpleNamespace(hexdigest=lambda: 'b64d41cf1ef73fafe322d9df63dbdb9df7de27415986d1f2b6a77ec29b9c2055')
            return real_digest(data)
        def emit(cmd, **kwargs):
            self.assertIn('--validate-live-bytes', cmd)
            self.assertEqual(cmd[cmd.index('--inline-leaf-max-insns')+1], '0')
            self.assertEqual(kwargs['env']['NDSRECOMP_NO_RELOC_SCAN'], '1')
            name = cmd[cmd.index('--bank')+1]
            config = Path(cmd[cmd.index('--config')+1]).read_text()
            self.assertIn('authoritative_entry_points=true', config)
            self.assertIn(hashlib.sha1(self.raw).hexdigest(), config)
            keys = {(int(s), m) for s, m in re.findall(r'addr=(\d+)\nmode="(arm|thumb)"', config)}
            self.requests.append(keys)
            bad = self.rejected.pop(0) if self.rejected else set()
            defs, rows = [], []
            for idx,(address, mode) in enumerate(sorted(keys | getattr(self,'extra_rows',{(ENTRY, 'arm')}))):
                width = 0 if (address, mode) in bad else (2 if mode == 'thumb' else 4)
                data='bytes'
                if not width:
                    data='g_validation_%d_bytes'%idx
                    defs.append('static const uint8_t %s[] = {\n};'%data)
                defs.append('static const NdsStaticValidation g_validation_%d = {0x%xu, %du, %s, deps, 1u};' % (idx,address,width,data))
                rows.append('{0x%xu, %du, func_%d, &g_validation_%d},' % (address,mode=='thumb',idx,idx))
            (self.out/(name+'_dispatch.c')).write_text('\n'.join(defs) + '\nconst NdsDispatchEntry g_dispatch_%s[] = {\n' % name +
                '\n'.join(rows) + '\n};\nconst unsigned g_dispatch_%s_len = %du;\n' % (name, len(rows)))
            (self.out/(name+'.c')).write_text(getattr(self,'emitted_source','/* authored output */'))
            if hasattr(self,'after_emit'):self.after_emit()
        with patch.object(writer, 'hashlib', SimpleNamespace(sha256=pinned_or_real, sha1=hashlib.sha1)), \
             patch.object(writer.subprocess, 'check_output', return_value='54967a4e26bcd6ad46445d51bab3214decc3fd59'), \
             patch.object(writer.subprocess, 'run', side_effect=emit):
            writer.prepare(self.args)
        return json.loads((self.out/'preparation.json').read_text())['extra_banks'][-1]

    def test_medium_both_modes_and_prior_identity(self):
        self.previous(self.raw,overlays.sha256(self.raw),(BASE+8,'arm'))
        self.previous(self.raw,overlays.sha256(self.raw),(BASE+12,'thumb'),overlay_id=8)
        self.rejected=[{(BASE+64,'thumb'),(ENTRY,'arm')},set()]
        self.generate(); banks=json.loads((self.out/'preparation.json').read_text())['extra_banks'][-2:]
        thumb,arm=self.requests
        self.assertEqual(len(thumb),10304);self.assertEqual(len(arm),5151)
        self.assertEqual((banks[0]['entry_count'],banks[1]['entry_count']),(10303,5151))
        self.assertEqual((banks[0]['pruned_empty_arrays'],banks[1]['pruned_empty_arrays']),(2,0))
        self.assertNotIn((BASE+8,'arm'),arm);self.assertIn((BASE+12,'thumb'),thumb)
        self.assertEqual(banks[0]['coverage_mode'],'thumb');self.assertEqual(banks[1]['coverage_mode'],'arm')
        for bank in banks:
            registered=dispatch_keys((self.out/(bank['id']+'_dispatch.c')).read_text())
            self.assertEqual(len(registered),bank['entry_count']);self.assertEqual({m for _,m in registered},{bank['coverage_mode']})
            self.assertEqual((self.out/(bank['id']+'.bin')).read_bytes(),self.raw)
            self.assertIn(bank['id'],(self.out/'profile.cmake').read_text())
            self.assertIn(bank['id'],(self.out/'extra_banks.inc').read_text())

    def test_actual_empty_fallback_and_fail_closed(self):
        self.rejected=[{(ENTRY,'thumb')},{(ENTRY,'thumb')}]
        with self.assertRaisesRegex(ValueError,'incomplete validation in isolation'):self.generate()
        self.assertEqual(self.requests[-1],{(ENTRY,'thumb')});self.assertFalse((self.out/'preparation.json').exists())

    def set_copy_observation(self):
        # Simulate the real matched-copy log branch: no unresolved prefix hashes exist.
        (self.run/'stderr.log').write_text('DEV_BOOT_STOP reason=missing native code cpu=0 pc=%08x mode=ARM\n'%ENTRY)
        initial=bytes(16)+self.raw[ENTRY-BASE:ENTRY-BASE+8]+bytes(40)
        (self.package/'image0.bin').write_bytes(initial)
        (self.package/'cpu0.toml').write_text('[identity]\nsha1="%s"\n'%hashlib.sha1(initial).hexdigest())
        meta=json.loads((self.package/'preparation.json').read_text());meta['images']=[dict(load=BASE,bytes=len(initial))]
        (self.package/'preparation.json').write_text(json.dumps(meta))
        (self.run/'native-copy.json').write_text(json.dumps(dict(cpu=0,pc=ENTRY,thumb=0,runtime_start=ENTRY,source_start=BASE+16,size=8)))

    def identify(self):
        import identify_private_overlay as ident
        self.args.rom_overlay=self.package/'fresh-evidence.json'
        with patch.object(ident,'PRIVATE_ROOT',self.root),patch.object(ident,'OWNED_ROM',self.rom), \
             patch.object(ident,'ROM_SHA256',overlays.sha256(self.rom.read_bytes())), \
             patch.object(sys,'argv',['identify','--package',str(self.package),'--run',str(self.run),'--out',str(self.args.rom_overlay)]):
            ident.main()

    def test_bounded_loader_copy_preserves_witness(self):
        self.set_copy_observation()
        self.raw=(self.package/'image0.bin').read_bytes()[16:24]
        self.args.rom_overlay=None;self.args.overlay_coverage=None;self.args.copied_seed_bytes=4
        self.extra_rows={(ENTRY+4,'arm')}
        self.emitted_source='NdsLinkSlot _lnk_A_b = {0, 0u, 0x%xu, 0};' % (ENTRY+4)
        bank=self.generate();requested={(ENTRY,'arm')}
        self.assertEqual(self.requests,[requested])
        self.assertEqual(dispatch_keys((self.out/(bank['id']+'_dispatch.c')).read_text()),requested)
        self.assertEqual((bank['size'],bank['linear_seed_bytes'],bank['direct_target_entries']),(8,4,0))
        self.assertEqual((self.out/(bank['id']+'.bin')).read_bytes(),self.raw)
        self.assertEqual(bank['copy_sha256'],hashlib.sha256(self.raw).hexdigest())
        self.assertEqual(bank['evidence_sha256'],hashlib.sha256((self.run/'native-copy.json').read_bytes()).hexdigest())

    def test_loader_copy_links_old_banks_and_isolates_primary_inputs(self):
        self.set_copy_observation()
        self.raw=(self.package/'image0.bin').read_bytes()[16:24]
        self.args.rom_overlay=None;self.args.overlay_coverage=None;self.args.copied_seed_bytes=4
        self.previous(self.raw,overlays.sha256(self.raw),(BASE+8,'arm'))
        old_path=self.package/'copy_cpu0_0.bin'
        try:
            os.link(old_path,self.root/'link-probe')
        except OSError as exc:
            self.skipTest('hard links unavailable in the test filesystem: '+str(exc))
        metadata=json.loads((self.package/'preparation.json').read_text())
        optional={'logo_reference':('logo_reference.bin','logo_reference.inc'),
                  'boot_header':('boot_header.bin','boot_header.inc'),
                  'card_source':('card_boot.bin','card_boot.inc')}
        for field,names in optional.items():
            metadata[field]=True
            for name in names:
                (self.package/name).write_bytes(name.encode())
        (self.package/'preparation.json').write_text(json.dumps(metadata))
        primary=self.package/'image0.bin'
        original=primary.read_bytes()
        original_preparation=(self.package/'preparation.json').read_bytes()
        bank=self.generate()
        self.assertEqual(bank['id'],'copy_cpu0_1')
        for suffix in ('.bin','.toml','.c','_dispatch.c','.h','_identity.c'):
            name='copy_cpu0_0'+suffix
            self.assertTrue((self.package/name).samefile(self.out/name),name)
        for name in ('image0.bin','authored_cpu0.c','private_main.c','preparation.json'):
            self.assertFalse((self.package/name).samefile(self.out/name),name)
        for names in optional.values():
            for name in names:
                self.assertFalse((self.package/name).samefile(self.out/name),name)
                self.assertEqual((self.out/name).read_bytes(),name.encode())
        storage=json.loads((self.out/'preparation.json').read_text())['parent_storage']
        self.assertEqual((storage['linked_files'],storage['copied_files']),(6,21))
        (self.out/'image0.bin').write_bytes(b'changed candidate only')
        self.assertEqual(primary.read_bytes(),original)
        self.assertEqual((self.package/'preparation.json').read_bytes(),original_preparation)

    def test_loader_copy_falls_back_when_hard_links_are_unavailable(self):
        self.set_copy_observation()
        self.raw=(self.package/'image0.bin').read_bytes()[16:24]
        self.args.rom_overlay=None;self.args.overlay_coverage=None;self.args.copied_seed_bytes=4
        self.previous(self.raw,overlays.sha256(self.raw),(BASE+8,'arm'))
        with patch('prepare_private_resident_links.os.link',side_effect=OSError('hard links unavailable')) as link:
            self.generate()
        self.assertEqual(link.call_count,6)
        original=self.package/'copy_cpu0_0.bin'
        copied=self.out/original.name
        self.assertEqual(copied.read_bytes(),original.read_bytes())
        self.assertFalse(copied.samefile(original))
        storage=json.loads((self.out/'preparation.json').read_text())['parent_storage']
        self.assertEqual((storage['linked_files'],storage['copied_files']),(0,21))

    def test_loader_copy_rejects_output_id_collision_before_linking(self):
        self.set_copy_observation()
        self.raw=(self.package/'image0.bin').read_bytes()[16:24]
        self.args.rom_overlay=None;self.args.overlay_coverage=None;self.args.copied_seed_bytes=4
        self.previous(self.raw,overlays.sha256(self.raw),(BASE+8,'arm'))
        metadata=json.loads((self.package/'preparation.json').read_text())
        metadata['extra_banks'][0]['id']='copy_cpu0_1'
        for suffix in ('.bin','.toml','.c','_dispatch.c','.h','_identity.c'):
            (self.package/('copy_cpu0_0'+suffix)).rename(self.package/('copy_cpu0_1'+suffix))
        (self.package/'preparation.json').write_text(json.dumps(metadata))
        original=(self.package/'copy_cpu0_1.bin').read_bytes()
        with self.assertRaisesRegex(ValueError,'collides with a retained bank'):
            self.generate()
        self.assertFalse(self.out.exists())
        self.assertEqual((self.package/'copy_cpu0_1.bin').read_bytes(),original)

    def test_copied_seed_end_boundaries(self):
        row=dict(pc=BASE+8,runtime_start=BASE,size=32,thumb=0)
        self.assertEqual(writer.seed_end(row,False,None),BASE+32)
        self.assertEqual(writer.seed_end(row,False,24),BASE+32)
        for bound in (-4,0,2,28):
            with self.assertRaises(ValueError):writer.seed_end(row,False,bound)
        with self.assertRaises(ValueError):writer.seed_end(dict(row,pc=BASE+2),False,4)
        with self.assertRaises(ValueError):writer.seed_end(row,True,4)
        with self.assertRaises(ValueError):writer.seed_end(dict(row,size=8192),False,4096)
        self.assertEqual(writer.seed_end(dict(row,thumb=1),False,2),BASE+10)

    def test_unbounded_loader_copy_keeps_existing_seeds(self):
        self.set_copy_observation()
        self.raw=(self.package/'image0.bin').read_bytes()[16:24]
        self.args.rom_overlay=None;self.args.overlay_coverage=None
        bank=self.generate()
        self.assertEqual(self.requests,[{(ENTRY,'arm'),(ENTRY+4,'arm')}])
        self.assertEqual(bank['linear_seed_bytes'],8)
        self.assertNotIn('copied_seed_bytes',bank)

    def test_loader_image_changed_during_planning_rejects_before_translation(self):
        import copied_arm_cfg as cfg
        self.set_copy_observation()
        self.args.rom_overlay=None;self.args.overlay_coverage=None;self.args.copied_arm_cfg=self.compiler
        image=self.package/'image0.bin'
        self.raw=image.read_bytes()[16:24]
        def change_source(*args):
            data=bytearray(image.read_bytes())
            data[16]^=1
            image.write_bytes(data)
            return {(ENTRY,'arm')}, '0'*64
        with patch.object(cfg,'plan',side_effect=change_source):
            with self.assertRaisesRegex(ValueError,'loader image changed before parent copy'):
                self.generate()
        self.assertEqual(self.requests,[])
        self.assertFalse((self.out/'preparation.json').exists())

    def test_changed_loader_observation_cannot_publish(self):
        self.set_copy_observation()
        self.raw=(self.package/'image0.bin').read_bytes()[16:24]
        self.args.rom_overlay=None;self.args.overlay_coverage=None;self.args.copied_seed_bytes=4
        path=self.run/'native-copy.json'
        changed=json.loads(path.read_bytes());changed['source_start']+=4
        self.after_emit=lambda: path.write_text(json.dumps(changed))
        with self.assertRaisesRegex(ValueError,'native copy observation changed'):
            self.generate()
        self.assertFalse((self.out/'preparation.json').exists())

    def test_copied_cfg_only_registers_reachable_keys(self):
        import copied_arm_cfg as cfg
        from test_copied_arm_cfg import BASE as pc,EXPECTED,fixture
        self.set_copy_observation()
        self.raw,rows=fixture()
        image=bytes(16)+self.raw
        (self.package/'image0.bin').write_bytes(image)
        meta=json.loads((self.package/'preparation.json').read_text())
        meta['images']=[dict(load=BASE,bytes=len(image))]
        (self.package/'preparation.json').write_text(json.dumps(meta))
        (self.run/'stderr.log').write_text('reason=missing native code cpu=0 pc=%08x mode=ARM'%pc)
        (self.run/'native-copy.json').write_text(json.dumps(dict(cpu=0,pc=pc,thumb=0,
            runtime_start=pc,source_start=BASE+16,size=len(self.raw))))
        self.args.rom_overlay=None;self.args.overlay_coverage=None;self.args.copied_arm_cfg=self.compiler
        self.extra_rows={(pc+12,'arm')}
        with patch.object(cfg,'decoder_reader',return_value=lambda start,count: rows):
            bank=self.generate()
        self.assertEqual(self.requests,[EXPECTED])
        self.assertEqual(dispatch_keys((self.out/(bank['id']+'_dispatch.c')).read_text()),EXPECTED)
        self.assertEqual((self.out/(bank['id']+'.bin')).read_bytes(),self.raw)
        self.assertEqual((bank['seed_kind'],bank['root_pc'],bank['linear_seed_bytes']),('observed_arm_copy_cfg',pc,0))

    def test_identify_from_eight_loader_bytes_and_compile_full_overlay(self):
        self.set_copy_observation();self.identify()
        self.assertEqual(json.loads(self.args.rom_overlay.read_text())['matched_window_size'],8)
        self.generate(); arm,thumb=self.requests
        self.assertEqual(len(arm),5152);self.assertEqual(len(thumb),10304)
        self.assertIn((ENTRY,'arm'),arm)
        self.assertNotEqual((self.package/'image0.bin').read_bytes(),self.raw)

    def test_ambiguous_overlay_match_rejected(self):
        self.set_copy_observation(); rom=bytearray(self.rom.read_bytes());rom[0x340:0x360]=rom[0x320:0x340]
        struct.pack_into('<I',rom,0x340,99);struct.pack_into('<I',rom,0x54,64);self.rom.write_bytes(rom)
        (self.package/'boot_header.bin').write_bytes(rom[:0x170]);meta=json.loads((self.package/'preparation.json').read_text())
        meta['ROM_sha256']=overlays.sha256(rom);(self.package/'preparation.json').write_text(json.dumps(meta))
        with self.assertRaisesRegex(ValueError,'uniquely identify'):self.identify()

    def test_modified_initial_bytes_rejected(self):
        self.set_copy_observation();(self.package/'image0.bin').write_bytes(bytes(64))
        with self.assertRaisesRegex(ValueError,'compiler identity differs'):self.identify()

    def test_empty_declarations_still_referenced_fail_closed(self):
        dead='static const uint8_t g_validation_a_bytes[] = {\n};\n'
        record='static const NdsStaticValidation g_validation_a = {0x1000u, 0u, g_validation_a_bytes, 0, 0u};\n'
        live='static const uint8_t g_validation_aa_bytes[] = {1};\nstatic const NdsStaticValidation g_validation_aa = {0x1000u, 4u, g_validation_aa_bytes, deps, 1u};\n'
        self.assertEqual(prune_unused_empty_validations(dead+record+live),(live,1))
        for extra in ('const void *row = &g_validation_a;', 'const void *dep = g_validation_a_bytes;'):
            with self.assertRaisesRegex(ValueError,'still referenced'):
                prune_unused_empty_validations(dead+record+live+extra)
        with self.assertRaisesRegex(ValueError,'unexpected empty initializer'):
            prune_unused_empty_validations('static unsigned unrecognized[] = {};')


if __name__=='__main__':unittest.main()
