"""Read-only saved main-image protocol investigation. Private analysis output only.

No ROM, original generation/build/native execution or BIOS/firmware access.
"""
import argparse
from copy import deepcopy
import json
from pathlib import Path
from types import SimpleNamespace
from reference_source_guard import capture,verify_record
REPO=Path(__file__).resolve().parents[1]
ROOTS=('tools/inspect_remaining_startup.py',)
IMPORT_SNAPSHOT=capture(REPO,ROOTS)
from prepare_native_delay import NAMES,SourceBoundReference
from startup_protocol_reference import investigate
from arm9_memory_probe import private_paths
from copied_word_provenance import copied_word_sources
from probe_arm9_translation import digest
from prepare_native_sync_cases import key
from ipc_reference import IpcReference

def stable(snapshot):
    if capture(REPO,ROOTS)!=snapshot:raise ValueError('remaining-startup reference source changed')

def inspect(args):
    stable(IMPORT_SNAPSHOT);root=args.saved_root;out=args.out
    paths={k:root/v for k,v in NAMES.items()}
    paths.update(delay_expectations=root/'native-delay-20261102-01/expectations-private.json',
        delay_seal=root/'native-delay-20261102-01/execution-seal-private.json',
        delay_result=root/'native-delay-20261102-01/execution-result-private.json',
        current_reference=root/'native-delay-reference-recheck-20261102-02/expectations-private.json')
    private_paths(args.private_root,list(paths.values())+[out,args.checkpoint])
    if out.exists():raise ValueError('fresh private analysis output required')
    hashes={str(p):digest(p) for p in paths.values()};load=lambda k:json.loads(paths[k].read_text())
    seal=load('delay_seal');result=load('delay_result');accepted_delay=load('delay_expectations');current=load('current_reference')
    if not result['native_verified'] or result['checked']!=seal['checked']:raise ValueError('accepted native result/seal differs')
    if seal['checked'].get(str(paths['delay_expectations']))!=hashes[str(paths['delay_expectations'])]:raise ValueError('native checked expectations changed')
    executable=root/'native-delay-20261102-01/cmake-build/Release/native_delay_test.exe';private_paths(args.private_root,[executable])
    if digest(executable)!=result['executable_sha256']:raise ValueError('accepted native executable changed')
    hashes[str(executable)]=digest(executable);verify_record(REPO,current)
    if current['reports']!=accepted_delay['reports']:raise ValueError('current source-bound oracle differs from native checked state')
    meta=load('meta');prov=load('prov');arm7=paths['arm7'].read_bytes();arm9=paths['arm9'].read_bytes()
    if digest(paths['arm7'])!=meta['image_sha256'] or digest(paths['arm7'])!=prov['source_image_sha256']:raise ValueError('main ARM7 provenance changed')
    mapping,_=copied_word_sources(prov['second_audit'],arm7,meta['image_base'])
    refargs=SimpleNamespace(checkpoint=args.checkpoint,copy_mapping=mapping,decode_cache={})
    peer=load('peer');order=load('order');accepted=load('accepted');bankfacts=load('bankfacts');reports=[]
    for case in range(2):
        host=next(r for r in order['reports'] if r['case']==case and r['order']=='baseline-before-peer')
        for first in (0,1):
            for quantum in (1,2,4):
                start=next(r for r in accepted_delay['reports'] if r['case']==case and r['first']==first and r['quantum']==quantum)
                engine=SourceBoundReference(refargs,case,peer['reports'][case],host,accepted['cases'][case],prov,meta,arm7,arm9,bankfacts)
                # Known projection compared by the actual native experiment.
                # Unknown backing bits stay unavailable, not asserted as a dump.
                engine.cpu=deepcopy(start['cpu'])
                device=deepcopy(start['ipc']);old_event_limit=device['event_limit']
                if args.event_limit<device['events']:raise ValueError('analysis IPC budget below retained counter')
                device['event_limit']=args.event_limit # Diagnostic cap, not a guest register/reset.
                engine.model=IpcReference(device);engine.trace=[]
                for p in engine.cpu:p['steps']=0;p['stopped']=None
                for patch in start['patches']:
                    for j in range(patch['width']):
                        a=0x10000000+patch['offset']+j;engine.mask[a-0x10000000]=patch['state']
                        if patch['state']==1:engine.memory[a]=(patch['value']>>(8*j))&255
                        else:engine.memory.pop(a,None)
                for c,pc in start['retired']:
                    n=2 if c==1 and pc in (accepted_delay['site'],accepted_delay['site']+2) else 4
                    engine.sealed.update(0x10000000+key(c,pc+j) for j in range(n))
                r=investigate(engine,first,quantum,accepted_delay['site'],args.step_limit,args.event_limit,args.request_limit)
                r['case']=case;r['trace']=deepcopy(engine.trace)
                r['diagnostic_budget_change']={'old_ipc_limit':old_event_limit,'new_ipc_limit':args.event_limit,
                    'retained_ipc_events':start['ipc']['events'],'hardware_values_preserved':True}
                reports.append(r);del engine
    stable(IMPORT_SNAPSHOT)
    if any(digest(Path(p))!=sha for p,sha in hashes.items()):raise ValueError('saved analysis input changed')
    out.mkdir(parents=True)
    record={'reference_snapshot':IMPORT_SNAPSHOT,'inputs':hashes,'reports':reports,'original_execution':False,
        'original_generation_build':False,'starting_projection_native_checked':True,'historical_oracle_identity_proved':False,
        'bounds':{'steps':args.step_limit,'events':args.event_limit,'requests':args.request_limit}}
    (out/'remaining-startup-private.json').write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({'offline_only':True,'reports':len(reports),'complete':sum(r['complete'] for r in reports),
        'blocked':sum(not r['complete'] for r in reports),'source_files':len(IMPORT_SNAPSHOT['sources'])}))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','saved-root','checkpoint','out'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--step-limit',type=int,default=65536);p.add_argument('--event-limit',type=int,default=8192);p.add_argument('--request-limit',type=int,default=64)
    inspect(p.parse_args())
