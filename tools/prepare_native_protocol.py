"""Fresh source-bound whole-protocol admission. No ROM input or native execution.

All original bytes, traces, cases and banks stay inside the explicit private root.
Historical source-identity qualifications are retained, never retroactively sealed.
"""
import argparse
from copy import deepcopy
from functools import partial
import json
import os
from pathlib import Path
import re
from types import SimpleNamespace
from reference_source_guard import capture,provenance
REPO=Path(__file__).resolve().parents[1]
ROOTS=('tools/prepare_native_protocol.py',)
IMPORT_SNAPSHOT=capture(REPO,ROOTS) # BEFORE local semantic imports.
from prepare_native_delay import NAMES,SourceBoundReference,prepare_banks,prepare_cases,private_item,private_json,private_digest,private_files,external_item
from native_delay_reference import run
from startup_protocol_reference import investigate
from prepare_startup_protocol_proposal import require_matrix
from arm9_memory_probe import private_paths
from copied_word_provenance import copied_word_sources
from probe_arm9_translation import digest,inside
from prepare_native_sync_cases import key,vector
from prepare_arm9_ipc import c_state
from ipc_reference import IpcReference

PUBLIC_NATIVE=('CMakeLists.txt','CMakePresets.json','tests/arm9_init_harness.c',
 'tests/native_sync_harness.c','tests/native_delay_harness.c','tests/native_protocol_harness.c',
 'runtime/ivalice_native_context.c','runtime/ivalice_native_context.h',
 'runtime/ivalice_native_arm_bridge.c','runtime/ivalice_native_arm_bridge.h',
 'runtime/ivalice_native_schedule.c','runtime/ivalice_native_schedule.h',
 'runtime/ivalice_native_journal.c','runtime/ivalice_native_journal.h',
 'runtime/ivalice_native_handoff.h','runtime/ivalice_native_sync_case.h',
 'runtime/ivalice_native_delay_case.h','runtime/ivalice_native_protocol_case.h',
 'runtime/ivalice_ipc.c','runtime/ivalice_ipc.h','tools/prepare_authored_cpu_banks.py',
 'tools/run_native_protocol.py')

def stable(snapshot=IMPORT_SNAPSHOT):
    if snapshot.get('roots')!=list(ROOTS) or snapshot.get('schema')!=1 or capture(REPO,ROOTS)!=snapshot:
        raise ValueError('fresh protocol reference source identity changed')
    return snapshot

def verify_protocol_record(repo,record,private_root=None):
    if Path(repo).resolve()!=REPO or record.get('reference_provenance')!={'schema':1,'roots':list(ROOTS)}:
        raise ValueError('fresh protocol reference provenance required')
    stable(dict(record['reference_provenance'],sources=record.get('reference_sources')))
    check_inputs(record['inputs'],private_root)

def check_inputs(inputs,private_root):
    if private_root is None:raise ValueError('explicit private root required before evidence reads')
    private_paths(Path(private_root),[Path(p) for p in inputs])
    if any(private_digest(private_root,p)!=h for p,h in inputs.items()):raise ValueError('frozen input changed')

def public_item(name):
    path=REPO/name
    if not inside(path.resolve(),REPO):raise ValueError('public source escapes repository')
    return path

def projection(p):
    return {'registers':{r:p['registers'][r] for r in p['known_registers']},
        'known':sorted(p['known_registers']),'flags_known':p['flags_known'],
        'flags':p['flags']&(255|p['flags_known']),'pending':p['pending'],'pc':p['pc']}

def validate_reports(reports,prefix_counts,max_duration,delay_budget):
    require_matrix(reports)
    for r in reports:
        if r['output_count']!=[7,7] or len(r['requests'])!=8:raise ValueError('protocol communication scope changed')
        if max(len(r['retired']),r['time'])>4096:raise ValueError('approved continuation bound insufficient')
        if prefix_counts[r['case']]+len(r['events'])>410:raise ValueError('approved cumulative history bound insufficient')
        if any(not 0<q['input']<=max_duration for q in r['requests']) or sum(q['input'] for q in r['requests'])!=delay_budget:
            raise ValueError('approved per-call/aggregate delay differs')
        if r['ipc']['event_limit']!=512 or r['ipc']['events']>512:raise ValueError('approved IPC capacity differs')
        if any(p['flags']&63!=31 for p in r['cpu']):raise ValueError('stop mode outside supported ARM System contract')

def seals(report):
    result={tuple(p) for p in report['retired']}
    for e in report['events']:
        kind,c,pc,a,b,_=e
        if kind==0:result.update(((c,a&~1),(c,b&~1)))
        elif kind in (1,2):result.add((c,a&~1))
        elif kind==3:result.add((c,pc+2))
    return sorted(result)

def compare_proposal(r,p):
    pairs={'cpu':'stop_known_projection','root_frames':'root_frames','requests':'requests',
        'events':'expected_events','retired':'expected_retirements','ipc':'expected_ipc',
        'time':'expected_time','memory_ops':'expected_memory_ops'}
    for k,other in pairs.items():
        if r[k]!=p[other]:raise ValueError('fresh reference differs from approved proposal: '+k)
    old=[x for x in r['checkpoints'] if x['why'] not in ('request','wrapper-return')]
    if old!=p['expected_checkpoints']:raise ValueError('approved checkpoint changed')
    mem=[e for e in r['trace'] if e['kind'] in ('read','write','opaque_stack_write','opaque_stack_restore')]
    if mem!=p['expected_memory_events']:raise ValueError('approved memory effects changed')

def expectations(args):
    stable();out=args.out;root=args.saved_root
    private_paths(args.private_root,[out,root,args.checkpoint,args.proposal])
    if out.exists():raise ValueError('fresh private experiment directory required')
    proposal=private_json(args.private_root,args.proposal);old_dir=root/'native-delay-20261102-01'
    old=private_json(args.private_root,old_dir/'expectations-private.json')
    paths={k:root/v for k,v in NAMES.items()}
    inputs={str(p):private_digest(args.private_root,p) for p in paths.values()}
    inputs.update(proposal['inputs']);inputs[str(args.proposal)]=private_digest(args.private_root,args.proposal)
    # Bind immutable accepted private artifacts, not current sources as historical proof.
    for directory in (old_dir,args.checkpoint):
        seal_path=directory/'execution-seal-private.json';result_path=directory/'execution-result-private.json'
        seal=private_json(args.private_root,seal_path);result=private_json(args.private_root,result_path)
        if not result['native_verified'] or result['checked']!=seal['checked']:raise ValueError('accepted result/seal mismatch')
        for p,h in seal['checked'].items():
            declared=Path(os.path.abspath(p))
            if inside(declared,REPO):public_item(declared.relative_to(REPO))
            else:private_item(args.private_root,declared);inputs[p]=h
        inputs[str(seal_path)]=private_digest(args.private_root,seal_path);inputs[str(result_path)]=private_digest(args.private_root,result_path)
    for p in inputs:private_paths(args.private_root,[Path(p)])
    # Keep the reviewed runtime contract byte-identical. Integration/build is explicitly new.
    for n,h in proposal['native_readiness_sources'].items():
        if n.startswith('runtime/') and digest(public_item(n))!=h:raise ValueError('reviewed runtime changed')
    public={n:digest(public_item(n)) for n in PUBLIC_NATIVE};check_inputs(inputs,args.private_root)
    load=lambda k:private_json(args.private_root,paths[k])
    meta=load('meta');prov=load('prov');arm7=private_item(args.private_root,paths['arm7']).read_bytes();arm9=private_item(args.private_root,paths['arm9']).read_bytes()
    if private_digest(args.private_root,paths['arm7'])!=meta['image_sha256'] or private_digest(args.private_root,paths['arm7'])!=prov['source_image_sha256']:raise ValueError('ARM7 source identity changed')
    mapping,_=copied_word_sources(prov['second_audit'],arm7,meta['image_base'])
    refargs=SimpleNamespace(checkpoint=args.checkpoint,copy_mapping=mapping,decode_cache={},protocol_private_root=args.private_root)
    peer=load('peer');order=load('order');accepted=load('accepted');bankfacts=load('bankfacts')
    setup=[];reports=[];combined=[];prefix=[];stops=set()
    legacy=args.checkpoint/'native_sync_cases.c'
    baselines={int(c):body.count('{') for c,body in re.findall(r'static const IvnEvent events_(\d+)_0\[\]=\{(.*?)\};',private_item(args.private_root,legacy).read_text(),re.S)}
    if set(baselines)!={0,1}:raise ValueError('retained prefix history missing')
    for case in range(2):
        host=next(r for r in order['reports'] if r['case']==case and r['order']=='baseline-before-peer')
        for first in (0,1):
            for quantum in (1,2,4):
                engine=SourceBoundReference(refargs,case,peer['reports'][case],host,accepted['cases'][case],prov,meta,arm7,arm9,bankfacts)
                s=run(engine,first,quantum,old['site'],old['limit']);s['case']=case;s['trace']=deepcopy(engine.trace)
                s['patches']=[{'offset':e['physical_address']-0x10000000,'width':e['width'],'value':e.get('value',0),
                    'state':2 if e['kind']=='opaque_stack_write' else 1} for e in engine.trace if e['kind'] in ('write','opaque_stack_write')]
                previous=next(r for r in old['reports'] if (r['case'],r['first'],r['quantum'])==(case,first,quantum))
                if s!=previous:raise ValueError('fresh one-delay reference differs from accepted comparison')
                setup.append(s);del engine
        canonical=next(s for s in setup if s['case']==case and s['first']==0 and s['quantum']==1)
        prefix.append(baselines[case]+len(canonical['events']))
        for first in (0,1):
            for quantum in (1,2,4):
                p=next(p for p in proposal['schedules'] if (p['case'],p['first'],p['quantum'])==(case,first,quantum))
                if [projection(x) for x in canonical['cpu']]!=[projection(x) for x in p['start_known_projection']]:raise ValueError('canonical checked handoff differs by schedule')
                engine=SourceBoundReference(refargs,case,peer['reports'][case],host,accepted['cases'][case],prov,meta,arm7,arm9,bankfacts)
                engine.cpu=deepcopy(canonical['cpu']);engine.model=IpcReference(dict(canonical['ipc'],event_limit=512));engine.trace=[]
                for v in engine.cpu:v['steps']=0;v['stopped']=None
                for patch in canonical['patches']:
                    for j in range(patch['width']):
                        a=0x10000000+patch['offset']+j;engine.mask[a-0x10000000]=patch['state']
                        if patch['state']==1:engine.memory[a]=(patch['value']>>(8*j))&255
                        else:engine.memory.pop(a,None)
                for c,pc in canonical['retired']:
                    n=2 if c==1 and pc in (old['site'],old['site']+2) else 4
                    engine.sealed.update(0x10000000+key(c,pc+j) for j in range(n))
                r=investigate(engine,first,quantum,old['site'],4096,512,8);r['case']=case;r['trace']=deepcopy(engine.trace)
                compare_proposal(r,p)
                r['patches']=[{'offset':e['physical_address']-0x10000000,'width':e['width'],'value':e.get('value',0),
                    'state':2 if e['kind']=='opaque_stack_write' else 1} for e in engine.trace if e['kind'] in ('write','opaque_stack_write')]
                for c in (0,1):engine.word(c,r['cpu'][c]['pc'],4);stops.add((c,r['cpu'][c]['pc'],0))
                reports.append(r);combined.append(dict(r,trace=canonical['trace']+r['trace']));del engine
    bounds=proposal['bounds'];budget=bounds['per_schedule_additional_delay_budget']
    if (bounds['additional_turns_time_per_cpu_steps'],bounds['additional_requests'],bounds['world_event_batch'],bounds['whole_history_journal_capacity'],
        bounds['ipc_lifetime_event_limit'],bounds['process_timeout_seconds'])!=(4096,8,256,512,512,40):raise ValueError('approved limits changed')
    validate_reports(reports,prefix,old['duration'],budget)
    if any(seals(r)!=seals(reports[0]) for r in reports):raise ValueError('per-schedule code seals differ; explicit per-case support required')
    stable();check_inputs(inputs,args.private_root)
    if public!={n:digest(public_item(n)) for n in PUBLIC_NATIVE}:raise ValueError('native integration changed during evaluation')
    out.mkdir(parents=True)
    data={'inputs':inputs,'reference_sources':IMPORT_SNAPSHOT['sources'],'reference_provenance':provenance(IMPORT_SNAPSHOT),
        'public_sources':public,'reports':combined,'setup_reports':setup,'protocol_reports':reports,'prefix_counts':prefix,
        'stop_targets':sorted(stops),'site':old['site'],'site_sha256':old['site_sha256'],'duration':old['duration'],'limit':old['limit'],
        'protocol_delay_budget':budget,'bounds':bounds,'original_execution':False,'historical_oracle_identity_proved':False,
        'checkpoint':str(args.checkpoint),'saved_root':str(root),'proposal_sha256':private_digest(args.private_root,args.proposal)}
    private_item(args.private_root,out/'expectations-private.json').write_text(json.dumps(data,indent=2)+'\n')
    print(json.dumps({'fresh_expectations':True,'schedules':12,'complete_source_inventory':len(IMPORT_SNAPSHOT['sources']),'original_execution':False}))

def cpu(p,memory=0,reset=False):
    pending=p['pending'];known=sum(1<<r for r in p['known_registers'])
    return '{'+','.join([vector(p['registers']),str(known)+'u',str(p['flags'])+'u',str(p['flags_known'])+'u',str(len(pending))+'u',
        '{'+','.join(vector(f) for f in pending)+'}' if pending else '{{0}}',str(0 if reset else p['steps'])+'u',str(memory)+'u'])+'}'

def cases(args):
    verifier=partial(verify_protocol_record,private_root=args.private_root)
    prepare_cases(args,reference_verifier=verifier)
    out=args.out;data=private_json(args.private_root,out/'expectations-private.json');verifier(REPO,data)
    source=['#include "ivalice_native_protocol_case.h"'];rows=[]
    for i,r in enumerate(data['protocol_reports']):
        checkpoints=[]
        for x in r['checkpoints']:
            kind={'request':0,'modeled-PC-API-completion':1,'wrapper-return':2,'original-conditional-output':3,
                'protocol-caller-return':4+x.get('cpu_id',0)}[x['why']]
            checkpoints.append('{%du,%du,{%s,%s}}'%(kind,x['time'],cpu(x['cpu'][0]),cpu(x['cpu'][1])))
        source+=['static const IvnEvent protocol_events_%d[]={%s};'%(i,','.join(vector(x) for x in r['events'])),
            'static const IvnDelayRetirement protocol_retired_%d[]={%s};'%(i,','.join(vector(x) for x in r['retired'])),
            'static const IvnDelayPatch protocol_patches_%d[]={%s};'%(i,','.join(vector([x['offset'],x['width'],x['value'],x['state']]) for x in r['patches']) or '{0}'),
            'static const IvnDelayCheckpoint protocol_checkpoints_%d[]={%s};'%(i,','.join(checkpoints))]
        rows.append('{%du,%du,%du,%du,{%s,%s},%s,protocol_events_%d,%du,protocol_retired_%d,%du,protocol_patches_%d,%du,protocol_checkpoints_%d,%du}'%
            (r['case'],r['first'],r['quantum'],r['time'],cpu(r['cpu'][0],r['memory_ops'][0]),cpu(r['cpu'][1],r['memory_ops'][1]),c_state(r['ipc']),
            i,len(r['events']),i,len(r['retired']),i,len(r['patches']),i,len(checkpoints)))
    starts=[]
    for case in (0,1):
        r=next(s for s in data['setup_reports'] if s['case']==case and s['first']==0 and s['quantum']==1)
        starts.append('{'+','.join(cpu(p,reset=True) for p in r['cpu'])+'}')
    source+=['const IvnDelaySchedule ivn_protocol_schedules[]={'+','.join(rows)+'};','const unsigned ivn_protocol_schedule_count=12;',
        'const IvnDelayCpu ivn_protocol_starts[2][2]={'+','.join(starts)+'};',
        'const unsigned ivn_protocol_prefix_events[2]='+vector(data['prefix_counts'])+';',
        'const uint64_t ivn_protocol_delay_budget=%du;'%data['protocol_delay_budget'],
        'const IvnDelayRetirement ivn_protocol_seals[]={'+','.join(vector(x) for x in seals(data['protocol_reports'][0]))+'};',
        'const unsigned ivn_protocol_seal_count=%du;'%len(seals(data['protocol_reports'][0]))]
    private_item(args.private_root,out/'native_protocol_cases.c').write_text('\n'.join(source)+'\n')
    old=private_json(args.private_root,out/'native-delay-experiment-private.json')
    # Seal all bootstrap inputs and external ABI headers actually compiled.
    inputs=dict(data['inputs']);bootstrap=Path(old['bootstrap'])
    for p in private_files(args.private_root,bootstrap):
        if p.suffix in ('.c','.h','.inc','.json','.bin'):inputs[str(p)]=private_digest(args.private_root,p)
    upstream={}
    for directory in (args.source/'recompiler/armv4t',args.source/'external/arm-recomp-core/common'):
        for p in external_item(args.source,directory).iterdir():
            external_item(args.source,p)
            if p.is_file() and p.suffix in ('.h','.inc'):upstream[str(p)]=digest(p)
    manifest=dict(old,public_sources=data['public_sources'],inputs=inputs,upstream_headers=upstream,
        bounds=data['bounds'],historical_oracle_identity_proved=False,conditional_scope='both exact protocol caller returns',
        files={p.name:private_digest(args.private_root,p) for p in private_files(args.private_root,out)})
    verifier(REPO,data)
    if data['public_sources']!={n:digest(public_item(n)) for n in PUBLIC_NATIVE}:raise ValueError('frozen native integration changed')
    private_item(args.private_root,out/'native-protocol-experiment-private.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print(json.dumps({'fresh_cases_frozen':True,'schedules':12,'original_execution':False}))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','saved-root','checkpoint','out','source','proposal'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--stage',choices=['expectations','banks','cases'],required=True)
    args=p.parse_args()
    if args.stage=='banks':prepare_banks(args,reference_verifier=partial(verify_protocol_record,private_root=args.private_root))
    else:{'expectations':expectations,'cases':cases}[args.stage](args)
