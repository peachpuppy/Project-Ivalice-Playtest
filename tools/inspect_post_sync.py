"""Private connected post-sync investigation/proposal only. No native execution."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import re
from types import SimpleNamespace
from reference_source_guard import capture
REPO=Path(__file__).resolve().parents[1]
ROOTS=('tools/inspect_post_sync.py',)
SNAPSHOT=capture(REPO,ROOTS) # Before loading local semantic references.
SUPPORT_NAMES=('CMakeLists.txt','CMakePresets.json','runtime/ivalice_native_context.c','runtime/ivalice_native_context.h',
    'runtime/ivalice_native_arm_bridge.c','runtime/ivalice_native_arm_bridge.h','tools/prepare_authored_cpu_banks.py',
    'tools/native_arm_admission.py','tools/prepare_native_sync.py','tests/native_arm_bridge_test.c','tests/POST_SYNC_EXCHANGE_CASES.md',
    'tests/native_port_delay_test.c')
from prepare_native_protocol import NAMES,SourceBoundReference,public_item
from prepare_native_delay import private_item,private_json,private_digest
from arm9_memory_probe import private_paths
from copied_word_provenance import copied_word_sources
from ipc_reference import IpcReference
from post_sync_reference import restore,seal_trace,summarize_candidate,seek_producer,PostSyncReference,prefix_events,duration_derivation,memory_checkpoint
from prepare_native_sync_cases import instruction_count,memory_count
from startup_protocol_reference import investigate
from audit_native_protocol import version_path
from run_native_protocol import absolute
from probe_arm9_translation import digest,inside

def stable():
    if capture(REPO,ROOTS)!=SNAPSHOT:raise ValueError('post-sync reference source/import closure changed')

def inspect(args):
    stable();scope=args.private_root;root=args.saved_root;out=args.out
    support_sources={n:digest(public_item(n)) for n in SUPPORT_NAMES}
    private_paths(scope,[root,out,args.experiment,args.audit])
    if out.exists():raise ValueError('fresh private analysis directory required')
    paths={n:root/name for n,name in NAMES.items()}
    inputs={}
    def load(p):
        h=private_digest(scope,p);inputs[str(absolute(p))]=h;return private_json(scope,p)
    def image(p):
        h=private_digest(scope,p);inputs[str(absolute(p))]=h;return private_item(scope,p).read_bytes()
    audit=load(args.audit/'retained-audit-private.json')
    if digest(REPO/'tools/audit_native_protocol.py')!=audit.get('audit_source_sha256'):raise ValueError('strict retained-audit source identity changed')
    seal=load(args.experiment/'execution-seal-private.json');result=load(args.experiment/'execution-result-private.json')
    manifest=load(args.experiment/'native-protocol-experiment-private.json');checked=load(args.experiment/'expectations-private.json')
    approved_cap=checked['duration'];analysis_cap=approved_cap;proposed_profile=None
    if getattr(args,'proposed_profile',None) is not None:
        proposed_profile=load(args.proposed_profile)
        source_path=Path(proposed_profile['source_analysis']);source_record=load(source_path)
        if private_digest(scope,source_path)!=proposed_profile['source_analysis_sha256'] or source_record['reference_snapshot']!=SNAPSHOT:
            raise ValueError('proposed profile requires exact current cap-analysis identity')
        if source_record.get('profile_status')!='CURRENT_CAP_ONLY' or proposed_profile.get('original_execution_authorized') is not False:
            raise ValueError('explicit proposal-only profile required')
        observed=[r['producer_ordered_continuation']['duration_derivation']['observed_input'] for r in source_record['reports']]
        analysis_cap=proposed_profile['proposed_per_call_max_ticks']
        if type(analysis_cap) is not int or analysis_cap!=max(observed) or analysis_cap<=approved_cap or proposed_profile['approved_per_call_max_ticks']!=approved_cap:
            raise ValueError('proposed cap does not match evidenced input')
        if proposed_profile['native_expectations_sha256']!=private_digest(scope,args.experiment/'expectations-private.json'):
            raise ValueError('proposed profile native checkpoint identity differs')
    if not audit.get('retained_native_verified') or not audit.get('retained_executable_original_entry_verified') or not result['native_verified'] or result['checked']!=seal['checked']:
        raise ValueError('strict native checked-state binding required')
    if private_digest(scope,args.experiment/'native-protocol-experiment-private.json')!=result['manifest_sha256'] or result['manifest_sha256']!=seal['manifest_sha256']:raise ValueError('native manifest binding changed')
    headers={absolute(p) for p in manifest['upstream_headers']};archive=args.experiment/'sealed-public-sources'
    inventory=load(archive/'source-preservation-private.json');historical_sources={}
    original_entries={absolute(p):h for p,h in seal['checked'].items()}
    def evidence_version(p,h):
        declared=absolute(p)
        if inside(declared,REPO) and digest(public_item(declared.relative_to(REPO)))!=h:
            name=declared.relative_to(REPO).as_posix()
            # Read-only historical identity, not permission to run old game
            # banks against changed support. New support is authored-only until
            # separately reviewed/admitted. Never import archived implementation.
            if original_entries.get(declared)==h and inventory.get(name)==h:
                saved=private_item(scope,archive/name)
                if private_digest(scope,saved)!=h:raise ValueError('exact historical native source absent')
                historical_sources[name]=str(saved);return saved
        return version_path(p,h,scope,args.source.resolve(),archive,headers)
    for p,h in audit['checked_current_or_archived_files'].items():
        selected=evidence_version(p,h);inputs[str(absolute(selected))]=h
    # Bind every original checked artifact as well, never use a present hash to
    # fill an absent historical entry. Audit's exact original executable binding
    # is required explicitly above; all prior sources stay current or archived.
    for p,h in seal['checked'].items():
        selected=evidence_version(p,h);inputs[str(absolute(selected))]=h
    meta=load(paths['meta']);prov=load(paths['prov']);arm7=image(paths['arm7']);arm9=image(paths['arm9'])
    if digest(private_item(scope,paths['arm7']))!=meta['image_sha256'] or digest(private_item(scope,paths['arm7']))!=prov['source_image_sha256']:raise ValueError('ARM7 copy/source identity changed')
    mapping,_=copied_word_sources(prov['second_audit'],arm7,meta['image_base'])
    peer=load(paths['peer']);order=load(paths['order']);accepted=load(paths['accepted']);banks=load(paths['bankfacts'])
    checkpoint=Path(checked['checkpoint']);private_item(scope,checkpoint)
    legacy=Path(manifest['legacy_cases']);legacy_body=private_item(scope,legacy).read_text();inputs[str(absolute(legacy))]=private_digest(scope,legacy)
    baseline_events={int(c):body.count('{') for c,body in re.findall(r'static const IvnEvent events_(\d+)_0\[\]=\{(.*?)\};',legacy_body,re.S)}
    if set(baseline_events)!={0,1}:raise ValueError('accepted event prefix unavailable')
    for case in (0,1):
        for suffix in ('bytes','state'):image(checkpoint/('case%d-final-%s.bin'%(case,suffix)))
    reports=[]
    for case in (0,1):
        host=next(r for r in order['reports'] if r['case']==case and r['order']=='baseline-before-peer')
        setup=next(r for r in checked['setup_reports'] if (r['case'],r['first'],r['quantum'])==(case,0,1))
        for first in (0,1):
            for quantum in (1,2,4):
                origin=next(r for r in checked['protocol_reports'] if (r['case'],r['first'],r['quantum'])==(case,first,quantum))
                refargs=SimpleNamespace(checkpoint=checkpoint,copy_mapping=mapping,decode_cache={},protocol_private_root=scope)
                engine=PostSyncReference(refargs,case,peer['reports'][case],host,accepted['cases'][case],prov,meta,arm7,arm9,banks)
                seal_trace(engine,host['audit'],cpu=0);seal_trace(engine,peer['reports'][case]['audit'],cpu=1)
                restore(engine,setup,origin,checked['site']);engine.model=IpcReference(origin['ipc'])
                starts=deepcopy(engine.cpu);start_candidates=[summarize_candidate(engine,c) for c in (0,1)]
                start_memory=memory_checkpoint(engine)
                r=investigate(engine,first,quantum,checked['site'],args.step_limit,args.event_limit,args.request_limit,per_call_max=approved_cap,delay_budget=approved_cap)
                r.update(case=case,start=starts,start_candidates=start_candidates,trace=deepcopy(engine.trace),
                    final_candidates=[summarize_candidate(engine,c) for c in (0,1)],starting_native_checked_projection=True,
                    starts_are_expected_projection_for_offline_analysis_only=True,original_execution=False,start_memory=start_memory)
                initial_steps=[instruction_count(host['audit']),instruction_count(peer['reports'][case]['audit'])]
                initial_memory=[memory_count(host['audit']),memory_count(peer['reports'][case]['audit'])]
                r['start_accounting']={'now':sum(initial_steps)+setup['time']+origin['time'],
                    'turns':sum(initial_steps)+len(setup['retired'])+len(origin['retired']),
                    'cpu_steps':[initial_steps[c]+setup['cpu'][c]['steps']+origin['cpu'][c]['steps'] for c in (0,1)],
                    'memory_ops':[initial_memory[c]+setup['memory_ops'][c]+origin['memory_ops'][c] for c in (0,1)],
                    'history_events':baseline_events[case]+len(setup['events'])+len(origin['events']),
                    'delay_used':sum(e[3] for e in setup['events'] if e[0]==3)+sum(q['input'] for q in origin['requests'])}
                if r['failure'] and r['failure']['cpu']==1:
                    failures=[e for e in engine.trace if e['kind']=='failed_instruction' and e['cpu']==1]
                    reads=[e for e in failures[-1]['partial_events'] if e['kind']=='uninitialized_read'] if failures else []
                    if len(reads)==1:
                        target=reads[0]
                        # Separate analysis world, restored from the same checked
                        # start. Never continue after fabricating a successful read.
                        probe=PostSyncReference(refargs,case,peer['reports'][case],host,accepted['cases'][case],prov,meta,arm7,arm9,banks)
                        seal_trace(probe,host['audit'],cpu=0);seal_trace(probe,peer['reports'][case]['audit'],cpu=1)
                        restore(probe,setup,origin,checked['site']);probe.model=IpcReference(origin['ipc'])
                        search=seek_producer(probe,0,target['address'],target['width'],args.step_limit)
                        search.update(trace=deepcopy(probe.trace),target=target,final_candidates=[summarize_candidate(probe,c) for c in (0,1)])
                        if search['produced']:
                            producer_trace=deepcopy(probe.trace);probe.trace=[];producer_memory=memory_checkpoint(probe)
                            if len(search['retired'])>=args.step_limit:raise ValueError('producer leaves no continuation time budget')
                            tail=investigate(probe,first,quantum,checked['site'],args.step_limit-len(search['retired']),args.event_limit,args.request_limit,
                                stop_frames=[p['pending'][-1] for p in starts],stop_depths=[len(p['pending']) for p in starts],
                                per_call_max=analysis_cap,delay_budget=analysis_cap)
                            tail['trace']=deepcopy(probe.trace);tail['final_candidates']=[summarize_candidate(probe,c) for c in (0,1)]
                            if tail['requests']:observed=tail['requests'][0]['input']
                            elif tail['failure'] and tail['failure']['reason']=='PC API per-call maximum exceeded':observed=tail['cpu'][1]['registers'][0]
                            else:raise ValueError('next delay input was not established')
                            derivation=duration_derivation(tail['trace'],search['cpu'][1],observed)
                            offset=len(search['retired']);events=prefix_events(producer_trace)
                            for e in tail['events']:events.append(e[:5]+[e[5]+offset])
                            r['producer_ordered_continuation']={'prefix_steps':offset,'producer_checkpoint':search['cpu'],
                                'prefix_trace':producer_trace,'tail':tail,'events':events,'retired':search['retired']+tail['retired'],
                                'time':offset+tail['time'],'policy':'CPU 1 held at returned entry while CPU 0 produces the observed shared halfword, then both resume',
                                'real_boot_chronology_proved':False,'new_native_execution':False,
                                'duration_derivation':derivation,'producer_memory':producer_memory,'final_memory':memory_checkpoint(probe)}
                        r['producer_probe']=search;del probe
                reports.append(r);del engine
    stable()
    if support_sources!={n:digest(public_item(n)) for n in SUPPORT_NAMES}:raise ValueError('authored support changed during analysis')
    for p,h in inputs.items():evidence_version(p,h)
    out.mkdir(parents=True)
    record={'status':'PREPARE_ONLY','starting_commit':'c0f06d8b6793670a93994fb96f8bed23d63c16f5','reference_snapshot':SNAPSHOT,
        'inputs':inputs,'reports':reports,'historical_native_source_versions':historical_sources,'authored_support_sources':support_sources,
        'external_header_inputs':manifest['upstream_headers'],'native_experiment':str(args.experiment),
        'approved_per_call_max':approved_cap,'analysis_per_call_max':analysis_cap,
        'profile_status':'PROPOSED_CAP_ONLY_REQUIRES_APPROVAL' if proposed_profile else 'CURRENT_CAP_ONLY',
        'proposed_profile':str(args.proposed_profile) if proposed_profile else None,
        'changed_support_original_execution_verified':False,'original_generation_build_execution':False,'actual_boot_state_proved':False,
        'historical_one_delay_identity_proved':False,'historical_read_time_link_resolution_attested':False,
        'bounds':{'additional_steps_time':args.step_limit,'additional_events':args.event_limit,'additional_requests':args.request_limit},
        'entry_policy':'known projection independently compared by accepted actual native experiment; not a raw CPU dump or permitted native seed',
        'stop_policy':'both next recorded caller returns, or first unsupported dependency; no invented peer response'}
    private_item(scope,out/'post-sync-private.json').write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({'offline_only':True,'schedules':len(reports),'complete':sum(r['complete'] for r in reports),
        'steps':[len(r['retired']) for r in reports],'failures':[r['failure']['reason'] if r['failure'] else None for r in reports],
        'reference_sources':len(SNAPSHOT['sources']),'original_execution':False}))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','saved-root','experiment','audit','source','out'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--step-limit',type=int,default=4096);p.add_argument('--event-limit',type=int,default=512);p.add_argument('--request-limit',type=int,default=8)
    p.add_argument('--proposed-profile',type=Path)
    inspect(p.parse_args())
