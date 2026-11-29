"""Authored loader, identity, discovery and preparation fixtures only."""
import hashlib
import json
from pathlib import Path
import struct
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import private_overlay_loader_roots as scanner
import prepare_private_overlay_roots as prep
import private_preparation_limits as limits
import test_private_resident_region as fixtures

BASE = 0x02000000
OVERLAY = 0x02300000


def branch(pc, target):
    return 0xeb000000 | (((target-pc-8)//4) & 0xffffff)


def fixture():
    raw = bytearray(512)
    loader = BASE+64
    words = [0xe92d4010, 0xe1a04000, 0xe3e00000, 0xe1540000, 0x159f0024,
             0x15900000, 0x11540000, 0x08bd8010,
             branch(loader+32, BASE+160), 0xe1a01004, 0xe3a00000,
             branch(loader+44, BASE+164), 0xe59f0004, 0xe5804000, 0xe8bd8010, BASE+800]
    struct.pack_into('<16I', raw, 64, *words)
    known = {(loader+i*4, 'arm') for i in range(15)} | {(BASE+160,'arm'),(BASE+164,'arm')}
    overlays = []
    for index in range(3):
        call = BASE+256+index*32
        struct.pack_into('<6I', raw, call-BASE-4,
                         0xe59f000c, branch(call, loader), 0xe1a00004,
                         branch(call+8, OVERLAY+16), 0, index+1)
        known.update((pc,'arm') for pc in (call-4,call,call+4,call+8))
        payload = bytes([index+1])*64
        overlays.append(dict(overlay_id=index+1, overlay_table_index=index, file_id=index,
                             runtime_start=OVERLAY, size=64, source_rom_offset=1024+index*64,
                             overlay_sha256=hashlib.sha256(payload).hexdigest(),status='no_local_roots'))
    return raw, known, overlays, loader


def state_fixture():
    raw,known,overlays,loader=fixture()
    raw.extend(bytes(512))
    for index in range(3):
        call=BASE+384+index*160
        words={-40:0xe92d4008,-36:0xe5901008,-32:0xe3510000,
               -28:branch(call-28,call-12)&0x0effffff,-24:0xe3510001,
               -20:branch(call-20,call+8)&0x0effffff,
               -16:branch(call-16,call+48)&0xfeffffff,-12:0xe3a01003,-8:0xe5801008,
               -4:0xe59f003c,0:branch(call,loader),4:0xe8bd8008,8:0xe3a01002,
               12:0xe5801008,16:branch(call+16,BASE+160),
               48:branch(call+48,OVERLAY+16),52:0xe8bd8008,64:index+1}
        for offset,value in words.items():
            struct.pack_into('<I',raw,call-BASE+offset,value)
            if offset!=64:known.add((call+offset,'arm'))
    return raw,known,overlays,loader


class LoaderRootTests(unittest.TestCase):
    def test_exact_pattern_keeps_three_same_address_overlay_identities(self):
        raw, known, overlays, loader = fixture()
        report = scanner.discover(raw, BASE, known, overlays, loader)
        self.assertEqual(len(report['roots']), 3)
        self.assertEqual({r['address'] for r in report['roots']}, {OVERLAY+16})
        self.assertEqual({r['overlay_id'] for r in report['roots']}, {1,2,3})
        self.assertEqual(len({r['overlay_sha256'] for r in report['roots']}), 3)
        self.assertEqual(report['execution'],'NOT_RUN')

    def test_wrapper_changes_and_missing_mode_fail_closed(self):
        raw, known, overlays, loader = fixture()
        for index in (0,1,3,5,7,8,9,10,11,13,14):
            changed = bytearray(raw)
            struct.pack_into('<I',changed,64+index*4,0xe1a00000)
            with self.subTest(index=index), self.assertRaises(ValueError):
                scanner.discover(changed,BASE,known,overlays,loader)
        known.remove((loader,'arm'));known.add((loader,'thumb'))
        with self.assertRaises(ValueError):scanner.discover(raw,BASE,known,overlays,loader)

    def test_literal_cache_and_duplicate_id_binding_fail_closed(self):
        raw, known, overlays, loader = fixture()
        struct.pack_into('<I',raw,64+12*4,0xe59f0008)
        with self.assertRaises(ValueError):scanner.discover(raw,BASE,known,overlays,loader)
        raw, known, overlays, loader = fixture()
        overlays[1]['overlay_id'] = 1
        with self.assertRaisesRegex(ValueError,'unique overlay IDs'):
            scanner.discover(raw,BASE,known,overlays,loader)

    def test_conditional_call_bad_id_target_mode_or_sequence_rejects_one_caller(self):
        for offset, value in ((256,0x0b000000), (272,99), (260,0xe1a00001),
                              (264,branch(BASE+264,OVERLAY+64)), (252,0xe5df000c),
                              (264,0xfa000000)):
            raw, known, overlays, loader = fixture()
            struct.pack_into('<I',raw,offset,value)
            with self.subTest(offset=offset,value=value):
                report=scanner.discover(raw,BASE,known,overlays,loader)
                self.assertEqual(len(report['roots']),2)
        raw, known, overlays, loader=fixture();known.remove((BASE+264,'arm'))
        self.assertEqual(len(scanner.discover(raw,BASE,known,overlays,loader)['roots']),2)

    def test_unsupported_overlay_never_inherits_same_address_identity(self):
        raw, known, overlays, loader = fixture()
        overlays[1].update(status='rejected')
        report = scanner.discover(raw,BASE,known,overlays,loader)
        self.assertEqual({r['overlay_id'] for r in report['roots']},{1,3})

    def test_state_callback_load_return_and_later_entry_keep_identity(self):
        raw,known,overlays,loader=state_fixture()
        report=scanner.discover(raw,BASE,known,overlays,loader)
        roots=[r for r in report['roots'] if r['evidence_rule']=='state_callback_entry']
        self.assertEqual(len(roots),3)
        self.assertEqual({r['overlay_id'] for r in roots},{1,2,3})
        for root in roots:
            self.assertEqual(root['entry_call']-root['loader_call'],48)
            self.assertEqual(root['state_proof']['loaded_state'],3)
            self.assertIn(root['entry_call'],root['state_proof']['checked_pcs'])

    def test_state_path_changes_or_missing_registration_reject(self):
        for offset,value in ((-12,0xe3a01002),(-8,0xe580100c),(-28,0x0a000000),
                              (-20,0x0a000000),(-16,0xea000000),(4,0xe8bd8010),
                              (16,branch(BASE+400,BASE+164)),(48,0x0b000000),
                              (52,0xe8bd8010)):
            raw,known,overlays,loader=state_fixture()
            struct.pack_into('<I',raw,384+offset,value)
            with self.subTest(offset=offset):
                roots=scanner.discover(raw,BASE,known,overlays,loader)['roots']
                self.assertEqual(sum(r['evidence_rule']=='state_callback_entry' for r in roots),2)
        raw,known,overlays,loader=state_fixture();known.remove((BASE+432,'arm'))
        roots=scanner.discover(raw,BASE,known,overlays,loader)['roots']
        self.assertEqual(sum(r['evidence_rule']=='state_callback_entry' for r in roots),2)

    def test_state_numbers_are_decoded_without_assuming_one_numbering(self):
        raw,known,overlays,loader=state_fixture()
        for offset,value in ((-24,0xe3510008),(-12,0xe3a01001),(8,0xe3a01007)):
            struct.pack_into('<I',raw,384+offset,value)
        roots=scanner.discover(raw,BASE,known,overlays,loader)['roots']
        root=next(r for r in roots if r['loader_call']==BASE+384)
        self.assertEqual(root['state_proof']['loaded_state'],1)
        self.assertEqual(root['state_proof']['unload_state'],8)

    def test_calibration_requires_distinct_matching_validated_sources(self):
        raw,known,overlays,loader=fixture();report=scanner.discover(raw,BASE,known,overlays,loader)
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder);meta={'extra_banks':[]}
            for index in range(2):
                row=dict(overlays[index],id=f'copy_cpu0_{index}',cpu=0,source_kind='owned_rom_overlay')
                (path/(row['id']+'.bin')).write_bytes(bytes([index+1])*64)
                (path/(row['id']+'_dispatch.c')).write_text(fixtures.dispatch(row['id'],{(OVERLAY+16,'arm')}))
                meta['extra_banks'].append(row)
            matched,new=prep.select_new(path,meta,report)
            self.assertEqual(len(matched),2);self.assertEqual(len(new),1)
            report['roots'][-1]['evidence_rule']='state_callback_entry'
            with self.assertRaisesRegex(ValueError,'each new root rule'):prep.select_new(path,meta,report)
            for root in report['roots']:root['evidence_rule']='state_callback_entry'
            self.assertEqual(len(prep.select_new(path,meta,report)[0]),2)
            meta['extra_banks'][1]['root_evidence_kind']='static_loader_direct_entry'
            with self.assertRaisesRegex(ValueError,'two distinct'):prep.select_new(path,meta,report)
            del meta['extra_banks'][1]['root_evidence_kind']
            meta['extra_banks'][1]['cpu']=1
            with self.assertRaisesRegex(ValueError,'two distinct'):prep.select_new(path,meta,report)
            meta['extra_banks'][1]['cpu']=0
            (path/'copy_cpu0_1_dispatch.c').write_text(fixtures.dispatch('copy_cpu0_1',{(OVERLAY+16,'arm')},invalid={OVERLAY+16}))
            with self.assertRaisesRegex(ValueError,'two distinct'):prep.select_new(path,meta,report)
            (path/'copy_cpu0_0.bin').write_bytes(b'changed')
            with self.assertRaisesRegex(ValueError,'compiler input differs'):prep.select_new(path,meta,report)

    def test_discovered_rows_keep_modes_reject_bad_root_and_out_of_bounds(self):
        keys={(OVERLAY+16,'arm'),(OVERLAY+16,'thumb'),(OVERLAY+20,'arm')}
        root={'address':OVERLAY+16,'mode':'arm'}
        text=fixtures.dispatch('authored',keys,invalid={OVERLAY+20})
        final,valid,counts=prep.filter_dispatch(text,'authored',[root],OVERLAY,64)
        self.assertEqual(valid,{(OVERLAY+16,'arm'),(OVERLAY+16,'thumb')})
        self.assertEqual(counts['rejected_rows'],1)
        self.assertIn('dependencies',final)
        with self.assertRaisesRegex(ValueError,'root lacks'):
            prep.filter_dispatch(fixtures.dispatch('authored',keys,invalid={OVERLAY+16}),'authored',[root],OVERLAY,64)
        with self.assertRaisesRegex(ValueError,'leaves selected'):
            prep.filter_dispatch(fixtures.dispatch('authored',keys|{(OVERLAY+64,'arm')}),'authored',[root],OVERLAY,64)

    def test_package_bound_counts_initial_banks_and_batch(self):
        limits.require_bank_capacity([None]*253,5)
        limits.require_bank_capacity([None]*(limits.MAX_PACKAGE_BANKS-3),1)
        with self.assertRaises(ValueError):limits.require_bank_capacity([None]*(limits.MAX_PACKAGE_BANKS-2),1)
        with self.assertRaises(ValueError):limits.require_bank_capacity([None]*253,limits.MAX_PACKAGE_BANKS)

    def test_complete_rom_binding_and_payload_reads_with_authored_input(self):
        raw,known,overlays,loader=fixture()
        rom=bytearray(16384)
        struct.pack_into('<4I',rom,0x20,0x800,BASE,BASE,len(raw))
        struct.pack_into('<4I',rom,0x30,0xa00,0x03800000,0x03800000,64)
        struct.pack_into('<4I',rom,0x48,0x400,24,0x500,96)
        rom[0x800:0x800+len(raw)]=raw
        for index,row in enumerate(overlays):
            offset=0x2000+index*64;row['source_rom_offset']=offset
            struct.pack_into('<2I',rom,0x400+index*8,offset,offset+64)
            struct.pack_into('<8I',rom,0x500+index*32,row['overlay_id'],OVERLAY,64,0,OVERLAY+60,OVERLAY+64,index,0)
            rom[offset:offset+64]=bytes([index+1])*64
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder);package=path/'parent';package.mkdir();rom_path=path/'authored.nds';rom_path.write_bytes(rom)
            (package/'boot_header.bin').write_bytes(rom[:0x170]);meta=dict(images=[dict(load=BASE,bytes=len(raw))],extra_banks=[])
            for index in range(2):
                bank=dict(overlays[index],id=f'copy_cpu0_{index}',cpu=0,source_kind='owned_rom_overlay')
                (package/(bank['id']+'.bin')).write_bytes(bytes([index+1])*64)
                (package/(bank['id']+'_dispatch.c')).write_text(fixtures.dispatch(bank['id'],{(OVERLAY+16,'arm')}))
                meta['extra_banks'].append(bank)
            with patch.object(prep.resident,'inspect',return_value=(known,raw,{},{})),patch.object(prep.source,'ROM_SHA256',hashlib.sha256(rom).hexdigest()):
                report,matched,groups,payloads=prep.read_inputs(package,meta,rom_path,loader)
                self.assertEqual(len(matched),2);self.assertEqual(len(groups),1)
                self.assertEqual(list(payloads.values()),[bytes([3])*64])
                changed=bytearray(raw);changed[0]^=1
                with patch.object(prep.resident,'inspect',return_value=(known,changed,{},{})),self.assertRaisesRegex(ValueError,'initial image differs'):
                    prep.read_inputs(package,meta,rom_path,loader)


class RootPreparationTests(unittest.TestCase):
    def setUp(self):
        f=fixtures.RegionTests('test_row_checks_follow_shared_validation_descriptor');f.setUp()
        self.addCleanup(f.doCleanups);self.f=f
        raw,known,overlays,loader=fixture();report=scanner.discover(raw,BASE,known,overlays,loader)
        self.groups={prep.identity(row):[row] for row in report['roots'][1:]}
        self.payloads={key:bytes([rows[0]['overlay_id']])*64 for key,rows in self.groups.items()}
        self.args=SimpleNamespace(package=f.pkg,out=f.root/'overlay-child',source=f.args.source,rom=f.root/'authored.nds',
                                  loader_address=loader,private_root=f.root,max_new_entries=64,plan_only=False)
        mock=patch.object(prep,'read_inputs',return_value=(report,{'authored matched A','authored matched B'},self.groups,self.payloads))
        mock.start();self.addCleanup(mock.stop)
        def emit(command,**kwargs):
            out=Path(command[command.index('--out')+1]);name=command[command.index('--bank')+1]
            self.assertIn('--validate-live-bytes',command)
            self.assertEqual(kwargs['env']['NDSRECOMP_NO_RELOC_SCAN'],'1')
            config=(out/(name+'.toml')).read_text()
            self.assertNotIn('authoritative_entry_points=true',config)
            self.assertNotIn('size=4\n',config)
            for suffix in ('.c','.h'):(out/(name+suffix)).write_text('/* authored compiler output */')
            (out/(name+'_dispatch.c')).write_text(fixtures.dispatch(name,{(OVERLAY+16,'arm'),(OVERLAY+20,'arm')}))
        mock=patch.object(prep.subprocess,'run',side_effect=emit);mock.start();self.addCleanup(mock.stop)

    def test_fresh_batch_preserves_parent_and_separate_same_address_versions(self):
        before={p.name:p.read_bytes() for p in self.f.pkg.iterdir() if p.is_file()}
        result=prep.prepare(self.args)
        self.assertEqual(result['added_dispatch_entries'],4)
        self.assertEqual(result['total_banks_after'],5)
        self.assertTrue(result['live_validation_required']);self.assertFalse(result['guest_preload_added'])
        meta=json.loads((self.args.out/'preparation.json').read_text())
        self.assertEqual(meta['extra_banks'][-1]['runtime_start'],meta['extra_banks'][-2]['runtime_start'])
        self.assertNotEqual(meta['extra_banks'][-1]['overlay_sha256'],meta['extra_banks'][-2]['overlay_sha256'])
        for name,data in before.items():self.assertEqual((self.f.pkg/name).read_bytes(),data)

    def test_plan_is_read_only_and_existing_output_rejects(self):
        self.args.plan_only=True;self.assertEqual(prep.prepare(self.args)['new_overlay_identities'],2)
        self.assertFalse(self.args.out.exists())
        self.args.out.mkdir()
        with self.assertRaisesRegex(ValueError,'fresh'):prep.prepare(self.args)

    def test_batch_budget_fails_before_manifest_publication(self):
        self.args.max_new_entries=1
        with self.assertRaisesRegex(ValueError,'entry budget'):prep.prepare(self.args)
        self.assertFalse((self.args.out/'preparation.json').exists())


if __name__=='__main__':unittest.main()
