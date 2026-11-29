"""Freeze private post-sync profile/proposal metadata only; never emit game C."""
import argparse
from copy import deepcopy
import hashlib
import json
from pathlib import Path
from reference_source_guard import capture
REPO=Path(__file__).resolve().parents[1]
ROOTS=('tools/prepare_post_sync_proposal.py',)
SNAPSHOT=capture(REPO,ROOTS)
from inspect_post_sync import ROOTS as ANALYSIS_ROOTS,SUPPORT_NAMES
from prepare_native_protocol import public_item,NAMES
from prepare_native_delay import private_item,private_digest,external_item
from probe_arm9_translation import digest,inside
from run_native_protocol import absolute
from post_sync_reference import duration_derivation
from copied_word_provenance import copied_word_sources
from prepare_native_sync_cases import memory_count,key
from inspect_following_sync import arm9_frames

def stable():
    if capture(REPO,ROOTS)!=SNAPSHOT:raise ValueError('proposal source/import closure changed')

def require_matrix(reports):
    expected={(c,f,q) for c in (0,1) for f in (0,1) for q in (1,2,4)}
    if len(reports)!=12 or {(r['case'],r['first'],r['quantum']) for r in reports}!=expected:
        raise ValueError('complete unique 12-case matrix required')

def input_identity(path,inputs):
    known={absolute(p):h for p,h in inputs.items()}
    if absolute(path) not in known:raise ValueError('read artifact lacks analysis input identity')
    return known[absolute(path)]

def captured_private(scope,path):
    """Hash the exact scoped bytes consumed; later stability checks are separate."""
    data=private_item(scope,path).read_bytes()
    return data,hashlib.sha256(data).hexdigest()

def bound_read(scope,path,inputs,binary=False):
    expected=input_identity(path,inputs)
    data,observed=captured_private(scope,path)
    if observed!=expected:raise ValueError('bound read artifact changed')
    return data if binary else json.loads(data)

def check_stack_accesses(trace,bounds):
    current={}
    for e in trace:
        c=e.get('cpu')
        if e['kind']=='instruction':current[c]=e['raw']
        elif e['kind'] in ('read','write','opaque_stack_write','opaque_stack_restore'):
            if c not in current:raise ValueError('memory event without observed instruction')
            if (current[c]>>16)&15!=13:continue
            low,high=bounds[c];physical=0x10000000+key(c,low);a=e['physical_address'];n=e['width']
            if not physical<=a<=physical+(high-low)-n:raise ValueError('stack access leaves actual setup window')

def check_sources(data):
    if data['reference_snapshot']!=capture(REPO,ANALYSIS_ROOTS):raise ValueError('analysis reference identity differs')
    if data['authored_support_sources']!={n:digest(public_item(n)) for n in SUPPORT_NAMES}:raise ValueError('analysis support identity differs')

def check_inputs(data,args):
    headers={absolute(p) for p in data['external_header_inputs']}
    for name,h in data['inputs'].items():
        p=absolute(name)
        if inside(p,REPO):value=digest(public_item(p.relative_to(REPO)))
        elif p in headers:
            if p.suffix not in ('.h','.inc'):raise ValueError('external header scope differs')
            value=digest(external_item(args.source,p))
        else:value=private_digest(args.private_root,p)
        if value!=h:raise ValueError('analysis input changed')

def validate_current_cap(data):
    require_matrix(data['reports']);values=[]
    if data['profile_status']!='CURRENT_CAP_ONLY' or data['analysis_per_call_max']!=data['approved_per_call_max']:
        raise ValueError('unchanged approved-cap analysis required')
    for r in data['reports']:
        post=r['producer_ordered_continuation'];t=post['tail'];proof=post['duration_derivation']
        if t['failure']['reason']!='PC API per-call maximum exceeded' or t['requests'] or t['pending_delay'] is not None or t['additional_delay_used']:
            raise ValueError('current-cap rejection was not before request mutation')
        if any(e[0] in (3,4) for e in t['events']):raise ValueError('rejected request emitted lifecycle events')
        observed=t['cpu'][1]['registers'][0]
        if 0 not in t['cpu'][1]['known_registers'] or observed<=data['approved_per_call_max']:
            raise ValueError('known larger request not established')
        if duration_derivation(t['trace'],post['producer_checkpoint'][1],observed)!=proof:
            raise ValueError('duration derivation differs')
        values.append(observed)
    return max(values)

def endpoint(row):
    post=row['producer_ordered_continuation'];t=post['tail'];p=t['pending_delay'];base=row['start_accounting'];offset=post['prefix_steps']
    if p is None or not p['active'] or t['blocked']!=[False,True] or len(t['requests'])!=1:
        raise ValueError('one exact pending request required')
    request=t['requests'][0]
    if p['deadline']!=p['entered_at']+p['input'] or request['time']!=p['entered_at'] or request['input']!=p['input'] or request['frames']!=p['frames'] or t['additional_delay_used']!=p['input']:
        raise ValueError('pending request/deadline/delay accounting differs')
    if any(e[0] in (4,) or e[0]==1 and e[2]==p['continuation'] for e in t['events']):raise ValueError('request completed or wrapper returned')
    now=base['now']+post['time'];deadline=base['now']+offset+p['deadline']
    if not now<deadline<=base['now']+4096 or max(len(post['retired']),post['time'])>4096:
        raise ValueError('pending deadline/time/retirement bound invalid')
    cpu=t['cpu'][1]
    if cpu['pc']!=p['request_pc'] or cpu['pending']!=p['frames'] or len(cpu['pending'])!=p['depth'] or cpu['registers'][13]!=p['sp'] or cpu['registers'][14]!=p['lr'] or cpu['flags']&255!=p['control']:
        raise ValueError('pending CPU/frame/control snapshot differs')
    if (cpu['flags']&63)!=63 or (0 not in cpu['known_registers']) or cpu['registers'][0]!=p['input']:
        raise ValueError('pending input/mode unavailable or changed')
    begin=[e for e in t['events'] if e[0]==3]
    if len(begin)!=1 or begin[0]!=[3,1,p['request_pc'],p['input'],1,p['entered_at']]:raise ValueError('pending request event differs')
    events=[e[:5]+[e[5]+base['now']] for e in post['events']]
    if any(e[5]>now for e in events) or any(a[5]>b[5] for a,b in zip(events,events[1:])):raise ValueError('event time ordering differs')
    history=base['history_events']+len(events)
    if history>512:raise ValueError('existing lifetime journal insufficient')
    prefix_memory=[memory_count([e for e in post['prefix_trace'] if e.get('cpu')==c]) for c in (0,1)]
    return {'now':now,'turns':base['turns']+len(post['retired']),
        'cpu_steps':[base['cpu_steps'][c]+t['cpu'][c]['steps'] for c in (0,1)],
        'memory_ops':[base['memory_ops'][c]+prefix_memory[c]+t['memory_ops'][c] for c in (0,1)],
        'events':events,'whole_history_events':history,'delay_used':base['delay_used']+t['additional_delay_used'],
        'pending':dict(deepcopy(p),deadline=deadline,entered_at=base['now']+offset+p['entered_at']),
        'cpu':deepcopy(t['cpu']),'blocked':[False,True],'halted':[False,False],'port_pending_active':True,
        'register_comparison':'known masks exactly; compare known registers and individually known flags/control only',
        'banks':'preserve exact actual starting bank state/validity; no new mode entry or completed service',
        'frame_comparison':'exact active ordered frames; inactive storage not invented'}

def prepare(args):
    stable();scope=args.private_root;private_item(scope,args.out)
    if args.out.exists():raise ValueError('fresh private proposal directory required')
    analysis_bytes,analysis_h=captured_private(scope,args.analysis);data=json.loads(analysis_bytes)
    check_sources(data);check_inputs(data,args);require_matrix(data['reports'])
    native=Path(data['native_experiment']);native_expectations=bound_read(scope,native/'expectations-private.json',data['inputs'])
    native_h=input_identity(native/'expectations-private.json',data['inputs'])
    inputs=dict(data['inputs']);inputs[str(absolute(args.analysis))]=analysis_h
    if args.stage=='profile':
        maximum=validate_current_cap(data)
        record={'status':'PROPOSED_ONLY_REQUIRES_OWNER_APPROVAL','original_execution_authorized':False,
            'source_analysis':str(args.analysis),'source_analysis_sha256':analysis_h,'native_expectations_sha256':native_h,
            'approved_per_call_max_ticks':data['approved_per_call_max'],'proposed_per_call_max_ticks':maximum,
            'contract':'IvalicePortDelayV1 unchanged functional outputs; only explicitly proposed finite admission cap differs',
            'basis':'all twelve current-cap cases reject before mutation; longer known input dynamically derived from actual reached definitions',
            'reference_snapshot':SNAPSHOT,'inputs':inputs}
        filename='proposed-profile-private.json'
    else:
        if args.profile is None:raise ValueError('explicit proposed profile required')
        profile=bound_read(scope,args.profile,data['inputs']);inputs[str(absolute(args.profile))]=input_identity(args.profile,data['inputs'])
        snapshot=profile['reference_snapshot']
        if snapshot.get('schema')!=1 or snapshot.get('roots')!=list(ROOTS) or set(snapshot['sources'])!=set(SNAPSHOT['sources']):
            raise ValueError('profile source closure/schema differs')
        for n,h in snapshot['sources'].items():
            p=public_item(n)
            if digest(p)!=h:
                p=private_item(scope,args.profile.parent/'source-preservation'/n)
                if private_digest(scope,p)!=h:raise ValueError('exact profile stage source version absent')
            inputs[str(absolute(p))]=h
        if data['profile_status']!='PROPOSED_CAP_ONLY_REQUIRES_APPROVAL' or profile['status']!='PROPOSED_ONLY_REQUIRES_OWNER_APPROVAL' or profile['original_execution_authorized'] is not False:
            raise ValueError('proposal-only analysis/profile required')
        if data['analysis_per_call_max']!=profile['proposed_per_call_max_ticks'] or profile['native_expectations_sha256']!=native_h:
            raise ValueError('profile/native identity differs')
        strict=bound_read(scope,Path(profile['source_analysis']),data['inputs'])
        if input_identity(Path(profile['source_analysis']),data['inputs'])!=profile['source_analysis_sha256'] or validate_current_cap(strict)!=data['analysis_per_call_max']:
            raise ValueError('strict rejection and proposed profile disagree')
        root=native.parent;meta=bound_read(scope,root/NAMES['meta'],data['inputs']);prov=bound_read(scope,root/NAMES['prov'],data['inputs'])
        accepted=bound_read(scope,root/NAMES['accepted'],data['inputs']);orders=bound_read(scope,root/NAMES['order'],data['inputs'])
        peer=bound_read(scope,root/NAMES['peer'],data['inputs'])
        arm7=bound_read(scope,root/NAMES['arm7'],data['inputs'],True);arm9=bound_read(scope,root/NAMES['arm9'],data['inputs'],True)
        mapping,_=copied_word_sources(prov['second_audit'],arm7,meta['image_base'])
        def origin(c,pc,n):
            if c==0:
                if not 0x02000000<=pc<=0x02000000+len(arm9)-n:raise ValueError('new ARM9 source mapping needed')
                return arm9[pc-0x02000000:pc-0x02000000+n],pc
            if meta['image_base']<=pc<=meta['image_base']+len(arm7)-n:return arm7[pc-meta['image_base']:pc-meta['image_base']+n],pc
            if any(pc+j not in mapping for j in range(n)):raise ValueError('copied instruction mapping unavailable')
            return bytes(arm7[mapping[pc+j]['source']-meta['image_base']] for j in range(n)),mapping[pc]['source']
        schedules=[];units={}
        for row in data['reports']:
            post=row['producer_ordered_continuation'];tail=post['tail'];state=endpoint(row)
            if post['prefix_steps']!=45 or any(c!=0 for c,_ in row['producer_probe']['retired']):raise ValueError('producer ordering differs')
            stop=tail['final_candidates'][0];access=stop.get('blocked_access')
            if access!={'address':0x04000204,'width':2,'writing':False,'basis':'known operands of actually reached, unretired instruction; no bus value supplied'}:
                raise ValueError('declared EXMEMCNT-before-read endpoint not established')
            if tail['failure']['cpu']!=0 or tail['failure']['reason']!='outside bounded RAM mapping':raise ValueError('unexpected connected stop')
            trace=post['prefix_trace']+tail['trace']
            maximum_depth=max([len(p['pending']) for p in row['start']]+[e['event']['depth'] for e in trace if e['kind']=='boundary'])
            if maximum_depth>8:raise ValueError('existing nested-frame capacity insufficient')
            h=next(r for r in orders['reports'] if r['case']==row['case'] and r['order']=='baseline-before-peer')
            pointers=[h['state']['registers'][13]]+[f[3] for f in arm9_frames(accepted['cases'][row['case']]['events'])]
            low=min(pointers)&~4095;high=(max(pointers)+4095)&~4095
            if high==low:high+=4096
            arm7_sp=prov['additional_copy']['registers'][13]
            bounds=[(low,high),(arm7_sp-4096,arm7_sp)]
            for e in trace:
                if e['kind']!='register_effect':continue
                c=e['cpu']
                for table in ('before','result'):
                    value=e[table].get(13,e[table].get('13'))
                    if value is not None and (value&3 or not bounds[c][0]<=value<=bounds[c][1]):raise ValueError('observed SP leaves actual setup stack window')
            check_stack_accesses(trace,bounds)
            target=row['producer_probe']['target'];consumer=[e for e in tail['trace'] if e['kind']=='read' and e['cpu']==1 and
                e['physical_address']==target['address'] and e['width']==target['width']]
            if not consumer or any(e['value']!=row['producer_probe']['value'] for e in consumer):raise ValueError('original consumer did not read produced shared value')
            for e in trace:
                if e['kind']!='instruction':continue
                c=e['cpu'];pc=e['pc'];n=2 if e['mode']=='thumb' else 4;live,source=origin(c,pc,n)
                if int.from_bytes(live,'little')!=e['raw']:raise ValueError('instruction/source/copy identity differs')
                units[(c,pc,n)]={'cpu':c,'runtime_pc':pc,'source_pc':source,'width':n,'raw':e['raw'],
                    'name':'post_sync_cpu%d_%08x_%s'%(c,pc,e['mode']),'bytes_sha256':hashlib.sha256(live).hexdigest(),
                    'confidence':'observed conditional instruction; not independent function ownership or gameplay purpose'}
            stopbytes,source=origin(0,stop['pc'],4)
            if int.from_bytes(stopbytes,'little')!=stop['raw']:raise ValueError('stop-byte provenance differs')
            memory=[deepcopy(e) for e in trace if e['kind'] in ('write','opaque_stack_write')]
            schedules.append({'case':row['case'],'first':row['first'],'quantum':row['quantum'],'start':row['start'],
                'start_accounting':row['start_accounting'],'start_memory':row['start_memory'],'producer_cpu':post['producer_checkpoint'],
                'maximum_frame_depth':maximum_depth,'actual_setup_stack_windows':bounds,'consumer_reads':consumer,
                'earlier_admitted_EXMEMCNT_writes':[e for e in accepted['cases'][row['case']]['ipc_trace'] if e[0] and e[2]==0x04000204]+
                    [e for e in peer['reports'][row['case']]['audit'] if e['kind']=='io_write' and e['address']==0x04000204],
                'producer_memory':post['producer_memory'],'producer_target':row['producer_probe']['target'],
                'producer_retired':row['producer_probe']['retired'],'duration_derivation':post['duration_derivation'],
                'retired':post['retired'],'additional_time':post['time'],'memory_transformations':memory,
                'final_memory':post['final_memory'],'ipc':tail['ipc'],'endpoint':state,
                'stop_instruction':dict(stop,source_pc=source,bytes_sha256=hashlib.sha256(stopbytes).hexdigest(),executed=False),
                'additional_memory_ops':[memory_count([e for e in trace if e.get('cpu')==c]) for c in (0,1)],
                'limits':{'additional_steps_per_cpu':4096,'additional_turns':4096,'additional_logical_ticks':4096,
                    'additional_requests':1,'additional_delay_budget':data['analysis_per_call_max'],'world_batch':256,
                    'journal_lifetime':512,'ipc_lifetime':512,'process_timeout_seconds':40}})
        record={'status':'PREPARE_ONLY_REQUIRES_REVIEW_AND_OWNER_APPROVAL','original_generation_build_execution':False,
            'starting_commit':'c0f06d8b6793670a93994fb96f8bed23d63c16f5','reference_snapshot':SNAPSHOT,
            'analysis_reference_snapshot':data['reference_snapshot'],'inputs':inputs,'authored_support_sources':data['authored_support_sources'],
            'profile':profile,'schedules':schedules,'instruction_mapping':list(units.values()),
            'new_original_bank_identities':None,'new_executable_identity':None,
            'setup':'fresh actual checked ARM9 loader/local IPC producer; ARM7 copy/clear/first store and ARM9 poll; canonical one-delay setup per case; six accepted whole-sync schedules per case, each followed by its matching post-sync continuation',
            'setup_profile':'retain old approved cap and budgets through verified sync returns; no historical result resealed',
            'ordering':'hold CPU1 at its actual returned entry; execute 45 actual CPU0 producer instructions; preserve memory, clocks/counters/frames; resume both with each frozen first/quanta',
            'new_profile_gate':'only after matching actual checked sync state, configure explicitly approved proposed maximum/remaining aggregate allowance; preserve existing delay_used',
            'endpoint_policy':'global harness stop before CPU0 EXMEMCNT instruction dispatch; CPU1 remains blocked with active deadline/continuation/frames; no idle advance or completion to simplify endpoint',
            'journal_policy':'reuse complete collected setup history/count; drain before each native step, after advancement, and at final stop; compare every old/new event/data/time; never reset/drop counters or history',
            'acceptance':'actual native output seeds every stage; no expectation-loaded CPU/RAM; compare all known CPU/control/flag validity, frames, banks, full RAM/masks/permissions/guards, exact native retirements/path/memory/events and cumulative budgets; unsupported targets/services/unknown reads fail',
            'remaining_gates':['bounded public review','explicit owner approval of new original setup/caller execution and proposed cap/order/pending endpoint',
                'fresh original byte/mode/static-CPU/copy/code-data admission and bank/executable identities','authored private-target handoff/global-stop integration before original run'],
            'EXMEMCNT_crossing_authorized':False,'EXMEMCNT_initial_value_proved':False,'new_Linux_original_execution':False,
            'actual_boot_order_proved':False,'BIOS_equivalence_proved':False,'historical_oracle_identity_recovered':False,
            'historical_read_time_links_attested':False}
        filename='post-sync-proposal-private.json'
    stable();check_sources(data);check_inputs(dict(data,inputs=inputs),args)
    if private_digest(scope,args.analysis)!=analysis_h:raise ValueError('analysis changed during proposal preparation')
    args.out.mkdir(parents=True);private_item(scope,args.out/filename).write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({'prepared_only':True,'stage':args.stage,'schedules':12,'original_execution':False}))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','analysis','out','source'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--stage',choices=['profile','proposal'],required=True);p.add_argument('--profile',type=Path)
    prepare(p.parse_args())
