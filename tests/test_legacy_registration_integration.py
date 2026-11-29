"""Authored ROM-backed legacy registration through current switch and R2 entry points."""
import hashlib
import json
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import legacy_overlay_registration as compatibility
import arm9_inline_switch_inventory as inline
import arm9_move_switch_inventory as moves
import arm9_r2_callbacks as callbacks
import arm9_r2_inventory as broad
import test_legacy_overlay_registration as old
from test_legacy_overlay_registration import return_source
import legacy_registration_fixtures as authored
import test_arm9_inline_switch_inventory as config
import test_arm_inline_switch_roots as switch


class SwitchIntegration(unittest.TestCase):
    write = config.InventoryTests.write
    bind = old.LegacyTests.bind

    def setUp(self):
        old.LegacyTests.setUp(self)
        with patch.object(switch,'BASE',authored.O), patch.object(switch,'PC',authored.O+32):
            self.raw, known, c = switch.fixture()
        self.raw = bytes(self.raw)
        self.rom[0x400:0x500] = self.raw
        struct.pack_into('<I',self.rom,0x328,len(self.raw))
        struct.pack_into('<I',self.rom,0x304,0x500)
        self.bank.update(size=len(self.raw),overlay_sha256=hashlib.sha256(self.raw).hexdigest(),entry_count=1)
        self.case = authored.O+44
        self.write(self.name,self.raw,authored.O,{(self.case,'arm')},return_source(self.case),{(self.case,'arm')})
        path = self.package/(self.name+'_dispatch.c')
        path.write_text(path.read_text().replace(', fn_0,',', case_fn,'))
        name = 'copy_cpu0_5'
        self.positive = dict(self.bank,id=name,entry_count=len(known),overlay_table_index=0,
                             root_evidence_kind='static_loader_direct_entry',evidence=str(self.package/'positive.json'))
        self.write(name,self.raw,authored.O,known,c,{(authored.O+32,'arm')})
        path = self.package/(name+'_dispatch.c')
        path.write_text(path.read_text().replace(', fn_0,',', authored,').replace(', fn_1,',', authored,'))
        self.meta['extra_banks'].append(self.positive)
        report = dict(schema='ivalice-static-overlay-loader-roots-v2',resident_sha256=hashlib.sha256(bytes(64)).hexdigest(),
                      roots=[dict(address=authored.O+32,mode='arm',**callbacks.identity(self.positive))])
        authored.save(Path(self.positive['evidence']),report)

    def test_adjacent_recovers_only_membership_and_default_output_stays_historical(self):
        with self.bind():
            frozen = {p:p.read_bytes() for p in self.package.iterdir() if p.is_file()}
            historical = inline.inspect(self.package,self.meta,private_root=self.root)
            result = inline.inspect(self.package,self.meta,private_root=self.root,legacy_rom=self.rom_path)
            repeated = inline.inspect(self.package,self.meta,private_root=self.root)
            self.assertEqual(historical,repeated)
            self.assertEqual(frozen,{p:p.read_bytes() for p in self.package.iterdir() if p.is_file()})
        group, = [g for g in result['groups'] if g['identity']['source_kind']=='owned_rom_overlay']
        self.assertEqual(group['banks'],[self.positive['id']])
        self.assertEqual(group['registration_banks'],[self.name,self.positive['id']])
        self.assertEqual(group['novel_case_roots'],[dict(address=self.case+4,mode='arm'),dict(address=self.case+8,mode='arm')])
        self.assertEqual(result['legacy_registration']['statuses'],{'verified_registration_only':1})
        self.assertNotIn('overlay_table_index',self.bank)
        old_group, = [g for g in historical['groups'] if g['identity']['source_kind']=='owned_rom_overlay']
        self.assertIsNone(old_group['novel_case_count'])

    def test_move_inventory_uses_reconciled_membership_without_scanning_legacy_source(self):
        with self.bind(), patch.object(moves.moves,'plan',return_value=(None,[])) as plan:
            result = moves.inspect(self.package,private_root=self.root,legacy_rom=self.rom_path)
            group, = result['groups']
            self.assertEqual(group['deferred'],[])
            self.assertEqual(group['banks'],[self.positive['id']])
            self.assertEqual(plan.call_count,1)
            self.assertEqual(plan.call_args.args[0]['id'],self.positive['id'])
            self.assertIn((self.case,'arm'),plan.call_args.args[4])

    def test_deferred_guard_owner_stays_uncertain_and_diagnoses_missing_rows(self):
        path = self.package/(self.name+'.c')
        path.write_text(path.read_text().replace('void case_fn','void different_fn'))
        with self.bind():
            result = inline.inspect(self.package,self.meta,private_root=self.root,legacy_rom=self.rom_path)
        group, = [g for g in result['groups'] if g['identity']['source_kind']=='owned_rom_overlay']
        self.assertIsNone(group['novel_case_count'])
        record, = result['legacy_registration']['banks']
        self.assertEqual(record['missing_emitted_rows'],[dict(address=self.case,mode='arm',function='case_fn',
                                                               shape='missing_or_ambiguous_definition')])
        self.assertEqual(group['banks'],[self.positive['id']])

    def test_legacy_only_never_creates_a_switch_source(self):
        self.meta['extra_banks'] = [self.bank]
        with self.bind():
            result = inline.inspect(self.package,self.meta,private_root=self.root,legacy_rom=self.rom_path)
        self.assertEqual([g for g in result['groups'] if g['identity']['source_kind']=='owned_rom_overlay'],[])

    def test_inventory_rejects_legacy_emission_changed_after_membership_binding(self):
        original_collect = inline.collect
        def mutate(*args, **kwargs):
            result = original_collect(*args, **kwargs)
            path = self.package/(self.name+'.c')
            path.write_text(path.read_text()+'\n/* altered after binding */\n')
            return result
        with self.bind(), patch.object(inline,'collect',side_effect=mutate):
            with self.assertRaisesRegex(ValueError,'registration text changed'):
                inline.inspect(self.package,self.meta,private_root=self.root,legacy_rom=self.rom_path)


class R2Integration(authored.R2Fixture, unittest.TestCase):
    write = config.InventoryTests.write

    def setUp(self):
        super().setUp()
        self.positive = self.add_caller(6,2)
        self.raw = authored.authored_bytes(authored.TARGET)
        legacy = dict(self.positive,id='copy_cpu0_7',entry_count=1,root_evidence_kind=None)
        del legacy['overlay_table_index']
        self.meta['extra_banks'].append(legacy)
        self.legacy = legacy
        self.write(legacy['id'],self.raw,authored.O,{(authored.TARGET,'arm')},
                   return_source(authored.TARGET),{(authored.TARGET,'arm')})
        path = self.package/(legacy['id']+'_dispatch.c')
        path.write_text(path.read_text().replace(', fn_0,',', case_fn,'))
        self.rom = bytearray(4096)
        struct.pack_into('<4I',self.rom,0x20,0x200,authored.R,authored.R,len(self.image))
        struct.pack_into('<4I',self.rom,0x30,0x3c0,0x03800000,0x03800000,16)
        struct.pack_into('<4I',self.rom,0x48,0x300,32,0x320,96)
        for version in (1,2):
            bank = next(b for b in self.meta['extra_banks'] if b.get('overlay_table_index')==version)
            struct.pack_into('<2I',self.rom,0x300+8*bank['file_id'],version*1024,version*1024+128)
            struct.pack_into('<8I',self.rom,0x320+32*version,bank['overlay_id'],authored.O,128,0,0,0,bank['file_id'],0)
            self.rom[version*1024:version*1024+128]=self.raw
        self.sha = hashlib.sha256(self.rom).hexdigest()
        self.meta['ROM_sha256'] = self.sha
        self.rom_path=self.root/'authored.nds'
        self.rom_path.write_bytes(self.rom)
        (self.package/'boot_header.bin').write_bytes(self.rom[:0x170])
        self.flush()

    def test_broad_and_narrow_r2_union_legacy_target_and_preserve_caller_origins(self):
        historical = json.loads(self.request_path.read_text())
        request = dict(historical,bank=self.positive['id'],identity=callbacks.identity(self.positive),
                       reached_entries=[dict(address=authored.O+4,mode='arm')])
        args=(self.package,request['bank'],request['identity'],[(authored.O+4,'arm')],request['contract'])
        with patch.object(compatibility.source,'ROM_SHA256',self.sha):
            prior=callbacks.inspect(*args,private_root=self.root)
            current=callbacks.inspect(*args,private_root=self.root,legacy_rom=self.rom_path)
            ordinary=broad.inspect(self.package,private_root=self.root,reviewed_bank=self.anchor)
            integrated=broad.inspect(self.package,private_root=self.root,reviewed_bank=self.anchor,legacy_rom=self.rom_path)
        self.assertIsNone(prior['novel_count'])
        self.assertEqual((current['known_count'],current['novel_count'],current['typed_seeds']),(1,0,[]))
        self.assertEqual(ordinary['counts'],dict(known=1,novel=0,unresolved=1))
        self.assertEqual(integrated['counts'],dict(known=2,novel=0,unresolved=0))
        self.assertEqual(integrated['banks'][-1]['status'],'registration_only')
        self.assertEqual([r['roots_used'] for r in integrated['banks'] if 'roots_used' in r],
                         [r['roots_used'] for r in ordinary['banks'] if 'roots_used' in r])
        self.assertNotIn('overlay_table_index',self.legacy)
        self.assertEqual(json.loads((self.package/'preparation.json').read_text()),self.meta)

    def test_legacy_never_satisfies_the_caller_bank_requirement(self):
        with patch.object(compatibility.source,'ROM_SHA256',self.sha), self.assertRaisesRegex(ValueError,'positive overlay'):
            callbacks.inspect(self.package,self.legacy['id'],callbacks.identity(self.positive),[(authored.O,'arm')],
                json.loads(self.request_path.read_text())['contract'],private_root=self.root,legacy_rom=self.rom_path)


if __name__ == '__main__':
    unittest.main()
