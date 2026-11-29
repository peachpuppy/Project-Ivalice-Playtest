"""Verify sealed private inputs; optionally execute the bounded native milestone.

No ROM/BIOS access. Never links or invokes an interpreter/DS runner. A failed
experiment is retained privately and never reported as native verification.
"""
import argparse
import json
from pathlib import Path
import subprocess
import re
from arm9_memory_probe import private_paths
from native_probe_paths import native_init_executable
from probe_arm9_translation import digest,inside
from native_sync_verification import scoped_digest,dispatch_words

NAMES={'peer':'arm7-sync-entry-20261102-04/sync-entry-private.json',
    'order':'native-sync-order-20261102-02/sync-order-private.json',
    'provenance':'arm7-entry-provenance-20261102-03/entry-provenance-private.json',
    'prefix':'arm7-entry-prefix-20261102-01/loader-path-private.json',
    'arm7_meta':'ipc-arm7-analysis-20261102-01/startup-ipc-private.json',
    'arm7':'ipc-arm7-analysis-20261102-01/main-arm7-private.bin',
    'arm9':'ipc-arm9-native-20261102-02/main-image-private.bin',
    'accepted':'ipc-arm9-native-20261102-02/loader-reference-private.json',
    'wait':'startup-sync-analysis-20261102-03/sync-counterfactual-private.json'}

def run(args):
    out=args.experiment;repo=Path(__file__).resolve().parents[1];root=args.saved_root
    private_paths(args.private_root,[out,root]);p=out/'native-sync-experiment-private.json'
    manifest=json.loads(p.read_text());banks=Path(manifest['banks']);bootstrap=Path(manifest['bootstrap'])
    private_paths(args.private_root,[banks,bootstrap])
    checked={}
    def verify(path,sha,public=False):
        actual=scoped_digest(path,sha,repo,args.private_root,public)
        checked[str(path)]=actual
    for name,sha in manifest['public_sources'].items():verify(repo/name,sha,True)
    for name,sha in manifest['files'].items():
        target=out/name;private_paths(args.private_root,[target]);verify(target,sha)
    for name,sha in manifest['bank_files'].items():
        target=banks/name;private_paths(args.private_root,[target]);verify(target,sha)
    for name,sha in manifest['inputs'].items():verify(root/NAMES[name],sha)
    entry=json.loads((root/NAMES['peer']).read_text())
    for name,sha in entry['sources'].items():verify(repo/name,sha,True)
    ordering=json.loads((root/NAMES['order']).read_text());verify(repo/'tools/audit_native_sync_order.py',ordering['tool_sha256'],True)
    plan=json.loads((banks/'native-sync-plan-private.json').read_text())
    for bank in plan['banks']:
        name=bank['name'];config=(banks/(name+'.toml')).read_text()
        pcs={int(v) for v in re.findall(r'^addr=(\d+)$',config,re.M)}
        words={pc:w for pc,w in plan['words'][str(bank['cpu'])] if pc in pcs}
        if len(words)!=bank['instructions']:raise ValueError('bank scope differs')
        dispatch_words((banks/(name+'_dispatch.c')).read_text(),words)
    retained=root/'entry-native-evidence-review-20261102-04/ipc'
    for name in ('abi_globals.inc','init_cases.inc','ipc_expected.inc','loader_expected.inc','probe_config.h'):
        verify(bootstrap/name,digest(retained/name))
    old=json.loads((bootstrap/'loader-reference-private.json').read_text())
    reviewed=json.loads((retained/'loader-reference-private.json').read_text())
    for a,b in zip(old['cases'],reviewed['cases']):
        if len(a['events'])!=len(b['events']):raise ValueError('reviewed boundary count differs')
        for x,y in zip(a['events'],b['events']):
            if 'pending_returns' not in x:y.pop('pending_returns',None)
    if old!=reviewed:raise ValueError('review changed existing producer expectations')
    # The earlier review added pending-frame metadata at two boundaries only;
    # existing values and compiled expectation includes must remain identical.
    checked[str(retained/'loader-reference-private.json')]=digest(retained/'loader-reference-private.json')
    accepted=json.loads((bootstrap/'result.json').read_text())
    if not accepted['native_verified'] or accepted['interpreter_linked']:raise ValueError('accepted native producer identity invalid')
    verify(native_init_executable(bootstrap),accepted['executable_sha256'])
    for path in bootstrap.iterdir():
        if path.is_file() and path.suffix in ('.c','.h','.inc'):verify(path,digest(path))
    binaries=[out/'cmake-build/Release/native_sync_test.exe',out/'cmake-build/native_sync_test']
    found=[x for x in binaries if x.is_file()]
    if len(found)!=1:raise ValueError('one compiled native experiment required')
    exe=found[0];verify(exe,digest(exe))
    retained_result=out/'execution-result-private.json';execution_seal=out/'execution-seal-private.json';retained_bound=False
    if not retained_result.is_file() and (execution_seal.exists() or args.verification_report):
        raise ValueError('retained execution result missing; original seal must not be overwritten')
    if retained_result.exists():
        private_paths(args.private_root,[retained_result,execution_seal])
        if not execution_seal.is_file():raise ValueError('retained execution seal missing')
        old=json.loads(retained_result.read_text());original=json.loads(execution_seal.read_text())
        if not old.get('native_verified') or not isinstance(original.get('checked'),dict) or not original['checked'] or old.get('checked')!=original['checked']:
            raise ValueError('retained execution result/seal disagree')
        resolved=[Path(name).resolve() for name in original['checked']]
        if len(set(resolved))!=len(resolved):raise ValueError('ambiguous retained execution input identities')
        if old.get('experiment_manifest_sha256')!=digest(p) or original.get('experiment_manifest_sha256')!=digest(p):
            raise ValueError('retained execution manifest changed')
        original_binaries=[sha for name,sha in original['checked'].items() if Path(name).resolve()==exe.resolve()]
        if original_binaries!=[digest(exe)] or old.get('executable_sha256')!=digest(exe):
            raise ValueError('retained execution binary differs from successful run')
        for name,sha in original['checked'].items():
            verify(Path(name),sha,inside(Path(name).resolve(),repo))
        retained_bound=True
    seal={'runner_sha256':digest(Path(__file__)),'experiment_manifest_sha256':digest(p),'checked':checked,
          'original_execution':False,'interpreter_linked':False,'supplied_wram_mode':3,
          'actual_boot_state_proved':False,'ROM_accessed':False,'BIOS_accessed':False}
    if not args.run:
        if args.verification_report:
            report=args.verification_report;private_paths(args.private_root,[report])
            if report.exists():raise ValueError('fresh verification report required')
            report.parent.mkdir(parents=True,exist_ok=True)
            existing=out/'execution-result-private.json'
            review={'verification_only':True,'native_execution_repeated':False,'sealed_files':checked,
                'retained_execution_bound':retained_bound,
                'emitted_words_verified':sum(b['instructions'] for b in plan['banks']),
                'runner_sha256':digest(Path(__file__)),'verification_module_sha256':digest(Path(__file__).with_name('native_sync_verification.py')),
                'retained_execution_result_sha256':digest(existing) if existing.exists() else None}
            report.write_text(json.dumps(review,indent=2)+'\n')
        print(json.dumps({'sealed_inputs_verified':True,'original_execution':False,'checked_files':len(checked),
            'retained_execution_bound':retained_bound}));return
    result=out/'execution-result-private.json'
    if result.exists():raise ValueError('original experiment already attempted; retain evidence and use a fresh sealed experiment')
    seal['original_execution']=True
    (out/'execution-seal-private.json').write_text(json.dumps(seal,indent=2)+'\n')
    timed_out=False
    with (out/'native-execution-private.log').open('wb') as log:
        try:code=subprocess.run([str(exe)],cwd=out,stdout=log,stderr=subprocess.STDOUT,timeout=40).returncode
        except subprocess.TimeoutExpired:code=None;timed_out=True
    text=(out/'native-execution-private.log').read_text(errors='replace')
    stable=all(digest(Path(name))==sha for name,sha in checked.items())
    verified=code==0 and 'NATIVE_SYNC_PASS conditional_cases=4' in text and text.count('NATIVE_SYNC_CASE_PASS ')==4 and stable
    record=dict(seal,exit_code=code,timed_out=timed_out,native_verified=verified,inputs_unchanged=stable,
        executable_sha256=digest(exe),platform='Windows x86-64' if exe.suffix=='.exe' else 'local POSIX',
        game_booted=False,peer_responses_injected=False,BIOS_service_executed=False)
    result.write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({'native_verified':verified,'exit_code':code,'timed_out':timed_out,'inputs_unchanged':stable},indent=2))
    if not verified:raise SystemExit(1)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','saved-root','experiment'):p.add_argument('--'+n,type=Path,required=True)
    mode=p.add_mutually_exclusive_group()
    mode.add_argument('--run',action='store_true',help='Explicitly execute after all input/source checks')
    mode.add_argument('--verification-report',type=Path,help='Fresh private read-only audit report; never executes native code')
    run(p.parse_args())
