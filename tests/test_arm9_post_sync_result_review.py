"""Real authored saved-attempt entries; no game data, build or native launch."""
from copy import deepcopy
import hashlib
import json
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import sys
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import run_native_post_sync as runner
import prepare_native_post_sync as preparation
import audit_native_post_sync as assessment

def write(path,value):
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_bytes(json.dumps(value).encode() if isinstance(value,dict) else value.encode())
    return hashlib.sha256(path.read_bytes()).hexdigest()

def complete_log():
    lines=[]
    for case in (0,1):
        lines.append('NATIVE_DELAY_CASE_PASS case=%d first=0 quantum=1 continued_steps=300'%case)
        for first in (0,1):
            for quantum in (1,2,4):
                lines.append('NATIVE_PROTOCOL_CASE_PASS case=%d first=%d quantum=%d steps=2040 events=408'%(case,first,quantum))
                lines.append('NATIVE_POST_SYNC_CASE_PASS case=%d first=%d quantum=%d steps=141 history=426 pending=1'%(case,first,quantum))
    return '\n'.join(lines+['NATIVE_POST_SYNC_PASS conditional_schedules=12'])+'\n'

def fixture(root):
    out=root/'experiment';source=root/'upstream';checkpoint=root/'checkpoint';bootstrap=root/'bootstrap';banks=out/'banks'
    args=SimpleNamespace(private_root=root,experiment=out,source=source,run=False)
    inputs={}
    for n in ('native_arm9_init.c','native_arm9_init_dispatch.c','probe_config.h','abi_globals.inc'):
        p=bootstrap/n;inputs[str(p)]=write(p,'/* authored placeholder; never compiled */\n')
    for n in ('native_sync_cases.c','bootstrap_namespace.h'):
        p=checkpoint/n;inputs[str(p)]=write(p,'/* authored placeholder */\n')
    header=source/'recompiler/armv4t/runtime_arm.h';headers={str(header):write(header,'extern unsigned g_cpu[2];\n')}
    pub={n:runner.digest(preparation.REPO/n) for n in preparation.PUBLIC};refs=preparation.SNAPSHOT['sources']
    proposal={'EXMEMCNT_crossing_authorized':False,'schedules':[]};protocol=[];setup=[]
    for c in (0,1):
        setup.append({'case':c,'first':0,'quantum':1,'retired':[[0,0]]*300})
        for f in (0,1):
            for q in (1,2,4):
                proposal['schedules'].append({'case':c,'first':f,'quantum':q,'retired':[[0,0]]*141,'endpoint':{'whole_history_events':426}})
                protocol.append({'case':c,'first':f,'quantum':q,'retired':[[0,0]]*2040,'events':[[0]]*8})
    ph=write(root/'proposal.json',proposal);inputs[str(root/'proposal.json')]=ph
    data={'public_sources':pub,'reference_sources':refs,'reference_provenance':{'schema':1,'roots':list(preparation.ROOTS)},
        'inputs':deepcopy(inputs),'bounds':{'additional':4096,'requests':1,'process_timeout_seconds':40},'checkpoint':str(checkpoint),
        'approved_proposal_sha256':ph,'post_sync_proposal':proposal,'protocol_reports':protocol,'setup_reports':setup,'prefix_counts':[400,400]}
    files={'expectations-private.json':write(out/'expectations-private.json',data)}
    for n in ('native_delay_cases.c','native_protocol_cases.c','native_post_sync_cases.c'):
        files[n]=write(out/n,'/* authored expected case placeholder */\n')
    files['bootstrap_namespace.h']=write(out/'bootstrap_namespace.h','/* authored placeholder */\n')
    specs=[{'name':'sample_cpu%d'%c,'cpu':c} for c in (0,1)];bankfiles={}
    for spec in specs:
        for suffix in ('.c','_dispatch.c','_identity.c','.bin','.toml'):
            name=spec['name']+suffix;bankfiles[name]=write(banks/name,'authored placeholder\n')
    plan={'banks':specs,'files':bankfiles,'expectations_sha256':files['expectations-private.json']}
    files['banks-plan-private.json']=write(out/'banks-plan-private.json',plan)
    m={'schema':1,'bootstrap':str(bootstrap),'banks':str(banks),'bank_specs':specs,'checkpoint':str(checkpoint),
        'legacy_cases':str(checkpoint/'native_sync_cases.c'),'public_sources':pub,'reference_sources':refs,
        'reference_provenance':data['reference_provenance'],'inputs':inputs,'upstream_headers':headers,'files':files,
        'bank_files':bankfiles,'bounds':data['bounds'],'approved_proposal_sha256':ph}
    path=out/'native-post-sync-experiment-private.json';mh=write(path,m)
    exe=out/'cmake-build/Release/native_post_sync_test.exe';eh=write(exe,'authored identity placeholder; never launched\n')
    inc=out/'cmake-build/authored-cpu-authored/abi_globals.inc';ih=write(inc,'unsigned g_cpu[2] = {0};\n')
    cache='IVALICE_PRIVATE_POST_SYNC_DIR:PATH='+out.as_posix()+'\n'
    cache+=''.join('IVALICE_PRIVATE_%s_DIR:PATH=\n'%n for n in ('SYNC','DELAY','PROTOCOL','LEAF','MEMORY','PAIR','INIT'))
    write(out/'cmake-build/CMakeCache.txt',cache)
    checked={str((preparation.REPO/n).resolve()):h for table in (pub,refs,runner.SNAPSHOT['sources']) for n,h in table.items()}
    checked.update({str(out/n):h for n,h in files.items()});checked.update({str(banks/n):h for n,h in bankfiles.items()})
    checked.update(inputs);checked.update(headers);checked.update({str(path):mh,str(exe):eh,str(inc):ih})
    log=out/'native-execution-private.log';lh=write(log,complete_log())
    seal={'checked':checked,'manifest_sha256':mh,'runner_snapshot':deepcopy(runner.SNAPSHOT),'outcome_schema':1}
    result=dict(deepcopy(seal),native_verified=True,exit_code=0,timed_out=False,inputs_unchanged=True,
        executable_sha256=eh,execution_log_sha256=lh)
    write(out/'execution-seal-private.json',seal);write(out/'execution-result-private.json',result)
    return args,seal,result

def historical_fixture(root):
    args,seal,result=fixture(root);out=args.experiment;preservation=root/'preservation'
    old_runner='# Authored historical runner; metadata only, never imported.\n'
    old_h=write(preservation/'public-sources'/assessment.ARCHIVED_RUNNER,old_runner)
    data=json.loads((out/'expectations-private.json').read_bytes());m=json.loads((out/'native-post-sync-experiment-private.json').read_bytes())
    data['public_sources'][assessment.ARCHIVED_RUNNER]=old_h;m['public_sources'][assessment.ARCHIVED_RUNNER]=old_h
    m['files']['expectations-private.json']=write(out/'expectations-private.json',data)
    plan=json.loads((out/'banks-plan-private.json').read_bytes());plan['expectations_sha256']=m['files']['expectations-private.json']
    m['files']['banks-plan-private.json']=write(out/'banks-plan-private.json',plan)
    mh=write(out/'native-post-sync-experiment-private.json',m)
    checked=deepcopy(seal['checked']);checked[str((preparation.REPO/assessment.ARCHIVED_RUNNER).resolve())]=old_h
    for name in ('expectations-private.json','banks-plan-private.json'):checked[str(out/name)]=m['files'][name]
    checked[str(out/'native-post-sync-experiment-private.json')]=mh
    seal.update(checked=checked,manifest_sha256=mh);seal.pop('outcome_schema')
    seal['runner_snapshot']['sources'][assessment.ARCHIVED_RUNNER]=old_h
    result.update(deepcopy(seal));result.pop('outcome_schema');result.pop('execution_log_sha256')
    write(out/'execution-seal-private.json',seal);write(out/'execution-result-private.json',result)
    prior=root/'prior-assessment.json';write(prior,{'checked':checked,'immutable_artifact_hashes':{
        'native-execution-private.log':runner.digest(out/'native-execution-private.log')}})
    def preserve():
        values={str(out/n):runner.digest(out/n) for n in ('execution-seal-private.json','execution-result-private.json','native-execution-private.log','native-post-sync-experiment-private.json')}
        values[str(prior)]=runner.digest(prior)
        write(preservation/'preservation-private.json',{'sources':{assessment.ARCHIVED_RUNNER:old_h},'original_artifact_hashes':values,'prior_assessment':str(prior)})
    preserve();args.preservation=preservation;args.out=root/'assessment'
    return args,seal,result,prior,preserve

class PostSyncResultReviewTests(unittest.TestCase):
    def run_entry(self,args):
        with patch.object(runner.subprocess,'run',side_effect=AssertionError('native launch prohibited')),patch('builtins.print'):
            runner.run(args)
    def test_real_saved_entry_accepts_complete_authored_graph(self):
        with TemporaryDirectory() as d:
            args,_,_=fixture(Path(d));before=(args.experiment/'execution-result-private.json').read_bytes()
            self.run_entry(args)
            self.assertEqual((args.experiment/'execution-result-private.json').read_bytes(),before)
    def test_real_saved_entry_rejects_each_failed_outcome_field(self):
        for name,value in (('exit_code',2),('timed_out',True),('inputs_unchanged',False)):
            with self.subTest(field=name),TemporaryDirectory() as d:
                args,_,result=fixture(Path(d));result[name]=value;write(args.experiment/'execution-result-private.json',result)
                with self.assertRaisesRegex(ValueError,'retained execution outcome'):self.run_entry(args)
    def test_real_saved_entry_rejects_missing_log(self):
        with TemporaryDirectory() as d:
            args,_,_=fixture(Path(d));(args.experiment/'native-execution-private.log').unlink()
            with self.assertRaises(FileNotFoundError):self.run_entry(args)
    def test_real_saved_entry_rejects_log_identity_and_frozen_payload_mismatch(self):
        for mutation in ('missing_identity','changed_bytes','inconsistent_payload'):
            with self.subTest(mutation=mutation),TemporaryDirectory() as d:
                args,_,result=fixture(Path(d))
                if mutation=='missing_identity':result.pop('execution_log_sha256')
                elif mutation=='changed_bytes':write(args.experiment/'native-execution-private.log','incomplete log\n')
                else:
                    changed=complete_log().replace('events=408','events=409').replace('history=426','history=427')
                    result['execution_log_sha256']=write(args.experiment/'native-execution-private.log',changed)
                write(args.experiment/'execution-result-private.json',result)
                with self.assertRaises(ValueError):self.run_entry(args)
    def test_real_saved_entry_rejects_log_replacement_and_scope_escape_before_read(self):
        for mutation in ('replacement','escape'):
            with self.subTest(mutation=mutation),TemporaryDirectory() as d:
                args,_,_=fixture(Path(d));log=args.experiment/'native-execution-private.log';changed=[]
                original=Path.read_bytes;resolve=Path.resolve
                def read(path,*a,**kw):
                    if path==log and mutation=='escape':raise AssertionError('unscoped log read')
                    value=original(path,*a,**kw)
                    if path==log and not changed:
                        log.write_bytes(value+b'replacement\n');changed.append(True)
                    return value
                def destination(path,*a,**kw):return preparation.REPO/'README.md' if mutation=='escape' and path==log else resolve(path,*a,**kw)
                with patch.object(Path,'read_bytes',autospec=True,side_effect=read),patch.object(Path,'resolve',autospec=True,side_effect=destination):
                    with self.assertRaisesRegex((ValueError,RuntimeError),'execution log changed|All private data paths'):self.run_entry(args)
    def test_real_read_only_assessment_accepts_exact_historical_runner_then_rejects_archive_corruption(self):
        with TemporaryDirectory() as d:
            args,_,_,_,_=historical_fixture(Path(d));before={n:(args.experiment/n).read_bytes() for n in ('execution-seal-private.json','execution-result-private.json','native-execution-private.log')}
            with patch.object(runner.subprocess,'run',side_effect=AssertionError('native launch prohibited')),patch('builtins.print'):
                assessment.audit(args)
            result=json.loads((args.out/'strengthened-outcome-private.json').read_bytes())
            self.assertTrue(result['strengthened_retained_outcome_verified']);self.assertFalse(result['historical_execution_time_log_hash_recorded'])
            self.assertEqual(set(result['exact_archived_public_sources']),{assessment.ARCHIVED_RUNNER})
            for name,raw in before.items():self.assertEqual((args.experiment/name).read_bytes(),raw)
            write(args.preservation/'public-sources'/assessment.ARCHIVED_RUNNER,'corrupted historical source\n');args.out=args.private_root/'second-assessment'
            with self.assertRaises(ValueError):assessment.audit(args)
            self.assertFalse(args.out.exists())
    def test_real_read_only_assessment_requires_original_executable_entry(self):
        with TemporaryDirectory() as d:
            args,seal,result,prior,preserve=historical_fixture(Path(d));exe=args.experiment/'cmake-build/Release/native_post_sync_test.exe'
            seal['checked'].pop(str(exe));result['checked'].pop(str(exe))
            write(args.experiment/'execution-seal-private.json',seal);write(args.experiment/'execution-result-private.json',result)
            p=json.loads(prior.read_bytes());p['checked']=deepcopy(seal['checked']);write(prior,p);preserve()
            with self.assertRaises(ValueError):assessment.audit(args)
            self.assertFalse(args.out.exists())
    def test_real_saved_entry_rejects_duplicate_missing_and_unexpected_keys(self):
        for stage in ('NATIVE_POST_SYNC_CASE_PASS','NATIVE_PROTOCOL_CASE_PASS','NATIVE_DELAY_CASE_PASS'):
            for mutation in ('duplicate','missing','unexpected'):
                with self.subTest(stage=stage,mutation=mutation),TemporaryDirectory() as d:
                    args,_,result=fixture(Path(d));lines=complete_log().splitlines();indices=[i for i,l in enumerate(lines) if l.startswith(stage)]
                    if mutation=='duplicate':lines[indices[-1]]=lines[indices[0]]
                    elif mutation=='missing':lines.pop(indices[-1])
                    else:lines[indices[-1]]=lines[indices[-1]].replace('case=1','case=7')
                    result['execution_log_sha256']=write(args.experiment/'native-execution-private.log','\n'.join(lines)+'\n')
                    write(args.experiment/'execution-result-private.json',result)
                    with self.assertRaisesRegex(ValueError,'duplicate execution schedule|missing or unexpected execution schedule'):self.run_entry(args)

if __name__=='__main__':unittest.main()
