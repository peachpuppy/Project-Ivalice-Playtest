"""Tiny authored multi-identity ROM/preparation; no private inputs or game."""
import hashlib
import json
from pathlib import Path
import struct
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_private_inline_switch_batch as batch
import test_arm9_inline_switch_inventory as fixture
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import ivalice_paths


class BatchTests(unittest.TestCase):
    def setUp(self):
        self.f=fixture.InventoryTests('test_resident_novel_arm_counts_and_cli_are_read_only');self.f.setUp()
        self.addCleanup(self.f.doCleanups);f=self.f;f.empty_resident()
        with patch.object(fixture.fixtures,'BASE',fixture.O),patch.object(fixture.fixtures,'PC',fixture.O+32):raw,_,_=fixture.fixtures.fixture()
        for offset in (132,144,156):struct.pack_into('<I',raw,offset,0xe12fff1e)
        f.overlay('copy_cpu0_0',7,raw=raw);f.overlay('copy_cpu0_1',8,raw=raw)
        rom=bytearray(16384)
        struct.pack_into('<4I',rom,0x20,0x800,fixture.R,fixture.R,len(f.image));rom[0x800:0x800+len(f.image)]=f.image
        struct.pack_into('<4I',rom,0x30,0xa00,0x03800000,0x03800000,64)
        struct.pack_into('<4I',rom,0x48,0x300,19*8,0x400,29*32)
        for row in f.meta['extra_banks']:
            start=row['source_rom_offset'];payload=(f.package/(row['id']+'.bin')).read_bytes()
            rom[start:start+len(payload)]=payload
            struct.pack_into('<2I',rom,0x300+row['file_id']*8,start,start+len(payload))
            struct.pack_into('<8I',rom,0x400+row['overlay_table_index']*32,row['overlay_id'],row['runtime_start'],len(payload),0,0,0,row['file_id'],0)
        f.meta.update(ROM_sha256=hashlib.sha256(rom).hexdigest(),boot_header=True)
        self.rom=f.root/'authored.nds';self.rom.write_bytes(rom)
        (f.package/'boot_header.bin').write_bytes(rom[:0x170])
        for name in batch.rooted.region.parent_files(f.meta):
            path=f.package/name
            if not path.exists():path.write_text('/* authored unused parent artifact */')
        (f.package/'private_main.c').write_text('#include "extra_banks.inc"\nprivate_bind_banks(&p);private_release_banks();\n')
        (f.package/'preparation.json').write_text(json.dumps(f.meta))
        self.args=SimpleNamespace(package=f.package,out=f.root/'child',private_root=f.root,rom=self.rom,source=f.root/'unused-tools',
            max_new_entries=256,max_per_identity=64,max_translator_calls=8,expect_plan=None,plan_only=False)
        self.patch=patch.object(batch.rooted.source,'ROM_SHA256',f.meta['ROM_sha256']);self.patch.start();self.addCleanup(self.patch.stop)

    def fake_translate(self,command,**kwargs):
        stage=Path(command[command.index('--out')+1]);name=command[command.index('--bank')+1]
        config=(stage/(name+'.toml')).read_text();raw=(stage/(name+'.bin')).read_bytes()
        roots=batch.inventory._entries(config);load=fixture.O
        # Include each exact case and its authored local return target.
        keys=set(roots)
        for address,mode in roots:
            target=batch.rooted.resident.branch_target(raw,load,address,mode)
            if target is not None:keys.add(target)
        parent=self.f.package
        try:
            self.f.package=stage
            self.f.write(name,raw,load,keys,'',roots)
        finally:self.f.package=parent
        (stage/(name+'.h')).write_text('/* authored generated header */')

    def test_positive_multi_identity_keeps_parent_and_zero_gain_makes_no_child(self):
        frozen={p.name:p.read_bytes() for p in self.f.package.iterdir() if p.is_file()}
        with patch.object(batch.rooted.region,'pinned_translator',return_value='authored-standin'),patch.object(batch.frontier.subprocess,'run',side_effect=self.fake_translate):
            result=batch.prepare(self.args)
        self.assertEqual(result['identities'],2);self.assertEqual(result['proven_case_seeds'],6)
        self.assertEqual(result['added_dispatch_entries'],12);self.assertEqual(result['translator_calls'],2)
        self.assertEqual({g['identity']['overlay_id'] for g in result['groups']},{7,8})
        self.assertEqual({p.name:p.read_bytes() for p in self.f.package.iterdir() if p.is_file()},frozen)
        self.assertTrue((self.args.out/'preparation.json').exists())
        self.args.package=self.args.out;self.args.out=self.f.root/'no-gain'
        child_meta=json.loads((self.args.package/'preparation.json').read_text())
        child_plan=batch.inventory.inspect(self.args.package,child_meta,private_root=self.f.root)
        overlay_groups=[g for g in child_plan['groups'] if g['identity']['source_kind']=='owned_rom_overlay']
        self.assertTrue(all(g['novelty_known'] for g in overlay_groups))
        self.assertTrue(all(len(g['banks'])==2 for g in overlay_groups))
        result=batch.prepare(self.args)
        self.assertEqual(result['status'],'NO_PROVEN_NOVEL_CASES_NO_CHILD');self.assertFalse(self.args.out.exists())
        proof=self.args.package/'inline-switch-batch.json';bad=json.loads(proof.read_text())
        bad['groups'][0]['added_dispatch_entries']+=1;proof.write_text(json.dumps(bad))
        invalid=batch.inventory.inspect(self.args.package,child_meta,private_root=self.f.root)
        by_id={g['identity']['overlay_id']:g for g in invalid['groups'] if g['identity']['source_kind']=='owned_rom_overlay'}
        self.assertFalse(by_id[7]['novelty_known']);self.assertTrue(by_id[8]['novelty_known'])

    def test_stale_capacity_and_translation_budget_refuse_without_publication(self):
        self.args.expect_plan='0'*64
        with self.assertRaisesRegex(ValueError,'stale plan'):batch.prepare(self.args)
        self.assertFalse(self.args.out.exists());self.args.expect_plan=None
        with patch.object(batch.frontier,'require_bank_capacity',side_effect=ValueError('capacity')):
            with self.assertRaisesRegex(ValueError,'capacity'):batch.prepare(self.args)
        self.assertFalse(self.args.out.exists())
        self.args.max_translator_calls=1
        with patch.object(batch.rooted.region,'pinned_translator',return_value='authored-standin'),patch.object(batch.frontier.subprocess,'run',side_effect=self.fake_translate):
            with self.assertRaisesRegex(ValueError,'call budget'):batch.prepare(self.args)
        self.assertFalse((self.args.out/'preparation.json').exists())

    def test_wrong_rom_and_existing_destination_refuse_before_translation(self):
        self.args.out=self.args.package
        with self.assertRaisesRegex(ValueError,'fresh sibling'):batch.prepare(self.args)
        self.args.out=self.f.root/'child'
        self.rom.write_bytes(self.rom.read_bytes()+b'wrong version')
        with self.assertRaises(ValueError):batch.prepare(self.args)
        self.assertFalse(self.args.out.exists())

    def test_pinned_translator_authored_multi_identity_when_present(self):
        source=ivalice_paths.NDSRECOMP
        translator=source/'recompiler/build-ivalice/nds_recompile.exe'
        if not translator.is_file():self.skipTest('existing pinned public translator not present')
        self.assertEqual(hashlib.sha256(translator.read_bytes()).hexdigest(),batch.rooted.region.PIN_SHA256)
        with patch.object(batch.rooted.region,'pinned_translator',return_value=translator):result=batch.prepare(self.args)
        self.assertEqual(result['identities'],2)
        self.assertGreaterEqual(result['added_dispatch_entries'],6)
        self.assertEqual(len(result['groups']),2)
        self.assertTrue((self.args.out/'preparation.json').exists())
        child=batch.inventory.inspect(self.args.out,json.loads((self.args.out/'preparation.json').read_text()),private_root=self.f.root)
        self.assertTrue(child['novelty_complete']);self.assertEqual(child['known_novel_case_entries'],0)


class EventRegistrationTests(unittest.TestCase):
    def test_literal_and_callback_are_bound_to_the_original_arm_call(self):
        from static_event_callbacks import registration
        base = 0x1000
        raw = bytearray(64)
        site = (1,0,base,base+4,base+32)
        known = {(address,'arm') for address in (base,base+4,base+32)}
        struct.pack_into('<II',raw,0,0xe59f0008,0xeb000005)
        struct.pack_into('<I',raw,16,base+48)
        result = registration(raw,base,site,known)
        self.assertEqual((result['slot'],result['target']),(base+16,base+48))
        for offset,word in ((0,0x159f0008),(0,0xe59f1008),(0,0xe51f0008),
                            (4,0xea000005),(4,0xeb000004),(16,base+47),
                            (16,base+64),(16,base+4),(16,base+16)):
            damaged = bytearray(raw)
            struct.pack_into('<I',damaged,offset,word)
            with self.subTest(offset=offset,word=word), self.assertRaises(ValueError):
                registration(damaged,base,site,known)
        with self.assertRaisesRegex(ValueError,'not compiled'):
            registration(raw,base,site,known-{(base+4,'arm')})


if __name__=='__main__':unittest.main()
