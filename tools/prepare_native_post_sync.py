"""Admit approved private post-sync cases; separate expectations/banks/cases stages.

No ROM reads or native execution. Original mappings/source/cases remain private.
"""
import argparse
from copy import deepcopy
from functools import partial
import hashlib
import json
from pathlib import Path
from reference_source_guard import capture
REPO=Path(__file__).resolve().parents[1]
ROOTS=('tools/prepare_native_post_sync.py',)
SNAPSHOT=capture(REPO,ROOTS) # BEFORE local semantic imports or private reads.
from prepare_post_sync_proposal import captured_private,bound_read,input_identity,ROOTS as PROPOSAL_ROOTS
from inspect_post_sync import SUPPORT_NAMES
from prepare_native_protocol import PUBLIC_NATIVE,cpu,seals,public_item
from prepare_native_delay import prepare_banks,prepare_cases,private_item,private_digest,external_item,private_files
from prepare_native_sync_cases import vector,memory_count
from prepare_arm9_ipc import c_state
from probe_arm9_translation import digest,inside
from run_native_protocol import absolute

PUBLIC=PUBLIC_NATIVE+('runtime/ivalice_native_segment.c','runtime/ivalice_native_segment.h',
    'runtime/ivalice_native_post_sync_case.h','tests/native_post_sync_harness.c',
    'tests/native_port_delay_test.c','tools/prepare_native_post_sync.py','tools/run_native_post_sync.py')
INTEGRATION_CHANGES={'CMakeLists.txt','tests/native_sync_harness.c','tests/native_protocol_harness.c','tests/native_port_delay_test.c'}

def stable():
    if capture(REPO,ROOTS)!=SNAPSHOT:raise ValueError('post-sync admission source/import closure changed')

def verify_record(repo,data,private_root):
    if Path(repo).resolve()!=REPO or data['reference_provenance']!={'schema':1,'roots':list(ROOTS)} or data['reference_sources']!=SNAPSHOT['sources']:
        raise ValueError('fresh post-sync source inventory required')
    stable()
    if set(data['public_sources'])!=set(PUBLIC) or any(digest(public_item(n))!=h for n,h in data['public_sources'].items()):
        raise ValueError('post-sync native integration changed')
    for name,h in data['inputs'].items():
        if private_digest(private_root,name)!=h:raise ValueError('post-sync bound private input changed')

def read_json(scope,path):
    blob,h=captured_private(scope,path);return json.loads(blob),h

def freeze_input(scope,out,path,h,archive,headers):
    """Keep historical identities private; never execute the archived sources."""
    path=absolute(path)
    if inside(path,REPO):
        name=path.relative_to(REPO).as_posix();selected=public_item(name)
        if digest(selected)!=h:
            if name not in INTEGRATION_CHANGES:raise ValueError('unapproved historical source difference')
            selected=private_item(scope,archive/name)
        blob=selected.read_bytes()
        if hashlib.sha256(blob).hexdigest()!=h:raise ValueError('exact approved source identity unavailable')
        destination=out/'historical-public-inputs'/name
    elif path in headers:
        selected=external_item(headers[path],path);blob=selected.read_bytes()
        if hashlib.sha256(blob).hexdigest()!=h:raise ValueError('approved external header identity differs')
        destination=out/'historical-external-inputs'/path.relative_to(headers[path])
    else:
        if private_digest(scope,path)!=h:raise ValueError('approved private evidence changed')
        return str(path),h
    private_item(scope,destination);destination.parent.mkdir(parents=True,exist_ok=True)
    if destination.exists() and private_digest(scope,destination)!=h:raise ValueError('historical archive collision')
    if not destination.exists():destination.write_bytes(blob)
    return str(absolute(destination)),h

def expectations(args):
    stable();scope=args.private_root;out=private_item(scope,args.out)
    if out.exists():raise ValueError('fresh private experiment required')
    p,ph=read_json(scope,args.proposal)
    if p['status']!='PREPARE_ONLY_REQUIRES_REVIEW_AND_OWNER_APPROVAL' or p['original_generation_build_execution'] or p['new_original_bank_identities'] is not None:
        raise ValueError('approved preparation proposal required')
    if p['reference_snapshot']!=capture(REPO,PROPOSAL_ROOTS) or set(p['authored_support_sources'])!=set(SUPPORT_NAMES):
        raise ValueError('complete approved reference/support inventories required')
    # Exact approved semantic sources are unchanged. New C integration is separate.
    for name,h in p['reference_snapshot']['sources'].items():
        if digest(public_item(name))!=h:raise ValueError('approved reference implementation changed')
    reports=p['schedules']
    if len(reports)!=12 or {(s['case'],s['first'],s['quantum']) for s in reports}!={(c,f,q) for c in (0,1) for f in (0,1) for q in (1,2,4)}:
        raise ValueError('complete unique approved matrix required')
    old_path=args.saved_root/'native-protocol-20261102-01/expectations-private.json'
    old=bound_read(scope,old_path,p['inputs'])
    if absolute(args.checkpoint)!=absolute(old['checkpoint']):raise ValueError('actual setup checkpoint differs from accepted experiment')
    analysis_path=args.saved_root/'post-sync-proposed-cap-20261102-02/post-sync-private.json'
    analysis=bound_read(scope,analysis_path,p['inputs'])
    if p['analysis_reference_snapshot']!=analysis['reference_snapshot']:raise ValueError('approved analysis mismatch')
    public={n:digest(public_item(n)) for n in PUBLIC}
    inputs={};out.mkdir(parents=True)
    headers={absolute(n):args.source.resolve() for n in analysis['external_header_inputs']}
    historical=dict(p['inputs']);historical[str(absolute(args.proposal))]=ph
    for name,h in p['authored_support_sources'].items():historical[str(public_item(name))]=h
    for name,h in historical.items():
        selected,value=freeze_input(scope,out,name,h,args.readiness_archive,headers);inputs[selected]=value
    combined=[]
    for row in reports:
        matching=next(r for r in analysis['reports'] if (r['case'],r['first'],r['quantum'])==(row['case'],row['first'],row['quantum']))
        post=matching['producer_ordered_continuation']
        if row['retired']!=post['retired'] or row['endpoint']['events']!=[e[:5]+[e[5]+row['start_accounting']['now']] for e in post['events']]:
            raise ValueError('approved path/event mismatch')
        if len(row['retired'])!=141 or post['prefix_steps']!=45 or row['limits']!={'additional_steps_per_cpu':4096,'additional_turns':4096,'additional_logical_ticks':4096,'additional_requests':1,'additional_delay_budget':p['profile']['proposed_per_call_max_ticks'],'world_batch':256,'journal_lifetime':512,'ipc_lifetime':512,'process_timeout_seconds':40}:
            raise ValueError('approved finite limits changed')
        prior=next(r for r in old['reports'] if (r['case'],r['first'],r['quantum'])==(row['case'],row['first'],row['quantum']))
        merged=deepcopy(prior);merged['trace']+=post['prefix_trace']+post['tail']['trace'];merged['cpu']=deepcopy(row['endpoint']['cpu']);combined.append(merged)
    data=dict(old,inputs=inputs,reference_sources=SNAPSHOT['sources'],reference_provenance={'schema':1,'roots':list(ROOTS)},
        public_sources=public,reports=combined,post_sync_proposal=p,post_sync_analysis=analysis,
        bounds={'additional':4096,'requests':1,'process_timeout_seconds':40},
        approved_proposal_sha256=ph,stop_targets=[[0,reports[0]['stop_instruction']['pc'],0]],
        original_execution=False,conditional_scope='approved producer-first prefix then global pre-EXMEMCNT stop; pending PC API')
    # Input stability after reads includes the original, still untouched reports.
    for name,h in historical.items():
        path=absolute(name)
        if inside(path,REPO):
            n=path.relative_to(REPO).as_posix();path=public_item(n) if digest(public_item(n))==h else private_item(scope,args.readiness_archive/n)
            if digest(path)!=h:raise ValueError('historical public identity changed')
        elif path in headers:
            if digest(external_item(args.source,path))!=h:raise ValueError('external identity changed')
        elif private_digest(scope,path)!=h:raise ValueError('historical private identity changed')
    verify_record(REPO,data,scope)
    private_item(scope,out/'expectations-private.json').write_text(json.dumps(data,indent=2)+'\n')
    print(json.dumps({'expectations_frozen':True,'schedules':12,'source_inventory':len(SNAPSHOT['sources']),'original_execution':False}))

def patches(trace):
    return [{'offset':e['physical_address']-0x10000000,'width':e['width'],'value':e.get('value',0),'state':2 if e['kind']=='opaque_stack_write' else 1}
        for e in trace if e['kind'] in ('write','opaque_stack_write')]

def emit_post_cases(data):
    source=['#include "ivalice_native_post_sync_case.h"'];rows=[]
    for i,row in enumerate(data['post_sync_proposal']['schedules']):
        analysis=next(r for r in data['post_sync_analysis']['reports'] if (r['case'],r['first'],r['quantum'])==(row['case'],row['first'],row['quantum']))
        post=analysis['producer_ordered_continuation'];trace=post['prefix_trace']+post['tail']['trace'];prefix=post['prefix_trace'];start=row['start_accounting'];end=row['endpoint'];pending=end['pending']
        events=[e[:5]+[e[5]-start['now']] for e in end['events']]
        full_seals=seals(dict(retired=row['retired'],events=events));prefix_seals=seals(dict(retired=row['producer_retired'],events=post['events'][:len(post['events'])-len(post['tail']['events'])]))
        for label,ctype,values in (('events','IvnEvent',events),('retired','IvnDelayRetirement',row['retired']),
                ('patches','IvnDelayPatch',[[x['offset'],x['width'],x['value'],x['state']] for x in patches(trace)]),
                ('producer_patches','IvnDelayPatch',[[x['offset'],x['width'],x['value'],x['state']] for x in patches(prefix)]),
                ('seals','IvnDelayRetirement',full_seals),('producer_seals','IvnDelayRetirement',prefix_seals)):
            source.append('static const %s post_%s_%d[]={%s};'%(ctype,label,i,','.join(vector(v) for v in values) or '{0}'))
        run='{%du,%du,%du,%du,{%s,%s},%s,post_events_%d,%du,post_retired_%d,%du,post_patches_%d,%du,NULL,0}'%(
            row['case'],row['first'],row['quantum'],row['additional_time'],cpu(end['cpu'][0],row['additional_memory_ops'][0]),cpu(end['cpu'][1],row['additional_memory_ops'][1]),c_state(row['ipc']),i,len(events),i,len(row['retired']),i,len(patches(trace)))
        consumer=row['consumer_reads'][0];effect=next(e for e in trace if e['kind']=='register_effect' and e['cpu']==1 and e['pc']==consumer['pc'])
        dest=[r for r in range(15) if effect['writes']&(1<<r)]
        if len(dest)!=1 or effect['result'].get(str(dest[0]),effect['result'].get(dest[0]))!=row['producer_target'].get('value',consumer['value']):
            raise ValueError('consumer load destination not independently established')
        def cpus(states,reset=False):return '{'+','.join(cpu(p,memory_count([e for e in prefix if e.get('cpu')==c]) if not reset else 0,reset=reset) for c,p in enumerate(states))+'}'
        pend='{'+','.join(str(int(pending[k]))+'u' for k in ('active','depth','sp','lr','control'))+',{'+','.join(vector(f) for f in pending['frames'])+'}}'
        rows.append('{'+','.join((run,cpus(row['start'],True),cpus(row['producer_cpu']),str(start['now'])+'u',str(start['turns'])+'u',vector(start['cpu_steps']),vector(start['memory_ops']),str(start['delay_used'])+'u',str(start['history_events'])+'u',str(row['stop_instruction']['pc'])+'u',str(data['post_sync_proposal']['profile']['proposed_per_call_max_ticks'])+'u',str(consumer['physical_address'])+'u',str(consumer['width'])+'u',str(consumer['value'])+'u',str(consumer['pc'])+'u',str(dest[0])+'u','post_producer_patches_%d'%i,str(len(patches(prefix)))+'u','post_producer_seals_%d'%i,'post_seals_%d'%i,str(len(prefix_seals))+'u',str(len(full_seals))+'u',pend,str(pending['deadline'])+'u',str(pending['entered_at'])+'u'))+'}')
    source+=['const IvnPostSyncCase ivn_post_sync_cases[]={'+','.join(rows)+'};','const unsigned ivn_post_sync_case_count=12;']
    return '\n'.join(source)+'\n'

def cases(args):
    scope=args.private_root;out=args.out;verifier=partial(verify_record,private_root=scope)
    data,_=read_json(scope,out/'expectations-private.json');verifier(REPO,data)
    source=emit_post_cases(data) # Validate all expectations before generating cases.
    prepare_cases(args,reference_verifier=verifier)
    old_dir=args.saved_root/'native-protocol-20261102-01'
    old_cases=old_dir/'native_protocol_cases.c'
    old_bytes=bound_read(scope,old_cases,data['inputs'],True)
    private_item(scope,out/'native_protocol_cases.c').write_bytes(old_bytes)
    private_item(scope,out/'native_post_sync_cases.c').write_text(source)
    manifest,_=read_json(scope,out/'native-delay-experiment-private.json')
    bootstrap=Path(manifest['bootstrap']);inputs=dict(data['inputs'])
    for f in private_files(scope,bootstrap):
        if f.suffix in ('.c','.h','.inc','.json','.bin'):inputs[str(absolute(f))]=private_digest(scope,f)
    headers={}
    for name in ('recompiler/armv4t','external/arm-recomp-core/common'):
        for f in external_item(args.source,args.source/name).iterdir():
            external_item(args.source,f)
            if f.is_file() and f.suffix in ('.h','.inc'):headers[str(absolute(f))]=digest(f)
    verifier(REPO,data)
    manifest.update(public_sources=data['public_sources'],inputs=inputs,upstream_headers=headers,
        files={f.name:private_digest(scope,f) for f in private_files(scope,out)},bounds={'additional':4096,'requests':1,'process_timeout_seconds':40},
        approved_proposal_sha256=data['approved_proposal_sha256'],conditional_scope=data['conditional_scope'])
    private_item(scope,out/'native-post-sync-experiment-private.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print(json.dumps({'cases_frozen':True,'schedules':12,'original_execution':False}))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','saved-root','checkpoint','out','source','proposal','readiness-archive'):p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--stage',choices=['expectations','banks','cases'],required=True);args=p.parse_args()
    if args.stage=='banks':prepare_banks(args,reference_verifier=partial(verify_record,private_root=args.private_root))
    else:{'expectations':expectations,'cases':cases}[args.stage](args)
