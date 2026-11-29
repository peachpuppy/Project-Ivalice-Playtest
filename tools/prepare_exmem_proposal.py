"""Static EXMEM-prefix readiness only. Never generates, builds or runs game code.

Eight whitelisted ARM forms are checked as symbolic definitions, not interpreted.
Saved native evidence is input, never an execution seed. All detailed output is private.
"""
import argparse
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import re
import struct
from reference_source_guard import capture

REPO=Path(__file__).resolve().parents[1]
ROOTS=('tools/prepare_exmem_proposal.py','tools/prepare_native_post_sync.py',
       'tools/run_native_post_sync.py','tools/audit_native_post_sync.py',
       'tools/prepare_authored_cpu_banks.py','tools/prepare_authored_port_delay.py',
       'tools/prepare_authored_exmem_stage.py','tools/prepare_authored_record_clear.py')
def source_snapshot():
    python=capture(REPO,ROOTS)
    names={'CMakeLists.txt','CMakePresets.json','tests/test_exmem_proposal.py','tests/test_arm9_post_sync_result_review.py',
           'tests/check_exmem_stage.py','tests/test_exmem_stage.py','tests/run_exmem_proposal_tests.py',
           '.gitattributes','tests/test_exmem_source_bindings.py','tests/fixtures/exmem-source-bindings-v1/README.md',
           'tests/check_record_clear.py','tests/test_record_clear.py','tests/RECORD_CLEAR_CASES.md'}
    for n in ('ivalice_native_schedule.c','ivalice_native_schedule.h','ivalice_native_segment.c','ivalice_native_segment.h'):
        names.add('tests/fixtures/exmem-source-bindings-v1/runtime/'+n+'.txt')
    for directory,patterns in (('runtime',('*.c','*.h')),('tests',('*.c','*.h','*.cpp','*.inc'))):
        for pattern in patterns:names.update(p.relative_to(REPO).as_posix() for p in (REPO/directory).glob(pattern))
    support={}
    for n in sorted(names):
        path=(REPO/n).resolve()
        try:path.relative_to(REPO)
        except ValueError:raise ValueError('public support source escapes repository')
        support[n]=hashlib.sha256(path.read_bytes()).hexdigest()
    return {'python':python,'support':support}
SNAPSHOT=source_snapshot() # Before importing the existing pure log validator.
from run_native_post_sync import outcome_details
from retained_post_sync_inventory import validate as validate_retained_inventories,PROFILE as RETAINED_PROFILE
from exmem_source_bindings import PINS as SOURCE_PINS,PROFILE as SOURCE_PROFILE,ARCHIVE_DIRECTORY,strict_path,validate_document

IMAGE_BASE=0x02000000
PHYSICAL=0x10000000
ADDRESS=0x04000204
PARAMETERS=(('A',0x0000,0x007f),('B',0xa093,0xa0e4),('C',0x4855,0x482a),('D',0xe8ff,0xe881))
HISTORICAL={'CMakeLists.txt','runtime/ivalice_native_context.c','runtime/ivalice_native_context.h',
    'runtime/ivalice_native_arm_bridge.c','runtime/ivalice_native_journal.c','runtime/ivalice_native_journal.h',
    'tools/prepare_authored_cpu_banks.py','tools/run_native_post_sync.py'}
FILES={'banks-plan-private.json','bootstrap_namespace.h','expectations-private.json','native-delay-experiment-private.json',
       'native_delay_cases.c','native_protocol_cases.c','native_post_sync_cases.c'}
LIMITS={'additional_steps_per_cpu':4096,'additional_turns':4096,'additional_logical_ticks':4096,
        'additional_requests':1,'world_batch':256,'journal_lifetime':512,'ipc_lifetime':512,'process_timeout_seconds':40}

def sha(data):return hashlib.sha256(data).hexdigest()
def stable():
    if source_snapshot()!=SNAPSHOT:raise ValueError('current proposal/support source closure changed')
def inside(path,root):
    try:path.relative_to(root);return True
    except ValueError:return False
def integer(v,low=0,high=0xffffffff):
    if type(v) is not int or not low<=v<=high:raise ValueError('invalid integer field')
    return v
def unique(pairs):
    result={}
    for k,v in pairs:
        if k in result:raise ValueError('duplicate JSON key')
        result[k]=v
    return result
def decode(raw):return json.loads(raw,object_pairs_hook=unique)

class Reads:
    def __init__(self,root,source):
        self.root=Path(root).resolve();self.source=Path(source).resolve();self.observed={};self.strict_paths=set();self.layouts={}
        if inside(self.root,REPO) or inside(self.source,REPO):raise ValueError('private/upstream roots must be outside repository')
    def private(self,path):
        p=Path(path).resolve()
        if inside(p,REPO) or not inside(p,self.root):raise ValueError('private path escapes scope or enters repository')
        return p
    def read(self,path,expected=None,kind='private',strict=False):
        p=strict_path(path) if strict else Path(path).resolve()
        if strict:self.strict_paths.add(str(p))
        if kind=='private':p=self.private(p)
        elif kind=='public':
            if not inside(p,REPO):raise ValueError('public source escapes repository')
        elif kind=='header':
            if p.suffix not in ('.h','.inc') or not any(inside(p,(self.source/n).resolve()) for n in ('recompiler/armv4t','external/arm-recomp-core/common')):
                raise ValueError('header escapes pinned public scope')
        else:raise ValueError('unsupported input category')
        raw=p.read_bytes();h=sha(raw)
        if expected is not None and (not isinstance(expected,str) or not re.fullmatch('[0-9a-f]{64}',expected) or h!=expected):raise ValueError('captured input identity differs')
        if str(p) in self.observed and self.observed[str(p)]!={'sha256':h,'kind':kind}:raise ValueError('input changed between reads')
        self.observed[str(p)]={'sha256':h,'kind':kind};return raw
    def json(self,path,expected=None):return decode(self.read(path,expected))
    def layout(self,path,names):
        p=self.private(strict_path(path))
        if not p.is_dir() or {child.name for child in p.iterdir()}!=set(names):raise ValueError('source-binding archive layout differs')
        self.layouts[str(p)]=set(names)
    def unchanged(self):
        for p in self.strict_paths:strict_path(p)
        for p,names in list(self.layouts.items()):self.layout(p,names)
        for p,item in list(self.observed.items()):self.read(p,item['sha256'],item['kind'])
        for p in self.strict_paths:strict_path(p)
        for p,names in list(self.layouts.items()):self.layout(p,names)

def matrix(rows):
    wanted={(c,f,q) for c in (0,1) for f in (0,1) for q in (1,2,4)}
    keys=[(integer(r['case'],0,1),integer(r['first'],0,1),integer(r['quantum'],1,4)) for r in rows]
    if len(keys)!=12 or set(keys)!=wanted:raise ValueError('complete unique twelve-schedule matrix required')

def prefix_proof(raw,initial):
    """Prove a fixed straight-line grammar and return symbolic register definitions.
    No CPU step, branch simulation, instruction evaluator or hardware service.
    """
    if len(raw)!=36:raise ValueError('eight words plus excluded call marker required')
    words=struct.unpack('<9I',raw)
    if words[8]&0xff000000!=0xeb000000:raise ValueError('endpoint must be before unconditional direct call')
    if len(initial['registers'])!=16 or initial['flags']&63!=31 or initial['registers'][15]!=initial['pc']:
        raise ValueError('ARM System entry required')
    known={integer(r,0,15) for r in initial['known_registers']}
    if len(known)!=len(initial['known_registers']) or 15 not in known:raise ValueError('entry validity differs')
    expressions={r:('constant',integer(initial['registers'][r])) for r in known}
    roles=[];read_count=write_count=0;written=set()
    for index,w in enumerate(words[:8]):
        if w>>28!=14:raise ValueError('conditional/unsupported prefix form')
        rn=(w>>16)&15;rd=(w>>12)&15
        if rd>=13:raise ValueError('stack/link/PC destination forbidden')
        if w&0x0e0000f0==0x000000b0:
            if rn>=13 or not w&(1<<24) or not w&(1<<22) or w&(1<<21) or (w&15) or (w&0xf00):
                raise ValueError('unsupported halfword address/writeback')
            if expressions.get(rn)!=('constant',ADDRESS):raise ValueError('EXMEM address not independently known')
            if w&(1<<20):
                if read_count!=write_count or read_count>=2:raise ValueError('read order differs')
                expressions[rd]=('read',read_count);roles.append(('read',index,rd));read_count+=1;written.add(rd)
            else:
                if read_count!=write_count+1 or write_count>=2 or expressions.get(rd)!=('or',('read',write_count),(0x800,0x80)[write_count]):
                    raise ValueError('ownership store definition/order differs')
                roles.append(('write',index,rd));write_count+=1
        elif w&0x0e100000==0x02000000:
            imm=w&255;rotate=((w>>8)&15)*2
            immediate=((imm>>rotate)|(imm<<(32-rotate)))&0xffffffff if rotate else imm
            opcode=(w>>21)&15
            if opcode==12:
                if rn>=13 or rn not in expressions or immediate not in (0x800,0x80):raise ValueError('unsupported OR dependency')
                expressions[rd]=('or',expressions[rn],immediate);roles.append(('or',index,rd));written.add(rd)
            elif opcode==13 and rn==0:
                expressions[rd]=('constant',immediate);roles.append(('constant',index,rd));written.add(rd)
            else:raise ValueError('unsupported immediate definition')
        else:raise ValueError('unsupported prefix instruction/service')
    kinds=[x[0] for x in roles]
    if [kinds[i] for i in (0,4,5,6,7)]!=['read','write','read','or','write'] or sorted(kinds[1:4])!=['constant','constant','or'] or (read_count,write_count)!=(2,2):
        raise ValueError('eight-instruction ownership grammar differs')
    return {'roles':[list(x) for x in roles],'definitions':{str(r):expressions[r] for r in sorted(written)},
            'new_known_registers':sorted(known|written),'prefix_sha256':sha(raw[:32]),'excluded_call_sha256':sha(raw[32:])}

def field_value(expr,view):
    # Evaluate already proved symbolic definitions, not original instructions.
    if expr[0]=='constant':return expr[1]
    if expr[0]=='read':return view if expr[1]==0 else view|0x0800
    if expr[0]=='or':return field_value(expr[1],view)|expr[2]
    raise ValueError('unsupported symbolic definition')

def schedule_state(row,extra):
    next_cpu=row['first'];remaining=0;blocked=False;q=row['quantum'];start=row['start_accounting']['now']
    retirements=row['retired']+[[0,row['stop_instruction']['pc']+4*i] for i in range(extra)]
    if len(retirements)!=141+extra or any(c!=0 for c,_ in retirements[:45]):raise ValueError('accepted retirement extent differs')
    for index,(c,_) in enumerate(retirements[45:],45):
        if next_cpu==1 and blocked:next_cpu=0;remaining=0
        if c!=next_cpu:raise ValueError('retained scheduler ordering differs')
        if start+index==row['endpoint']['pending']['entered_at']:
            if c!=1 or blocked:raise ValueError('pending begin ordering differs')
            blocked=True
        if not remaining:remaining=q
        remaining-=1
        if not remaining:next_cpu=c^1
    if not blocked:raise ValueError('pending request missing')
    if next_cpu==1:next_cpu=0;remaining=0
    return {'next_cpu':next_cpu,'remaining':remaining,'quantum':[q,q]}

def derive(row,raw,fixture):
    label,a,b=fixture
    if (a|b)&0x1700 or a&0xff80!=b&0xff80:raise ValueError('incoherent complete EXMEM parameters')
    old=row['endpoint'];start=row['start_accounting'];pending=old['pending'];pc=row['stop_instruction']['pc']
    if set(row['limits'])!=set(LIMITS)|{'additional_delay_budget'} or row['limits']['additional_delay_budget']!=pending['input']:
        raise ValueError('existing delay cap/allowance differs')
    for k,v in LIMITS.items():
        if row['limits'].get(k)!=v:raise ValueError('existing bounds/profile changed')
    if old['now']!=start['now']+141 or row['additional_time']!=141 or old['turns']!=start['turns']+141:
        raise ValueError('retained absolute clock/turn relationship differs')
    if old['delay_used']!=start['delay_used']+pending['input'] or old['whole_history_events']!=start['history_events']+len(old['events']):
        raise ValueError('retained cumulative delay/history differs')
    if any(old['cpu_steps'][c]!=start['cpu_steps'][c]+sum(x[0]==c for x in row['retired']) or
           old['memory_ops'][c]!=start['memory_ops'][c]+row['additional_memory_ops'][c] for c in (0,1)):
        raise ValueError('retained CPU/memory accounting differs')
    if old['blocked']!=[False,True] or old['halted']!=[False,False] or old['port_pending_active'] is not True or pending['active'] is not True:
        raise ValueError('exact pending global endpoint required')
    if not old['now']+8<pending['deadline']<=start['now']+4096 or pending['deadline']!=pending['entered_at']+pending['input']:
        raise ValueError('pending request would complete or timing differs')
    if len(old['cpu'])!=2 or old['cpu'][0]['pc']!=pc or struct.unpack('<I',raw[:4])[0]!=row['stop_instruction']['raw']:
        raise ValueError('retained entry/word differs')
    peer=old['cpu'][1]
    if peer['pc']!=pending['request_pc'] or peer['pending']!=pending['frames'] or len(peer['pending'])!=pending['depth'] or peer['registers'][13]!=pending['sp'] or peer['registers'][14]!=pending['lr'] or peer['flags']&255!=pending['control']:
        raise ValueError('pending peer state/frame relationship differs')
    proof=prefix_proof(raw,old['cpu'][0]);after=deepcopy(old)
    after['now']+=8;after['turns']+=8;after['cpu_steps'][0]+=8;after['memory_ops'][0]+=4;after['whole_history_events']+=4
    if after['whole_history_events']>512 or after['now']>start['now']+4096 or after['turns']>start['turns']+4096:
        raise ValueError('existing lifetime/clock bounds exceeded')
    for c in (0,1):
        if after['cpu_steps'][c]>start['cpu_steps'][c]+4096 or after['memory_ops'][c]>start['memory_ops'][c]+4096:raise ValueError('existing CPU bounds exceeded')
    cpu=after['cpu'][0]
    for r,expr in proof['definitions'].items():cpu['registers'][int(r)]=field_value(expr,a)
    cpu['known_registers']=proof['new_known_registers'];cpu['registers'][15]=cpu['pc']=pc+32;cpu['steps']+=8
    values=[a,a|0x0800,a|0x0800,a|0x0880];events=[]
    for (kind,index,_),value in zip([x for x in proof['roles'] if x[0] in ('read','write')],values):
        events.append([5 if kind=='read' else 6,0,pc+4*index,ADDRESS,value,old['now']+index])
    after['events']+=events
    return {'case':row['case'],'first':row['first'],'quantum':row['quantum'],'exmem_fixture':label,
        'parameters':{'profile':1,'cartridge_idle':1,'view':[a,b],'physically_proved_boot_state':False},
        'before':deepcopy(old),'after':after,'scheduler_before':schedule_state(row,0),'scheduler_after':schedule_state(row,8),
        'proof':proof,'new_io_events':events,'final_exmem_views':[a|0x0880,b|0x0880],
        'additional_cpu_steps':[8,0],'additional_memory_ops':[4,0],'post_sync_total_steps':149,
        'pending_gap_before':pending['deadline']-old['now'],'pending_gap_after':pending['deadline']-after['now'],
        'post_sync_origin':deepcopy(start),'absolute_limits':{'time':start['now']+4096,'turns':start['turns']+4096,
            'cpu_steps':[v+4096 for v in start['cpu_steps']],'memory_ops':[v+4096 for v in start['memory_ops']],
            'arm7_delay_used':start['delay_used']+row['limits']['additional_delay_budget']},
        'unmodified_memory':deepcopy(row['final_memory']),'permission_patch':{'offset':pc-IMAGE_BASE,'size':32,'value':5},
        'limits':deepcopy(row['limits']),'new_requests':0,'completions':0,'idle_advancement':False,
        'following_call_executed':False,'expectation_seed_permitted':False,'prediction_executed':False}

def source_binding_request(reads,args):
    path=getattr(args,'source_bindings',None);expected=getattr(args,'source_bindings_sha256',None)
    if bool(path)!=bool(expected):raise ValueError('explicit source-binding path and SHA-256 required together')
    if path is None:return None
    path=reads.private(strict_path(path))
    if path.name!='historical-source-bindings-private.json':raise ValueError('source-binding document name differs')
    archives={n:reads.private(strict_path(path.parent/ARCHIVE_DIRECTORY/n)) for n in SOURCE_PINS}
    reads.layout(path.parent,{path.name,ARCHIVE_DIRECTORY})
    reads.layout(path.parent/ARCHIVE_DIRECTORY,{'runtime'})
    reads.layout(path.parent/ARCHIVE_DIRECTORY/'runtime',{Path(n).name for n in SOURCE_PINS})
    raw=reads.read(path,expected,strict=True);value=decode(raw);validate_document(value)
    return {'document':value,'path':str(path),'sha256':sha(raw),'archives':archives}

def resolve_source_bindings(reads,request,checked,manifest,data,preservation):
    if request is None:return {}
    mappings={}
    for n,(old,current) in SOURCE_PINS.items():
        if any(table.get(n)!=old for table in (manifest['public_sources'],data['public_sources'],preservation['sources'])) or checked.get(str((REPO/n).resolve()))!=old:
            raise ValueError('pinned historical source disagrees with retained original identity')
        if SNAPSHOT['support'].get(n)!=current:raise ValueError('reviewed current source binding is stale')
        reads.read(REPO/n,current,'public',strict=True)
        try:reads.read(request['archives'][n],old,strict=True)
        except OSError as e:raise ValueError('pinned historical source archive missing/unreadable') from e
        mappings[n]={'sha256':old,'current_sha256':current,'archive':str(request['archives'][n]),
            'resolution_profile':SOURCE_PROFILE,'archived_code_executed':False}
    return mappings

def retained(reads,args,source_request=None):
    out=reads.private(args.experiment);preservation=reads.private(args.preservation)
    p=reads.json(preservation/'preservation-private.json');assessment=reads.json(args.assessment)
    def original(name):
        path=out/name;expected=p['original_artifact_hashes'].get(str(path.resolve()))
        if expected is None:raise ValueError('original preservation binding missing')
        return reads.json(path,expected)
    seal=original('execution-seal-private.json');result=original('execution-result-private.json');manifest=original('native-post-sync-experiment-private.json')
    if assessment.get('strengthened_retained_outcome_verified') is not True or seal['checked']!=result['checked'] or seal['checked']!=assessment['original_checked_identities']:
        raise ValueError('accepted outcome/assessment maps disagree')
    if result.get('native_verified') is not True or type(result.get('exit_code')) is not int or result['exit_code']!=0 or result.get('timed_out') is not False or result.get('inputs_unchanged') is not True:
        raise ValueError('accepted outcome not successful')
    mh=sha(reads.read(out/'native-post-sync-experiment-private.json'))
    if seal['manifest_sha256']!=mh or result['manifest_sha256']!=mh or set(manifest['files'])!=FILES:raise ValueError('accepted mandatory manifest differs')
    data=reads.json(out/'expectations-private.json',manifest['files']['expectations-private.json'])
    validate_retained_inventories(manifest,data,seal,result,assessment,p,REPO)
    checked={str(Path(n).resolve()):h for n,h in seal['checked'].items()}
    if len(checked)!=len(seal['checked']):raise ValueError('duplicate normalized accepted identity')
    mandatory={str((out/n).resolve()):h for n,h in manifest['files'].items()}
    def require(n,h):
        n=str(Path(n).resolve())
        if n in mandatory and mandatory[n]!=h:raise ValueError('contradictory mandatory identity')
        mandatory[n]=h
    for directory,table in ((Path(manifest['banks']),manifest['bank_files']),):
        for n,h in table.items():
            if Path(n).name!=n or n in ('.','..'):raise ValueError('bank child escapes directory')
            require(directory/n,h)
    for table in ('inputs','upstream_headers'):
        for n,h in manifest[table].items():require(n,h)
    require(out/'native-post-sync-experiment-private.json',mh)
    candidates=[out/'cmake-build/Release/native_post_sync_test.exe',out/'cmake-build/native_post_sync_test']
    found=[reads.private(n) for n in candidates if reads.private(n).is_file()]
    if len(found)!=1 or result.get('executable_sha256')!=checked.get(str(found[0])):raise ValueError('accepted executable identity absent')
    require(found[0],result['executable_sha256'])
    for table in (manifest['public_sources'],manifest['reference_sources'],seal['runner_snapshot']['sources']):
        for n,h in table.items():require(REPO/n,h)
    if any(checked.get(n)!=h for n,h in mandatory.items()):raise ValueError('mandatory accepted identity omitted')
    resolutions=resolve_source_bindings(reads,source_request,checked,manifest,data,p)
    exceptions={};headers={str(Path(n).resolve()) for n in manifest['upstream_headers']}
    for n,h in checked.items():
        path=Path(n)
        if inside(path,REPO):
            name=path.relative_to(REPO).as_posix()
            if name not in SNAPSHOT['python']['sources'] and name not in SNAPSHOT['support']:
                raise ValueError('accepted public identity outside current source inventory')
            raw=reads.read(path,kind='public')
            if sha(raw)!=h:
                if name in resolutions:
                    if resolutions[name]['sha256']!=h:raise ValueError('four-source original binding differs')
                    exceptions[name]=resolutions[name]
                else:
                    if name not in HISTORICAL or p['sources'].get(name)!=h:raise ValueError('unapproved historical source exception')
                    selected=preservation/'public-sources'/name;reads.read(selected,h)
                    exceptions[name]={'sha256':h,'archive':str(reads.private(selected)),'archived_code_executed':False}
        elif n in headers:reads.read(path,h,'header')
        else:reads.read(path,h)
    if any(manifest[k]!=data[k] for k in ('public_sources','reference_sources','reference_provenance','bounds','approved_proposal_sha256')):raise ValueError('accepted expectation/manifest binding differs')
    if any(manifest['inputs'].get(n)!=h for n,h in data['inputs'].items()):raise ValueError('accepted expectation input omitted')
    log=out/'native-execution-private.log';lh=p['original_artifact_hashes'].get(str(log.resolve()))
    if lh is None or assessment['outcome']['execution_log_sha256']!=lh:raise ValueError('legacy log binding absent')
    outcome_details(reads.read(log,lh).decode(),data)
    if data['post_sync_proposal']['EXMEMCNT_crossing_authorized'] is not False:raise ValueError('accepted endpoint scope differs')
    history={'original_checked_count':len(checked),'historical_source_exceptions':exceptions,
        'retained_inventory_profile':RETAINED_PROFILE,'complete_historical_keysets_checked':True,
        'historical_log_binding':'retrospective earlier-post-run binding; not execution-time signature',
        'historical_oracle_and_read_time_link_qualifications_preserved':True,'private_result_independently_reviewed':False}
    if source_request is not None:
        if not set(SOURCE_PINS)<=set(exceptions):raise ValueError('four-source resolution coverage differs')
        history['explicit_source_resolution']={'profile':SOURCE_PROFILE,'document':source_request['document'],
            'document_path':source_request['path'],'document_sha256':source_request['sha256'],
            'mappings':resolutions,'current_sources_are_old_execution_identity':False}
    return data,history

def readiness(args):
    stable();reads=Reads(args.private_root,args.source)
    for n in (args.experiment,args.preservation,args.assessment,args.out):reads.private(n)
    if reads.private(args.out).parent!=reads.private(args.experiment).parent:raise ValueError('fresh sibling proposal directory required')
    source_request=source_binding_request(reads,args)
    data,history=retained(reads,args,source_request);rows=data['post_sync_proposal']['schedules'];matrix(rows)
    if data['bounds']!={'additional':4096,'requests':1,'process_timeout_seconds':40}:raise ValueError('accepted finite bounds differ')
    inputs={str(Path(n).resolve()):h for n,h in data['inputs'].items()}
    images=[Path(n) for n in inputs if Path(n).name=='main-image-private.bin']
    if len(images)!=1:raise ValueError('one approved main ARM9 image required')
    image=reads.read(images[0],inputs[str(images[0])]);schedules=[]
    for row in rows:
        case=integer(row['case'],0,1);pc=integer(row['stop_instruction']['pc']);offset=pc-IMAGE_BASE
        if offset<0 or offset&3 or offset+36>len(image):raise ValueError('prefix leaves approved main image')
        raw=image[offset:offset+36]
        snapshots=[]
        for suffix in ('bytes','state'):
            path=Path(data['checkpoint'])/('case%d-final-%s.bin'%(case,suffix));h=inputs.get(str(path.resolve()))
            if h is None:raise ValueError('accepted snapshot identity absent')
            snapshots.append(reads.read(path,h))
        if len(snapshots[0])!=len(snapshots[1]) or snapshots[0][offset:offset+36]!=raw or snapshots[1][offset:offset+36]!=b'\1'*36:
            raise ValueError('live prefix/call byte provenance not established')
        # Only inspect already recorded write ranges; no CPU/reference evaluation.
        for report in data['setup_reports']+data['reports']:
            if report['case']!=case:continue
            for e in report['trace']:
                if e['kind'] not in ('write','opaque_stack_write'):continue
                a=integer(e['physical_address']);n=integer(e['width'],1,4)
                if a<PHYSICAL+offset+36 and PHYSICAL+offset<a+n:raise ValueError('later accepted write overlaps prefix/call provenance')
        if row['stop_instruction']['executed'] is not False:raise ValueError('old stop was not unexecuted')
        for fixture in PARAMETERS:schedules.append(derive(row,raw,fixture))
    sources=dict(SNAPSHOT['python']['sources'],**SNAPSHOT['support'])
    record={'schema':1,'status':'PREPARATION_ONLY_REQUIRES_PUBLIC_REVIEW_AND_SEPARATE_OWNER_DECISION',
        'original_generation_build_execution':False,'original_crossing_authorized':False,'case_count':48,'schedules':schedules,
        'current_source_snapshot':SNAPSHOT,'source_preservation':{'directory':'public-sources','files':sources,'archived_code_executed':False},
        'historical_evidence':history,'captured_inputs':deepcopy(reads.observed),
        'endpoint':'global pre-dispatch stop before following direct call; peer request remains pending',
        'continuity':'replay actual verified setup; EXMEM disabled until checked old141 checkpoint; initialize only EXMEM; no expected-state seeding',
        'integration':'new opt-in whole149 segment, keep old141 comparison inline and final drain; existing old target/acceptance unchanged',
        'banks':'not generated; fresh full source/bank/executable admission and authored handoff/global-stop checks remain gates',
        'boot_state_proved':False,'new_Linux_execution':False}
    reads.unchanged();stable()
    return record

def prepare(args):
    stable();destination=Reads(args.private_root,args.source).private(args.out)
    if destination.exists():raise ValueError('fresh private proposal directory required')
    record=readiness(args)
    reads=Reads(args.private_root,args.source)
    blobs={n:reads.read(REPO/n,h,'public') for n,h in record['source_preservation']['files'].items()}
    historical={};binding_blob=None;resolution=record['historical_evidence'].get('explicit_source_resolution')
    if resolution is not None:
        binding_blob=reads.read(resolution['document_path'],resolution['document_sha256'],strict=True)
        historical={n:reads.read(value['archive'],value['sha256'],strict=True) for n,value in resolution['mappings'].items()}
    stable()
    destination.mkdir(parents=True)
    for n,raw in blobs.items():
        path=reads.private(destination/'public-sources'/n);path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(raw)
    if binding_blob is not None:
        reads.private(destination/'historical-source-bindings-private.json').write_bytes(binding_blob)
        for n,raw in historical.items():
            path=reads.private(destination/ARCHIVE_DIRECTORY/n);path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(raw)
    reads.unchanged();stable();path=reads.private(destination/'exmem-proposal-private.json')
    blob=(json.dumps(record,indent=2)+'\n').encode();path.write_bytes(blob)
    identity={'proposal_sha256':sha(blob),'case_count':48,'original_execution_authorized':False}
    reads.private(destination/'exmem-proposal-identity-private.json').write_text(json.dumps(identity,indent=2)+'\n')
    print(json.dumps({'prepared_only':True,'cases':48,'inherited_identities':record['historical_evidence']['original_checked_count'],
        'historical_source_exceptions':len(record['historical_evidence']['historical_source_exceptions']),'original_execution':False}))
    return record

def verify(args,path,expected):
    stable();reads=Reads(args.private_root,args.source);saved=reads.json(path,expected)
    current=readiness(args)
    if json.dumps(saved,sort_keys=True)!=json.dumps(current,sort_keys=True):raise ValueError('saved proposal coverage/effects/scope/source differs')
    for n,h in saved['source_preservation']['files'].items():reads.read(Path(args.out)/'public-sources'/n,h)
    resolution=saved['historical_evidence'].get('explicit_source_resolution')
    if resolution is not None:
        reads.read(Path(args.out)/'historical-source-bindings-private.json',resolution['document_sha256'],strict=True)
        for n,value in resolution['mappings'].items():reads.read(Path(args.out)/ARCHIVE_DIRECTORY/n,value['sha256'],strict=True)
    reads.unchanged();stable()
    print(json.dumps({'proposal_verified':True,'cases':48,'original_execution':False}))
    return saved

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','source','experiment','preservation','assessment','out'):parser.add_argument('--'+name,type=Path,required=True)
    parser.add_argument('--source-bindings',type=Path);parser.add_argument('--source-bindings-sha256')
    parser.add_argument('--check',type=Path);parser.add_argument('--check-sha256');args=parser.parse_args()
    if bool(args.check)!=bool(args.check_sha256):parser.error('--check and --check-sha256 required together')
    if args.check:verify(args,args.check,args.check_sha256)
    else:prepare(args)
