"""Authored rooted-overlay generation and identity/validation boundaries."""
import hashlib
import json
from pathlib import Path
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_private_overlay_frontier as frontier
import test_private_resident_region as fixtures


class OverlayFrontier(unittest.TestCase):
    def setUp(self):
        f=fixtures.RegionTests('test_row_checks_follow_shared_validation_descriptor');f.setUp()
        self.addCleanup(f.doCleanups);self.f=f;self.start=0x02140000;self.raw=bytes(range(128))
        self.row=dict(cpu=0,source_kind='owned_rom_overlay',overlay_id=11,overlay_table_index=11,file_id=11,
            runtime_start=self.start,size=128,source_rom_offset=4096,source_start=4096,
            overlay_sha256=hashlib.sha256(self.raw).hexdigest(),pc=self.start+16,thumb=0)
        self.args=SimpleNamespace(package=f.pkg,run=f.pkg/'run',out=f.root/'overlay-child',private_root=f.root,
            source=f.args.source,evidence=f.pkg/'observed.json',max_new_entries=32)
        sample=self.raw[16:32]
        prefix=dict(pc=self.row['pc'],thumb=0,size=16,hashes=[frontier.rooted.source.fnv32(sample[:n]) for n in (4,8,16)])
        self.observation=dict(observation_kind='live_frontier_prefix',origin_run=str(self.args.run),frontier_prefix=prefix)
        self.args.evidence.write_text(json.dumps(self.observation))
        (self.args.run/'stderr.log').write_text('native copy prefix hashes=%x,%x,%x\nnative copy mapping unresolved available=16\nDEV_BOOT_STOP reason=missing native code cpu=0 pc=%08x mode=ARM\n'%(*prefix['hashes'],prefix['pc']))
        source=patch.object(frontier.rooted.source,'load_overlay',return_value=(self.row,self.raw));source.start();self.addCleanup(source.stop)
        self.invalid=set()
        self.expected_roots=1

    def emit(self,command,**kwargs):
        out=Path(command[command.index('--out')+1]);name=command[command.index('--bank')+1]
        config=(out/(name+'.toml')).read_text()
        self.assertNotIn('authoritative_entry_points',config)
        self.assertIn('mode="arm"',config);self.assertIn('name="static_root_0"',config)
        self.assertEqual(config.count('[[entry_point]]'),self.expected_roots);self.assertNotIn('\nsize=4\n',config)
        self.assertIn('--validate-live-bytes',command);self.assertEqual(kwargs['env']['NDSRECOMP_NO_RELOC_SCAN'],'1')
        keys={(self.start+i,'arm') for i in (16,20,24)}
        (out/(name+'_dispatch.c')).write_text(fixtures.dispatch(name,keys,self.invalid))
        for suffix in ('.c','.h'):(out/(name+suffix)).write_text('/* authored generated flow */')

    def old_bank(self,key,**changes):
        bank=dict(self.row,id='copy_cpu0_88',entry_count=1);bank.update(changes)
        self.f.meta['extra_banks'].append(bank);self.f.save_meta()
        (self.f.pkg/(bank['id']+'.bin')).write_bytes(self.raw)
        (self.f.pkg/(bank['id']+'_dispatch.c')).write_text(fixtures.dispatch(bank['id'],{key}))
        for suffix in ('.toml','.h','.c','_identity.c'):(self.f.pkg/(bank['id']+suffix)).write_text('/* authored old bank */')

    def retained_observation(self, first_same=False):
        # Two authored stops in the original package. Only the first generated the direct child.
        origin=self.f.pkg
        header=bytes(0x170)
        (origin/'boot_header.bin').write_bytes(header)
        (origin/'boot_header.inc').write_text('/* authored */')
        self.f.meta.update(boot_header={'sha256':hashlib.sha256(header).hexdigest()}, ROM_sha256=frontier.rooted.source.ROM_SHA256)
        self.f.save_meta()
        # Give both authored runs the normal session layout used by retention.
        original_run=origin/'run-01'
        self.args.run.rename(original_run)
        self.args.run=original_run
        first=self.row if first_same else dict(self.row,overlay_id=12,file_id=12,overlay_table_index=12)
        first_observation=dict(self.observation,origin_run=str(original_run))
        first_observation.update({k:first[k] for k in frontier.rooted.IDENTITY})
        self.args.evidence.write_text(json.dumps(first_observation))
        with patch.object(frontier.rooted.source,'load_overlay',return_value=(first,self.raw)), \
             patch.object(frontier.subprocess,'run',side_effect=self.emit):
            result=frontier.prepare(self.args)
        self.assertNotIn('observation_lineage',result)
        self.args.package=self.args.out
        self.args.out=self.f.root/'second-child'
        self.args.observation_package=origin
        self.args.run=origin/'run-20';self.args.run.mkdir()
        for name in ('stderr.log','process.json'):
            (self.args.run/name).write_bytes((original_run/name).read_bytes())
        self.args.evidence=origin/'second-stop.json'
        observation=dict(self.observation,origin_run=str(self.args.run))
        observation.update({k:self.row[k] for k in frontier.rooted.IDENTITY})
        self.args.evidence.write_text(json.dumps(observation))

    def test_predecessor_preparation_independent_replay_and_retention(self):
        import arm9_inline_switch_inventory as inventory
        self.retained_observation()
        with patch.object(frontier.subprocess,'run',side_effect=self.emit):
            result=frontier.prepare(self.args)
        self.assertEqual(result['origin_run'],str(self.args.run))
        self.assertEqual(result['observation_lineage']['observation_package'],str(self.f.pkg))
        final=self.args.out
        meta=json.loads((final/'preparation.json').read_bytes());bank=meta['extra_banks'][-1]
        ctx=dict(config=(final/(bank['id']+'.toml')).read_text(),raw=self.raw,load=self.start,
                 roots={(self.start+16,'arm')},known={(self.start+i,'arm') for i in (16,20,24)})
        def replay(report):
            inventory._root_proof(ctx,bank,report,final,self.f.root,self.f.raw,meta)
        replay(result)
        for bad in [dict(result,observation_lineage={}),dict(result,guard_cases={}),dict(result,prior_exact_overlay_keys=42)]:
            with self.assertRaises(ValueError):replay(bad)
        with patch.object(frontier.rooted.source,'load_overlay',return_value=(self.row,self.raw[::-1])):
            with self.assertRaisesRegex(ValueError,'payload'):replay(result)
        import retain_private_dev_boot as retention
        protected=retention.overlay_proof_files(self.f.root,[self.f.pkg,self.args.package,final],{final.name})
        for directory in (self.f.pkg,self.args.package):
            self.assertTrue({directory/'boot_header.bin',directory/'image0.bin',directory/'preparation.json'}<=protected)
        self.assertIn(self.args.run/'stderr.log',protected)
        log=self.args.run/'stderr.log';log.write_text(log.read_text()+'additional diagnostic\n')
        with self.assertRaisesRegex(ValueError,'provenance'):replay(result)

    def test_predecessor_rejects_wrong_origin_rewritten_lineage_and_guard(self):
        self.retained_observation()
        args=self.args;current=args.package
        original=(current/'preparation.json').read_bytes()
        meta=json.loads(original)
        for field,value in [('current_preparation_operation','unrelated'),('ROM_sha256','other'),
                            ('extra_banks',list(reversed(meta['extra_banks'])))]:
            (current/'preparation.json').write_text(json.dumps(dict(meta,**{field:value})))
            with self.subTest(field=field),self.assertRaises(ValueError):frontier.prepare(args)
            self.assertFalse(args.out.exists())
        (current/'preparation.json').write_bytes(original)
        with patch.object(args,'guard_source_bank','copy_cpu0_1',create=True),self.assertRaisesRegex(ValueError,'guard'):
            frontier.prepare(args)
        with patch.object(args,'observation_package',current),self.assertRaisesRegex(ValueError,'parent/run'):
            frontier.prepare(args)
        for name in ('boot_header.bin','image0.bin'):
            path=current/name;data=path.read_bytes();path.write_bytes(data[::-1]+b'!')
            with self.subTest(name=name),self.assertRaisesRegex(ValueError,'ROM, header or ARM9'):frontier.prepare(args)
            path.write_bytes(data)
        report=current/'observed-overlay-root.json'
        body=json.loads(report.read_bytes());body['parent']=str(self.f.root/'sibling')
        report.write_text(json.dumps(body))
        with self.assertRaisesRegex(ValueError,'direct observed-overlay or inline-switch extension'):frontier.prepare(args)
        self.assertFalse(args.out.exists())

    def test_digest_bound_inline_batch_requires_every_appended_group(self):
        self.retained_observation()
        current=self.args.package; manifest=current/'preparation.json'
        base=json.loads((self.f.pkg/'preparation.json').read_bytes())
        child=json.loads(manifest.read_bytes())
        first=child['extra_banks'][-1]
        sidecar=current/'inline-switch-batch.json'
        first=dict(first,root_evidence_kind='static_field_callback_cfg_entry',evidence=str(sidecar))
        second=dict(first,id='copy_cpu0_%d'%(len(base['extra_banks'])+1),overlay_id=15)
        (current/(second['id']+'.bin')).write_bytes(self.raw)
        groups=[dict(id=b['id'],identity={k:b[k] for k in frontier.rooted.IDENTITY},
                     added_dispatch_entries=b['entry_count']) for b in (first,second)]
        digest=hashlib.sha256((self.f.pkg/'preparation.json').read_bytes()).hexdigest()
        report=dict(schema='ivalice-inline-switch-batch-v1',parent=str(self.f.pkg),
                    parent_preparation_sha256=digest,case_pattern='r2_factory_arguments',groups=groups)
        child=dict(base,status='INLINE_SWITCH_BATCH_GENERATED_NOT_RUN',current_preparation_operation='inline_switch_batch',
                   extra_banks=base['extra_banks']+[first,second])
        def install(receipt):
            sidecar.write_text(json.dumps(receipt))
            manifest.write_text(json.dumps(dict(child,inline_switch_batch=receipt)))
        for invalid in (dict(report,parent_preparation_sha256='0'*64),dict(report,groups=groups[:1]),
                        dict(report,groups=groups[::-1])):
            install(invalid)
            with self.assertRaises(ValueError):frontier.prepare(self.args)
            self.assertFalse(self.args.out.exists())
        install(report)
        receipt=frontier.bind_lineage(current,self.f.pkg,self.args.run,self.args.evidence,self.f.root)
        self.assertEqual(receipt['observation_preparation_sha256'],digest)
        with patch.object(frontier.subprocess,'run',side_effect=self.emit):
            # Complete the second authored batch bank for the ordinary package copier.
            for suffix in frontier.rooted.region.BANK_FILES:
                if suffix!='.bin':
                    (current/(second['id']+suffix)).write_bytes((current/(first['id']+suffix)).read_bytes())
            self.assertEqual(frontier.prepare(self.args)['observation_lineage'],receipt)

    def test_inherited_target_bank_must_preserve_its_actual_dispatch(self):
        self.old_bank((self.start+20,'arm'))
        self.retained_observation()
        name='copy_cpu0_88_dispatch.c'
        original=(self.f.pkg/name).read_bytes()
        changed=self.args.package/name
        changed.unlink()  # Break the fixture hard link before altering only the child.
        changed.write_bytes(original+b'/* changed */')
        with self.assertRaisesRegex(ValueError,'retained predecessor overlay registration changed'):
            frontier.prepare(self.args)
        self.assertFalse(self.args.out.exists())
        self.assertEqual((self.f.pkg/name).read_bytes(),original)

    def test_intervening_registration_rejects_old_stop_before_generation(self):
        self.retained_observation(first_same=True)
        with self.assertRaisesRegex(ValueError,'already registered'):frontier.prepare(self.args)
        self.assertFalse(self.args.out.exists())

    def test_actual_root_discovers_flow_without_sweeping_and_preserves_parent(self):
        self.old_bank((self.start+20,'arm'))
        before={p.name:p.read_bytes() for p in self.f.pkg.iterdir() if p.is_file()}
        with patch.object(frontier.subprocess,'run',side_effect=self.emit):result=frontier.prepare(self.args)
        self.assertEqual(result['added_dispatch_entries'],2);self.assertEqual(result['prior_exact_overlay_keys'],1)
        self.assertEqual(result['parent_preparation_sha256'],hashlib.sha256(before['preparation.json']).hexdigest())
        meta=json.loads((self.args.out/'preparation.json').read_text())
        self.assertEqual(meta['extra_banks'][-1]['root_evidence_kind'],'observed_frontier_cfg_entry')
        for name,data in before.items():self.assertEqual((self.f.pkg/name).read_bytes(),data)

    def test_another_overlay_identity_cannot_suppress_same_address(self):
        self.old_bank((self.start+16,'arm'),overlay_id=12,file_id=12,overlay_table_index=12)
        with patch.object(frontier.subprocess,'run',side_effect=self.emit):result=frontier.prepare(self.args)
        self.assertEqual(result['added_dispatch_entries'],3);self.assertEqual(result['prior_exact_overlay_keys'],0)

    def test_opposite_mode_does_not_suppress_observed_arm_key(self):
        self.old_bank((self.start+16,'thumb'))
        with patch.object(frontier.subprocess,'run',side_effect=self.emit):result=frontier.prepare(self.args)
        self.assertEqual(result['added_dispatch_entries'],3)

    def test_registered_exact_frontier_fails_before_new_output(self):
        self.old_bank((self.start+16,'arm'))
        with self.assertRaisesRegex(ValueError,'already registered'):frontier.prepare(self.args)
        self.assertFalse(self.args.out.exists())

    def test_incomplete_frontier_validation_never_publishes_preparation(self):
        self.invalid={self.start+16}
        with patch.object(frontier.subprocess,'run',side_effect=self.emit):
            with self.assertRaisesRegex(ValueError,'root lacks'):frontier.prepare(self.args)
        self.assertFalse((self.args.out/'preparation.json').exists())

    def test_explicit_row_budget_is_enforced_after_real_discovery(self):
        self.args.max_new_entries=2
        with patch.object(frontier.subprocess,'run',side_effect=self.emit):
            with self.assertRaisesRegex(ValueError,'bounded novel'):frontier.prepare(self.args)
        self.assertFalse((self.args.out/'preparation.json').exists())

    def test_same_pc_from_another_run_or_prefix_cannot_authorize_generation(self):
        self.observation['origin_run']=str(self.f.pkg/'different-run')
        self.args.evidence.write_text(json.dumps(self.observation))
        with self.assertRaisesRegex(ValueError,'same requested run'):frontier.prepare(self.args)
        self.assertFalse(self.args.out.exists())
        self.observation['origin_run']=str(self.args.run);self.observation['frontier_prefix']['hashes'][0]^=1
        self.args.evidence.write_text(json.dumps(self.observation))
        with self.assertRaisesRegex(ValueError,'same requested run'):frontier.prepare(self.args)
        self.assertFalse(self.args.out.exists())

    def test_legacy_identity_is_resolved_before_counting_an_existing_root(self):
        self.old_bank((self.start+16,'arm'))
        self.f.meta['extra_banks'][-1].pop('overlay_table_index');self.f.save_meta()
        with patch.object(frontier,'bound_overlay_rows',return_value=[dict(self.row)]):
            with self.assertRaisesRegex(ValueError,'already registered'):frontier.prepare(self.args)
        self.assertFalse(self.args.out.exists())

    def test_ambiguous_legacy_table_identity_is_not_guessed(self):
        self.old_bank((self.start+20,'arm'))
        self.f.meta['extra_banks'][-1].pop('overlay_table_index');self.f.save_meta()
        with patch.object(frontier,'bound_overlay_rows',return_value=[dict(self.row),dict(self.row,overlay_table_index=12)]):
            with self.assertRaisesRegex(ValueError,'unique bound table'):frontier.prepare(self.args)
        self.assertFalse(self.args.out.exists())

    def test_inline_case_closure_is_completed_before_publishing_one_bank(self):
        calls=[]
        def emit(command,**kwargs):
            calls.append(command);self.expected_roots=len(calls);self.emit(command,**kwargs)
        sites=[dict(compare=self.start+16,dispatch=self.start+20,cases=[self.start+24])]
        with patch.object(frontier.subprocess,'run',side_effect=emit),patch.object(frontier,'inline_switch_roots',side_effect=[({self.start+24},sites),(set(),sites)]):
            result=frontier.prepare(self.args)
        self.assertEqual(len(calls),2);self.assertEqual(len(result['typed_seeds']),2)
        self.assertEqual(result['added_dispatch_entries'],3)
        self.assertFalse(list(self.args.out.glob('overlay-work-*')))


if __name__=='__main__':unittest.main()
