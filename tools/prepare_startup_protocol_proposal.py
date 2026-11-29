"""Metadata/expectations only: no original bank generation, build or execution."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
from reference_source_guard import capture
REPO=Path(__file__).resolve().parents[1]
ROOTS=('tools/prepare_startup_protocol_proposal.py',)
SNAPSHOT=capture(REPO,ROOTS)
from arm9_memory_probe import private_paths
from probe_arm9_translation import digest
from native_arm_admission import metadata
from prepare_native_sync_cases import key
from copied_word_provenance import copied_word_sources

def stable():
    if capture(REPO,ROOTS)!=SNAPSHOT:raise ValueError('proposal source changed')

def require_matrix(reports):
    expected={(c,f,q) for c in (0,1) for f in (0,1) for q in (1,2,4)}
    if len(reports)!=12 or {(r['case'],r['first'],r['quantum']) for r in reports}!=expected:
        raise ValueError('protocol case/schedule matrix incomplete or duplicated')
    if any(r.get('complete') is not True or r['protocol_returns']!=[True,True] for r in reports):
        raise ValueError('whole bounded protocol return not established')

def resource_limits(reports,max_history,max_ipc):
    require_matrix(reports)
    if min(max_history,max_ipc)<=0:raise ValueError('observed event counts required')
    journal_capacity=1<<(max_history-1).bit_length();ipc_capacity=1<<(max_ipc-1).bit_length()
    if max(journal_capacity,ipc_capacity)>8192:raise ValueError('proposal event budget exceeds investigated bound')
    if any(len(r['requests'])!=8 or max(len(r['retired']),r['time'])>4096 for r in reports):
        raise ValueError('whole protocol proposal bounds insufficient')
    return journal_capacity,ipc_capacity

def admitted_kind(raw,thumb=False):
    if thumb:
        if raw==0xdf03:return 'port-service'
        if raw==0x4770:return 'wrapper-BX'
        raise ValueError('new Thumb operation unsupported')
    kind=metadata(raw)['kind']
    if kind=='msr' and (raw>>16)&15!=1:raise ValueError('MSR flags/bank effects require separate admission')
    return kind

def prepare(args):
    stable();root=args.saved_root;analysis=args.analysis;out=args.out
    private_paths(args.private_root,[root,analysis,out])
    if out.exists():raise ValueError('fresh proposal output required')
    data=json.loads(analysis.read_text())
    if data['reference_snapshot']['roots']!=['tools/inspect_remaining_startup.py'] or capture(REPO,tuple(data['reference_snapshot']['roots']))!=data['reference_snapshot']:
        raise ValueError('analysis reference source identity differs')
    require_matrix(data['reports'])
    inputs=dict(data['inputs']);inputs[str(analysis)]=digest(analysis)
    for p,h in inputs.items():
        private_paths(args.private_root,[Path(p)])
        if digest(Path(p))!=h:raise ValueError('saved protocol evidence changed')
    old=root/'native-delay-20261102-01';prior=json.loads((old/'expectations-private.json').read_text())
    seal=json.loads((old/'execution-seal-private.json').read_text());result=json.loads((old/'execution-result-private.json').read_text())
    if not result['native_verified'] or result['checked']!=seal['checked']:raise ValueError('native checked-state binding absent')
    legacy=root/'native-sync-experiment-20261102-04/native_sync_cases.c'
    if seal['checked'].get(str(legacy))!=digest(legacy):raise ValueError('retained event-prefix identity changed')
    inputs[str(legacy)]=digest(legacy)
    baseline_events={int(c):body.count('{') for c,body in re.findall(r'static const IvnEvent events_(\d+)_0\[\]=\{(.*?)\};',legacy.read_text(),re.S)}
    if set(baseline_events)!={0,1}:raise ValueError('retained event-prefix scope differs')
    max_events=max(baseline_events[r['case']]+len(next(p for p in prior['reports'] if p['case']==r['case'] and p['first']==r['first'] and p['quantum']==r['quantum'])['events'])+len(r['events']) for r in data['reports'])
    journal_capacity,ipc_capacity=resource_limits(data['reports'],max_events,max(r['ipc']['events'] for r in data['reports']))
    # Limits remain bounded. Hardware registers/queues are independent of these
    # diagnostic capacity fields; all accumulated counters stay intact.
    meta=json.loads((root/'ipc-arm7-analysis-20261102-01/startup-ipc-private.json').read_text())
    prov=json.loads((root/'arm7-entry-provenance-20261102-03/entry-provenance-private.json').read_text())
    arm7=(root/'ipc-arm7-analysis-20261102-01/main-arm7-private.bin').read_bytes()
    arm9=(root/'ipc-arm9-native-20261102-02/main-image-private.bin').read_bytes()
    mapping,_=copied_word_sources(prov['second_audit'],arm7,meta['image_base'])
    def origin(c,pc,n):
        if c==0:
            if not 0x02000000<=pc<=0x02000000+len(arm9)-n:raise ValueError('new ARM9 source mapping required')
            return arm9[pc-0x02000000:pc-0x02000000+n],pc
        if meta['image_base']<=pc<=meta['image_base']+len(arm7)-n:return arm7[pc-meta['image_base']:pc-meta['image_base']+n],pc
        if any(pc+j not in mapping for j in range(n)):raise ValueError('new copied-byte provenance required')
        return bytes(arm7[mapping[pc+j]['source']-meta['image_base']] for j in range(n)),mapping[pc]['source']
    unique={};kinds=Counter();widths=Counter();ports=set();access_regions=Counter();opaque_reads=0;new_status_ops=0
    region_names=['main','ARM9-DTCM','ARM9-ITCM','shared-WRAM','ARM7-private-WRAM'];sizes=[0x400000,0x4000,0x8000,0x8000,0x10000]
    offsets=[sum(sizes[:i]) for i in range(len(sizes))]
    opaque_ranges=[(key(1,v['physical_destination']),v['size']) for v in (prov['copy'],prov['additional_copy'])]
    opaque_input_reads=0
    proposals=[]
    for r in data['reports']:
        start=next(p for p in prior['reports'] if p['case']==r['case'] and p['first']==r['first'] and p['quantum']==r['quantum'])
        if any(q['input']>prior['duration'] for q in r['requests']):raise ValueError('existing per-call port contract insufficient')
        source_checks=[]
        for e in r['trace']:
            if e['kind']=='instruction':
                c=e['cpu'];pc=e['pc'];n=2 if e['mode']=='thumb' else 4;raw=e['raw'];expected,source=origin(c,pc,n)
                if int.from_bytes(expected,'little')!=raw:raise ValueError('observed executable source differs')
                name=(c,pc,n)
                if name in unique and unique[name]['raw']!=raw:raise ValueError('changing executable identity')
                if name not in unique:
                    kind=admitted_kind(raw,n==2)
                    kinds[kind]+=1;new_status_ops+=kind in ('mrs','msr')
                    unique[name]={'cpu':c,'runtime_pc':pc,'source_pc':source,'width':n,'raw':raw,
                        'bytes_sha256':hashlib.sha256(expected).hexdigest(),'kind':kind,
                        'name':'startup_sync_cpu%d_%08x'%(c,pc),'confidence':'observed conditional instruction, not recovered gameplay purpose'}
            elif e['kind'] in ('read','write','opaque_stack_write','opaque_stack_restore'):
                a=e['physical_address']-0x10000000;n=e['width'];widths[n]+=1
                for off,size,label in zip(offsets,sizes,region_names):
                    if off<=a and a+n<=off+size:access_regions[label]+=1;break
                else:raise ValueError('unmapped data dependency')
                if e['kind']=='opaque_stack_restore':opaque_reads+=1
                if e['kind'] in ('read','opaque_stack_restore') and any(a<low+size and low<a+n for low,size in opaque_ranges):opaque_input_reads+=1
            elif e['kind'] in ('io_read','io_write'):ports.add((e['address'],e['width']))
        # Check declared stop bytes against the produced-state projection, not
        # merely a return tag. Only these words are additional future targets.
        seed_dir=root/'native-sync-experiment-20261102-04';buf=(seed_dir/('case%d-final-bytes.bin'%r['case'])).read_bytes();state=(seed_dir/('case%d-final-state.bin'%r['case'])).read_bytes()
        patches=[]
        for p in start['patches']:patches.append((p['offset'],p['width'],p['value'],p['state']))
        for e in r['trace']:
            if e['kind'] in ('write','opaque_stack_write'):patches.append((e['physical_address']-0x10000000,e['width'],e.get('value',0),2 if e['kind']=='opaque_stack_write' else 1))
        for c in (0,1):
            pc=r['cpu'][c]['pc'];n=2 if r['cpu'][c]['flags']&32 else 4;flat=key(c,pc);live=bytearray(buf[flat:flat+n]);valid=list(state[flat:flat+n])
            for low,size,value,known in patches:
                for j in range(n):
                    if low<=flat+j<low+size:
                        valid[j]=known
                        if known==1:live[j]=(value>>(8*(flat+j-low)))&255
            expected,source=origin(c,pc,n)
            if valid!=[1]*n or bytes(live)!=expected:raise ValueError('stop continuation provenance unavailable or transformed')
            source_checks.append({'cpu':c,'pc':pc,'source_pc':source,'width':n,'bytes_sha256':hashlib.sha256(live).hexdigest()})
        projected_ipc=dict(r['ipc'],event_limit=ipc_capacity)
        if any(r['ipc'][k]!=start['ipc'][k] for k in r['ipc'] if k not in ('events','event_limit','sync')):raise ValueError('new device effects beyond observed sync')
        proposals.append({'case':r['case'],'first':r['first'],'quantum':r['quantum'],
            'start_known_projection':start['cpu'],'stop_known_projection':r['cpu'],'root_frames':r['root_frames'],
            'stop_byte_checks':source_checks,'requests':r['requests'],'expected_events':r['events'],'expected_retirements':r['retired'],
            'expected_ipc':projected_ipc,'expected_checkpoints':r['checkpoints'],
            'expected_memory_events':[e for e in r['trace'] if e['kind'] in ('read','write','opaque_stack_write','opaque_stack_restore')],
            'expected_steps':len(r['retired']),'expected_time':r['time'],'expected_memory_ops':r['memory_ops']})
    if opaque_input_reads:raise ValueError('new dependency on omitted opaque input requires disposition')
    bounds={'additional_turns_time_per_cpu_steps':4096,'additional_requests':8,'per_call_max_ticks':prior['duration'],
        'per_schedule_additional_delay_budget':max(sum(q['input'] for q in r['requests']) for r in data['reports']),
        'world_event_batch':256,'whole_history_journal_capacity':journal_capacity,'ipc_lifetime_event_limit':ipc_capacity,'process_timeout_seconds':40}
    native_names=['runtime/ivalice_native_context.c','runtime/ivalice_native_context.h','runtime/ivalice_native_arm_bridge.c','runtime/ivalice_native_arm_bridge.h',
        'runtime/ivalice_native_schedule.c','runtime/ivalice_native_schedule.h','runtime/ivalice_native_journal.c','runtime/ivalice_native_journal.h',
        'runtime/ivalice_ipc.c','runtime/ivalice_ipc.h','tests/native_port_delay_test.c','tests/native_event_journal_test.c','CMakeLists.txt','CMakePresets.json']
    record={'status':'PREPARE_ONLY_REQUIRES_REVIEW_AND_OWNER_APPROVAL','original_execution':False,'original_bank_generation_build':False,
        'analysis_sha256':digest(analysis),'inputs':inputs,'reference_snapshot':SNAPSHOT,
        'native_readiness_sources':{n:digest(REPO/n) for n in native_names},'schedules':proposals,'bounds':bounds,
        'instruction_mapping':list(unique.values()),'dependency_summary':{'unique_instruction_kinds':dict(kinds),'data_regions':dict(access_regions),
          'memory_widths':dict(widths),'opaque_stack_restores':opaque_reads,'omitted_input_reads':opaque_input_reads,'new_status_ops':new_status_ops,'io_ports':sorted(ports),
          'msr_control_field_only':True,'mrs_requires_full_known_flags':True,'irq_delivery_requires_separate_support':True},
        'max_whole_history_events':max_events,'new_original_bank_hashes':None,'new_executable_sha256':None,
        'start':'actual newly replayed/verified one-delay checkpoint; never an expectation-loaded execution state',
        'stop':'each CPU parked immediately after its exact recorded protocol caller-frame return; no caller continuation executed',
        'setup_scope':'future approval must cover one accepted delay in actual setup plus eight additional requests per continuation; no approval follows from this metadata',
        'historical_oracle_identity_proved':False,'conditions':['WRAM mode 3','masked System post-copy entry','384 omitted-copy bytes opaque','retained nonempty IPC state',
          'logical scheduler time, not DS timing','IvalicePortDelayV1 no guest RAM/IPC writes, unspecified outputs unavailable','local park-at-return checkpoint policy'],
        'admission_gates':['review and explicit owner approval of whole bounded protocol/setup replay','fresh complete before/after source inventory and every private input binding',
          'fresh original bank generation/byte/mode/static-CPU validation and executable identities','actual producer/prefix/one-delay handoff checks with no expected-state reset',
          'full state/frames/memory/permissions/events/time comparisons and exact per-schedule bounds','fail closed on unavailable dependencies, new services or mappings; no fallback'],
        'later_dependencies':'caller continuations, interrupts/external actors and further game startup are outside this proposed stop'}
    stable()
    if any(digest(Path(p))!=h for p,h in inputs.items()):raise ValueError('evidence changed during proposal')
    out.mkdir(parents=True);(out/'protocol-proposal-private.json').write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({'prepared_only':True,'schedules':len(proposals),'additional_requests':8,'journal_capacity':journal_capacity,
        'max_history_events':max_events,'omitted_input_reads':opaque_input_reads,'original_execution':False}))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','saved-root','analysis','out'):p.add_argument('--'+n,type=Path,required=True)
    prepare(p.parse_args())
