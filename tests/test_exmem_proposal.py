"""Real authored readiness entries. No game data, reference execution or launch."""
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_exmem_proposal as proposal
import retained_post_sync_inventory as inventories
from test_arm9_post_sync_result_review import fixture as base_fixture,write

# Independently authored eight-word sample; the final call is an excluded marker.
WORDS=[0xe1d210b0,0xe3811b02,0xe3a0602a,0xe3a07009,0xe1c210b0,0xe1d210b0,0xe3811080,0xe1c210b0,0xeb000000]
RAW=struct.pack('<9I',*WORDS)

def legacy_snapshot(names,root,checked):
    def identity(n):
        h=checked.get(str((proposal.REPO/n).resolve()))
        return h if h is not None else hashlib.sha256((proposal.REPO/n).read_bytes()).hexdigest()
    return {'schema':1,'roots':[root],'sources':{n:identity(n) for n in names}}

def authored_row(case,first,quantum):
    start={'now':1000,'turns':1000,'cpu_steps':[1000,2000],'memory_ops':[100,200],'history_events':408,'delay_used':17}
    retired=[[0,0x02001000+4*i] for i in range(45)];next_cpu=first;remaining=0;peer=0;blocked=False;entered=None
    while len(retired)<141:
        if next_cpu==1 and blocked:next_cpu=0;remaining=0
        c=next_cpu;index=len(retired);retired.append([c,0x02001000+4*index])
        if c==1:
            peer+=1
            if peer==21:blocked=True;entered=start['now']+index
        if not remaining:remaining=quantum
        remaining-=1
        if not remaining:next_cpu=c^1
    cpus=[]
    for c in (0,1):
        registers=[0]*16;registers[2]=proposal.ADDRESS;registers[13]=0x3000;registers[14]=0x02002000;registers[15]=proposal.IMAGE_BASE if c==0 else 0x02003000
        registers[0]=1024 if c else 0
        frames=[[c,0x02002000,31,0x3000] for _ in range(3)]
        cpus.append({'registers':registers,'known_registers':[r for r in range(16) if r!=1 or c==1],
            'flags':0xff if c else 0xdf,'flags_known':0,'pc':registers[15],'pending':frames,'steps':sum(x[0]==c for x in retired),'stopped':False})
    pending={'active':True,'deadline':entered+1024,'entered_at':entered,'input':1024,'request_pc':cpus[1]['pc'],
        'continuation':cpus[1]['pc']+2,'frames':cpus[1]['pending'],'depth':3,'sp':0x3000,'lr':0x02002000,'control':255}
    events=[[6,0,0x02001000,0x04000180,0,1000+i] for i in range(18)]
    endpoint={'now':1141,'turns':1141,'cpu_steps':[1120,2021],'memory_ops':[158,211],'events':events,
        'whole_history_events':426,'delay_used':1041,'pending':pending,'cpu':cpus,'blocked':[False,True],
        'halted':[False,False],'port_pending_active':True,'banks':'preserve','frame_comparison':'exact active',
        'register_comparison':'known only'}
    return {'case':case,'first':first,'quantum':quantum,'start_accounting':start,'endpoint':endpoint,
        'retired':retired,'additional_time':141,'additional_memory_ops':[58,11],
        'limits':dict(proposal.LIMITS,additional_delay_budget=1024),
        'final_memory':{'state_sha256':'1'*64,'known_bytes_sha256':'2'*64,'derived_permissions_sha256':'3'*64,'seal_count':0},
        'stop_instruction':{'pc':proposal.IMAGE_BASE,'raw':WORDS[0],'executed':False}}

def fixture(root):
    args,seal,result=base_fixture(root);out=args.experiment
    data=json.loads((out/'expectations-private.json').read_bytes());manifest=json.loads((out/'native-post-sync-experiment-private.json').read_bytes())
    data['post_sync_proposal']['schedules']=[authored_row(c,f,q) for c in (0,1) for f in (0,1) for q in (1,2,4)]
    support={n:hashlib.sha256((proposal.REPO/n).read_bytes()).hexdigest() for n in inventories.SUPPORT}
    proposal_snapshot=legacy_snapshot(inventories.PROPOSAL,'tools/prepare_post_sync_proposal.py',seal['checked'])
    analysis_snapshot=legacy_snapshot(inventories.ANALYSIS,'tools/inspect_post_sync.py',seal['checked'])
    data['post_sync_proposal'].update(reference_snapshot=proposal_snapshot,analysis_reference_snapshot=analysis_snapshot,
        authored_support_sources=deepcopy(support),profile={'reference_snapshot':deepcopy(proposal_snapshot)})
    data['post_sync_analysis']={'reference_snapshot':deepcopy(analysis_snapshot),'authored_support_sources':deepcopy(support)}
    data['reports']=[{'case':c,'trace':[]} for c in (0,1)]
    for r in data['setup_reports']:r['trace']=[]
    for c in (0,1):
        for suffix,raw in (('bytes',RAW),('state',b'\1'*36)):
            p=Path(data['checkpoint'])/('case%d-final-%s.bin'%(c,suffix));p.write_bytes(raw)
            data['inputs'][str(p)]=hashlib.sha256(raw).hexdigest()
    image=root/'main-image-private.bin';image.write_bytes(RAW);data['inputs'][str(image)]=hashlib.sha256(RAW).hexdigest()
    manifest['inputs']=deepcopy(data['inputs']);manifest['files']['expectations-private.json']=write(out/'expectations-private.json',data)
    manifest['files']['native-delay-experiment-private.json']=write(out/'native-delay-experiment-private.json',{'authored':True})
    plan=json.loads((out/'banks-plan-private.json').read_bytes());plan['expectations_sha256']=manifest['files']['expectations-private.json']
    manifest['files']['banks-plan-private.json']=write(out/'banks-plan-private.json',plan)
    mh=write(out/'native-post-sync-experiment-private.json',manifest);checked=deepcopy(seal['checked'])
    checked.update(manifest['inputs']);checked.update({str(out/n):h for n,h in manifest['files'].items()});checked[str(out/'native-post-sync-experiment-private.json')]=mh
    seal.update(checked=checked,manifest_sha256=mh);result.update(checked=checked,manifest_sha256=mh)
    write(out/'execution-seal-private.json',seal);write(out/'execution-result-private.json',result)
    preservation=root/'preservation';artifact_hashes={str(out/n):hashlib.sha256((out/n).read_bytes()).hexdigest() for n in ('execution-seal-private.json','execution-result-private.json','native-post-sync-experiment-private.json','native-execution-private.log')}
    write(preservation/'preservation-private.json',{'sources':{n:checked[str((proposal.REPO/n).resolve())] for n in inventories.PRESERVED_PUBLIC},'original_artifact_hashes':artifact_hashes})
    assessment=root/'assessment.json';write(assessment,{'strengthened_retained_outcome_verified':True,
        'original_checked_identities':checked,'original_runner_snapshot':deepcopy(seal['runner_snapshot']),
        'current_runner_snapshot':deepcopy(seal['runner_snapshot']),
        'assessment_snapshot':legacy_snapshot(inventories.ASSESSMENT,'tools/audit_native_post_sync.py',checked),
        'outcome':{'execution_log_sha256':artifact_hashes[str(out/'native-execution-private.log')]}})
    return SimpleNamespace(private_root=root,source=args.source,experiment=out,preservation=preservation,assessment=assessment,out=root/'new-proposal')

def rebind_authored(args,mutate):
    """Deliberately rebuild dummy bindings so semantic controls reach validators."""
    out=args.experiment;data=json.loads((out/'expectations-private.json').read_bytes());m=json.loads((out/'native-post-sync-experiment-private.json').read_bytes())
    seal=json.loads((out/'execution-seal-private.json').read_bytes());result=json.loads((out/'execution-result-private.json').read_bytes())
    mutate(data,m,seal,result)
    m['files']['expectations-private.json']=write(out/'expectations-private.json',data)
    plan=json.loads((out/'banks-plan-private.json').read_bytes());plan['expectations_sha256']=m['files']['expectations-private.json']
    m['files']['banks-plan-private.json']=write(out/'banks-plan-private.json',plan)
    mh=write(out/'native-post-sync-experiment-private.json',m)
    seal['checked'].update({str(out/n):h for n,h in m['files'].items()});seal['checked'][str(out/'native-post-sync-experiment-private.json')]=mh
    seal['manifest_sha256']=mh;result.update(checked=deepcopy(seal['checked']),manifest_sha256=mh,runner_snapshot=deepcopy(seal['runner_snapshot']))
    write(out/'execution-seal-private.json',seal);write(out/'execution-result-private.json',result)
    p=json.loads((args.preservation/'preservation-private.json').read_bytes())
    p['original_artifact_hashes']={str(out/n):hashlib.sha256((out/n).read_bytes()).hexdigest() for n in ('execution-seal-private.json','execution-result-private.json','native-post-sync-experiment-private.json','native-execution-private.log')}
    write(args.preservation/'preservation-private.json',p)
    a=json.loads(args.assessment.read_bytes());a['original_checked_identities']=deepcopy(seal['checked']);a['original_runner_snapshot']=deepcopy(seal['runner_snapshot']);write(args.assessment,a)

class ExmemProposalTests(unittest.TestCase):
    def entry(self,args):
        with patch('subprocess.run',side_effect=AssertionError('process launch prohibited')),patch('subprocess.check_output',side_effect=AssertionError('process launch prohibited')),patch('builtins.print'):
            return proposal.prepare(args)
    def test_real_entry_rejects_self_consistent_essential_source_omission(self):
        with TemporaryDirectory() as d:
            args=fixture(Path(d));name='runtime/ivalice_native_context.c'
            def omit(data,m,seal,result):
                data['public_sources'].pop(name);m['public_sources'].pop(name)
                seal['checked'].pop(str((proposal.REPO/name).resolve()))
            rebind_authored(args,omit)
            with self.assertRaisesRegex(ValueError,'retained public inventory'):self.entry(args)
            self.assertFalse(args.out.exists())
    def test_frozen_sets_match_legacy_public_definitions_not_current_enlarged_closure(self):
        from prepare_native_post_sync import PUBLIC
        self.assertEqual(inventories.PUBLIC,set(PUBLIC))
        for expected,root in ((inventories.ANALYSIS,'tools/inspect_post_sync.py'),(inventories.PROPOSAL,'tools/prepare_post_sync_proposal.py'),
                (inventories.REFERENCE,'tools/prepare_native_post_sync.py'),(inventories.RUNNER,'tools/run_native_post_sync.py'),
                (inventories.ASSESSMENT,'tools/audit_native_post_sync.py')):
            self.assertEqual(expected,set(proposal.capture(proposal.REPO,(root,))['sources']))
        self.assertNotIn('runtime/ivalice_exmem.c',inventories.PUBLIC)
        self.assertNotIn('tools/prepare_exmem_proposal.py',inventories.RUNNER)
    def test_real_entry_rejects_omissions_and_extras_in_historical_categories(self):
        controls=('public_bridge','reference','runner','support','analysis','profile','preservation','assessment',
                  'extra_public','extra_reference','extra_runner','extra_support','extra_checked')
        for category in controls:
            with self.subTest(category=category),TemporaryDirectory() as d:
                args=fixture(Path(d));extra='tools/prepare_exmem_proposal.py';extra_h=hashlib.sha256((proposal.REPO/extra).read_bytes()).hexdigest()
                def mutate(data,m,seal,result):
                    if category=='public_bridge':
                        n='runtime/ivalice_native_arm_bridge.h';data['public_sources'].pop(n);m['public_sources'].pop(n);seal['checked'].pop(str((proposal.REPO/n).resolve()))
                    if category=='reference':
                        n='tools/native_delay_reference.py';data['reference_sources'].pop(n);m['reference_sources'].pop(n);seal['runner_snapshot']['sources'].pop(n);seal['checked'].pop(str((proposal.REPO/n).resolve()))
                    if category=='runner':seal['runner_snapshot']['sources'].pop('tools/run_native_post_sync.py')
                    if category=='support':
                        data['post_sync_proposal']['authored_support_sources'].pop('tools/native_arm_admission.py')
                        data['post_sync_analysis']['authored_support_sources'].pop('tools/native_arm_admission.py')
                    if category=='analysis':
                        data['post_sync_proposal']['analysis_reference_snapshot']['sources'].pop('tools/post_sync_reference.py')
                        data['post_sync_analysis']['reference_snapshot']['sources'].pop('tools/post_sync_reference.py')
                    if category=='profile':data['post_sync_proposal']['profile']['reference_snapshot']['sources'].pop('tools/prepare_post_sync_proposal.py')
                    if category=='extra_public':data['public_sources'][extra]=m['public_sources'][extra]=extra_h
                    if category=='extra_reference':data['reference_sources'][extra]=m['reference_sources'][extra]=extra_h
                    if category=='extra_runner':seal['runner_snapshot']['sources'][extra]=extra_h
                    if category=='extra_support':data['post_sync_proposal']['authored_support_sources'][extra]=extra_h
                    if category.startswith('extra_'):seal['checked'][str((proposal.REPO/extra).resolve())]=extra_h
                rebind_authored(args,mutate)
                if category=='preservation':
                    p=json.loads((args.preservation/'preservation-private.json').read_bytes());p['sources'].pop('CMakeLists.txt');write(args.preservation/'preservation-private.json',p)
                if category=='assessment':
                    a=json.loads(args.assessment.read_bytes());a['assessment_snapshot']['sources'].pop('tools/audit_native_post_sync.py');write(args.assessment,a)
                with self.assertRaisesRegex(ValueError,'retained .*inventory'):self.entry(args)
                self.assertFalse(args.out.exists())
    def test_all_retained_inventory_tables_validate_before_identity_iteration(self):
        with TemporaryDirectory() as d:
            args=fixture(Path(d));out=args.experiment
            values=[json.loads((out/n).read_bytes()) for n in ('native-post-sync-experiment-private.json','expectations-private.json','execution-seal-private.json','execution-result-private.json')]
            values += [json.loads(args.assessment.read_bytes()),json.loads((args.preservation/'preservation-private.json').read_bytes())]
            inventories.validate(*values,proposal.REPO)
            m,data,seal,result,assessment,p=values
            # Every declared table, including mirrors, has its own omission check.
            tables=[m['public_sources'],data['public_sources'],m['reference_sources'],data['reference_sources'],
                seal['runner_snapshot']['sources'],result['runner_snapshot']['sources'],assessment['original_runner_snapshot']['sources'],
                assessment['current_runner_snapshot']['sources'],assessment['assessment_snapshot']['sources'],p['sources'],
                data['post_sync_proposal']['reference_snapshot']['sources'],data['post_sync_proposal']['analysis_reference_snapshot']['sources'],
                data['post_sync_analysis']['reference_snapshot']['sources'],data['post_sync_proposal']['authored_support_sources'],
                data['post_sync_analysis']['authored_support_sources'],data['post_sync_proposal']['profile']['reference_snapshot']['sources']]
            for i,table in enumerate(tables):
                name=next(iter(table));h=table.pop(name)
                with self.subTest(table=i),self.assertRaisesRegex(ValueError,'inventory'):inventories.validate(*values,proposal.REPO)
                table[name]=h
            for snapshot in (seal['runner_snapshot'],assessment['assessment_snapshot'],data['post_sync_proposal']['profile']['reference_snapshot']):
                roots=snapshot['roots'];snapshot['roots']=['tools/prepare_exmem_proposal.py']
                with self.assertRaisesRegex(ValueError,'schema/roots'):inventories.validate(*values,proposal.REPO)
                snapshot['roots']=roots
    def test_real_entry_freezes_48_authored_predictions_and_preserves_inputs(self):
        with TemporaryDirectory() as d:
            args=fixture(Path(d));before={p:p.read_bytes() for p in args.experiment.iterdir() if p.is_file()}
            record=self.entry(args)
            self.assertEqual(record['case_count'],48);self.assertFalse(record['original_crossing_authorized'])
            self.assertEqual(len({(r['case'],r['first'],r['quantum'],r['exmem_fixture']) for r in record['schedules']}),48)
            for name,h in record['source_preservation']['files'].items():self.assertEqual(hashlib.sha256((args.out/'public-sources'/name).read_bytes()).hexdigest(),h)
            for r in record['schedules']:
                self.assertEqual(r['after']['now'],1149);self.assertEqual(r['after']['cpu_steps'],[1128,2021])
                self.assertEqual(r['after']['memory_ops'],[162,211]);self.assertEqual(r['after']['whole_history_events'],430)
                self.assertEqual(r['absolute_limits'],{'time':5096,'turns':5096,'cpu_steps':[5096,6096],'memory_ops':[4196,4296],'arm7_delay_used':1041})
                self.assertEqual(r['after']['cpu'][1],r['before']['cpu'][1]);self.assertEqual(r['after']['pending'],r['before']['pending'])
                self.assertEqual([e[5] for e in r['new_io_events']],[1141,1145,1146,1148]);self.assertEqual(r['after']['cpu'][0]['registers'][6:8],[42,9])
                self.assertFalse(r['prediction_executed']);self.assertFalse(r['following_call_executed'])
            for p,raw in before.items():self.assertEqual(p.read_bytes(),raw)
    def test_literal_field_expectations_independent_of_model(self):
        expected=[([0,0x800,0x800,0x880],[0x880,0x8ff]),([0xa093,0xa893,0xa893,0xa893],[0xa893,0xa8e4]),
                  ([0x4855,0x4855,0x4855,0x48d5],[0x48d5,0x48aa]),([0xe8ff]*4,[0xe8ff,0xe881])]
        for fixture_,(values,views) in zip(proposal.PARAMETERS,expected):
            r=proposal.derive(authored_row(0,0,1),RAW,fixture_)
            self.assertEqual([e[4] for e in r['new_io_events']],values);self.assertEqual(r['final_exmem_views'],views)
            self.assertIn(1,r['after']['cpu'][0]['known_registers']);self.assertEqual(r['after']['cpu'][0]['flags_known'],0)
    def test_independent_constant_orderings_keep_same_static_definitions(self):
        from itertools import permutations
        for middle in permutations(WORDS[1:4]):
            words=[WORDS[0]]+list(middle)+WORDS[4:]
            r=proposal.derive(authored_row(0,0,1),struct.pack('<9I',*words),proposal.PARAMETERS[0])
            self.assertEqual(r['after']['cpu'][0]['registers'][6:8],[42,9]);self.assertEqual(r['final_exmem_views'],[0x880,0x8ff])
    def test_matrix_and_typed_keys_reject(self):
        rows=[authored_row(c,f,q) for c in (0,1) for f in (0,1) for q in (1,2,4)]
        for kind in ('missing','duplicate','unexpected','boolean'):
            data=deepcopy(rows)
            if kind=='missing':data.pop()
            if kind=='duplicate':data[-1]=deepcopy(data[0])
            if kind=='unexpected':data[-1]['quantum']=3
            if kind=='boolean':data[0]['case']=False
            with self.subTest(kind=kind),self.assertRaises(ValueError):proposal.matrix(data)
    def test_unsupported_prefix_unknowns_and_scope_reject(self):
        for index,word in ((0,0x11d210b0),(1,0xe3911b02),(2,0xee070f9a),(3,0xe3a0d000),(4,0xe1e210b0),(6,0xe3811001),(8,0xea000000)):
            words=list(WORDS);words[index]=word
            with self.subTest(index=index),self.assertRaises(ValueError):proposal.prefix_proof(struct.pack('<9I',*words),authored_row(0,0,1)['endpoint']['cpu'][0])
        row=authored_row(0,0,1);row['endpoint']['cpu'][0]['known_registers'].remove(2)
        with self.assertRaisesRegex(ValueError,'address not independently known'):proposal.derive(row,RAW,proposal.PARAMETERS[0])
    def test_pending_bounds_and_global_stop_controls(self):
        for kind in ('deadline','request','budget','history','steps','frames','mode','clock','executed_word'):
            row=authored_row(0,0,1)
            if kind=='deadline':row['endpoint']['pending']['deadline']=row['endpoint']['now']+8
            if kind=='request':row['limits']['additional_requests']=2
            if kind=='budget':row['limits']['additional_steps_per_cpu']=8192
            if kind=='history':row['endpoint']['whole_history_events']=513
            if kind=='steps':row['endpoint']['cpu_steps'][0]+=1
            if kind=='frames':row['endpoint']['pending']['depth']=2
            if kind=='mode':row['endpoint']['cpu'][0]['flags']|=32
            if kind=='clock':row['endpoint']['now']+=1
            if kind=='executed_word':row['stop_instruction']['raw']^=1
            with self.subTest(kind=kind),self.assertRaises(ValueError):proposal.derive(row,RAW,proposal.PARAMETERS[0])
    def test_scope_rejected_before_private_reads_even_with_ancestor_root(self):
        with TemporaryDirectory() as d:
            args=fixture(Path(d));args.private_root=proposal.REPO.parent;args.out=proposal.REPO/'forbidden-exmem-output'
            with patch.object(Path,'read_bytes',side_effect=AssertionError('private read before scope')):
                # Public stable() reads are separate; exercise the real scope entry.
                reads=proposal.Reads(args.private_root,args.source)
                for p in (args.out,proposal.REPO/'README.md'):
                    with self.assertRaisesRegex(ValueError,'scope|repository'):reads.private(p)
    def test_real_entry_scope_checks_precede_evidence_read(self):
        for field in ('out','experiment'):
            with self.subTest(field=field),TemporaryDirectory() as d:
                args=fixture(Path(d));args.private_root=proposal.REPO.parent
                external=proposal.REPO.parent/'authored-exmem-scope-no-read'
                args.experiment=external/'experiment';args.preservation=external/'preservation';args.assessment=external/'assessment.json';args.out=external/'proposal'
                setattr(args,field,proposal.REPO/'forbidden-exmem-candidate')
                original=Path.read_bytes
                def read(path,*a,**kw):
                    if not proposal.inside(path.resolve(),proposal.REPO):raise AssertionError('evidence read before scope')
                    return original(path,*a,**kw)
                with patch.object(Path,'read_bytes',autospec=True,side_effect=read),self.assertRaisesRegex(ValueError,'scope|repository'):self.entry(args)
    def test_real_entry_captured_identity_and_replacement_reject(self):
        for kind in ('wrong_hash','late_replacement','snapshot_unknown','image_changed'):
            with self.subTest(kind=kind),TemporaryDirectory() as d:
                args=fixture(Path(d));path=args.experiment/'expectations-private.json'
                if kind=='wrong_hash':path.write_bytes(path.read_bytes()+b' ')
                if kind=='snapshot_unknown':(args.experiment.parent/'checkpoint/case0-final-state.bin').write_bytes(b'\0'*36)
                if kind=='image_changed':(args.experiment.parent/'main-image-private.bin').write_bytes(b'\0'*36)
                original=Path.read_bytes;changed=[]
                def read(p,*a,**kw):
                    raw=original(p,*a,**kw)
                    if kind=='late_replacement' and p==path and not changed:p.write_bytes(raw+b' ');changed.append(True)
                    return raw
                with patch.object(Path,'read_bytes',autospec=True,side_effect=read),self.assertRaisesRegex(ValueError,'identity|changed'):
                    self.entry(args)
                self.assertFalse(args.out.exists())
    def test_current_source_and_accepted_outcome_controls(self):
        with TemporaryDirectory() as d:
            args=fixture(Path(d))
            with patch.object(proposal,'SNAPSHOT',{}),self.assertRaisesRegex(ValueError,'source closure'):self.entry(args)
            result=args.experiment/'execution-result-private.json';value=json.loads(result.read_bytes());value['exit_code']=1;write(result,value)
            with self.assertRaises(ValueError):self.entry(args)
            self.assertFalse(args.out.exists())
    def test_public_source_escape_rejects_before_outside_read(self):
        with TemporaryDirectory() as d:
            target=proposal.REPO/'runtime/ivalice_exmem.c';outside=Path(d)/'outside.c'
            resolve=Path.resolve;read=Path.read_bytes
            def redirected(p,*a,**kw):return outside if p==target else resolve(p,*a,**kw)
            def guarded(p,*a,**kw):
                if p==outside:raise AssertionError('outside support read')
                return read(p,*a,**kw)
            with patch.object(Path,'resolve',autospec=True,side_effect=redirected),patch.object(Path,'read_bytes',autospec=True,side_effect=guarded):
                with self.assertRaisesRegex(ValueError,'public support source escapes'):proposal.source_snapshot()
    def test_real_entry_semantic_coverage_pending_scope_and_identity_controls(self):
        for kind in ('duplicate','bound','completion','old_stop_executed','overlap','missing_executable','output_inside_accepted','unknown_public_identity'):
            with self.subTest(kind=kind),TemporaryDirectory() as d:
                args=fixture(Path(d))
                def mutate(data,m,seal,result):
                    row=data['post_sync_proposal']['schedules'][0]
                    if kind=='duplicate':data['post_sync_proposal']['schedules'][-1]=deepcopy(row)
                    if kind=='bound':row['limits']['additional_steps_per_cpu']=8192
                    if kind=='completion':row['endpoint']['pending']['deadline']=row['endpoint']['now']+8
                    if kind=='old_stop_executed':row['stop_instruction']['executed']=True
                    if kind=='overlap':data['reports'][0]['trace']=[{'kind':'write','physical_address':proposal.PHYSICAL,'width':4}]
                    if kind=='missing_executable':seal['checked'].pop(str(args.experiment/'cmake-build/Release/native_post_sync_test.exe'))
                    if kind=='unknown_public_identity':seal['checked'][str((proposal.REPO/'README.md').resolve())]='0'*64
                rebind_authored(args,mutate)
                if kind=='output_inside_accepted':args.out=args.experiment/'forbidden-new-proposal'
                with self.assertRaisesRegex(ValueError,'matrix|bounds|complete|unexecuted|overlaps|executable|sibling|inventory'):self.entry(args)
                self.assertFalse(args.out.exists())
    def test_exact_historical_source_is_hash_checked_never_imported(self):
        with TemporaryDirectory() as d:
            args=fixture(Path(d));name='tools/run_native_post_sync.py';archive=args.preservation/'public-sources'/name
            h=write(archive,'This is deliberately invalid Python; never import it!\n')
            p=json.loads((args.preservation/'preservation-private.json').read_bytes());p['sources'][name]=h;write(args.preservation/'preservation-private.json',p)
            def mutate(data,m,seal,result):
                data['public_sources'][name]=h;m['public_sources'][name]=h;seal['checked'][str((proposal.REPO/name).resolve())]=h;seal['runner_snapshot']['sources'][name]=h
            rebind_authored(args,mutate);record=self.entry(args)
            self.assertEqual(record['historical_evidence']['historical_source_exceptions'][name]['sha256'],h)
            self.assertFalse(record['historical_evidence']['historical_source_exceptions'][name]['archived_code_executed'])
            archive.write_bytes(b'corrupt archive');args.out=args.private_root/'second-proposal'
            with self.assertRaisesRegex(ValueError,'identity'):self.entry(args)
    def test_saved_proposal_verification_rejects_coverage_effect_and_hash_changes(self):
        with TemporaryDirectory() as d:
            args=fixture(Path(d));self.entry(args);path=args.out/'exmem-proposal-private.json';raw=path.read_bytes();h=hashlib.sha256(raw).hexdigest()
            with patch('subprocess.run',side_effect=AssertionError('launch prohibited')),patch('builtins.print'):proposal.verify(args,path,h)
            for kind in ('coverage','effect','following_call','source','hash'):
                value=json.loads(raw)
                if kind=='coverage':value['schedules'].pop()
                if kind=='effect':value['schedules'][0]['after']['now']+=1
                if kind=='following_call':value['schedules'][0]['following_call_executed']=True
                if kind=='source':value['current_source_snapshot']['support']['runtime/ivalice_exmem.c']='0'*64
                changed=json.dumps(value).encode();path.write_bytes(changed)
                expected=h if kind=='hash' else hashlib.sha256(changed).hexdigest()
                with self.subTest(kind=kind),patch('builtins.print'),self.assertRaisesRegex(ValueError,'differs|identity'):proposal.verify(args,path,expected)
    def test_rooted_reader_hashes_consumed_bytes_and_rejects_duplicate_json(self):
        with TemporaryDirectory() as d:
            root=Path(d);reads=proposal.Reads(root,root/'upstream');p=root/'data.json';p.write_bytes(b'{"x":1,"x":2}')
            with self.assertRaisesRegex(ValueError,'duplicate'):reads.json(p)
            p.write_bytes(b'{}')
            with self.assertRaisesRegex(ValueError,'changed between reads'):reads.read(p)

if __name__=='__main__':unittest.main()
