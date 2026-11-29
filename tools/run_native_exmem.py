"""Read-only default verification; one externally reviewed immutable attempt."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
from reference_source_guard import capture
REPO=Path(__file__).resolve().parents[1]
ROOTS=('tools/prepare_native_exmem.py','tools/run_native_exmem.py',
       'tests/prepare_authored_exmem_cases.py','tests/test_exmem_proposal.py','tests/test_arm9_post_sync_result_review.py')
PYTHON_SNAPSHOT=capture(REPO,ROOTS) # Before semantic admission imports/reads.
from prepare_native_exmem import SNAPSHOT,SCOPE,APPROVED_READINESS,TRANSLATOR_SHA256,UPSTREAM_COMMIT,stable,Reads,read_input,private_json,verify_expectations,validate_rows,bank_config,generated_bank,strict_path,decode
from probe_arm9_function import abi_globals

FILES=frozenset({'expectations-private.json','banks-plan-private.json','native_delay_cases.c','native_protocol_cases.c',
                 'native_post_sync_cases.c','native_exmem_cases.c','bootstrap_namespace.h'})
MANIFEST_FIELDS=frozenset({'schema','profile','scope','source_snapshot','approved_readiness_sha256','bootstrap','checkpoint',
    'legacy_cases','banks','bank_specs','bank_files','inputs','upstream_headers','files','original_execution'})
PRIVATE_OPTIONS=('SYNC','DELAY','PROTOCOL','POST_SYNC','LEAF','MEMORY','PAIR','INIT','EXMEM')
FINAL='NATIVE_EXMEM_PASS conditional_schedules=48 old_checkpoint=141 total=149 original_scope=8'

def same(a,b):
    if type(a) is not type(b):return False
    if isinstance(a,dict):return set(a)==set(b) and all(same(a[k],b[k]) for k in a)
    if isinstance(a,list):return len(a)==len(b) and all(same(x,y) for x,y in zip(a,b))
    return a==b

def outcome_details(output,data):
    validate_rows(data['native_exmem_rows']);lines=output.splitlines();old={};new={};protocol={};delay={};sync={};footer=[]
    patterns={
      'old':r'NATIVE_EXMEM_OLD_CHECKPOINT_PASS case=(\d+) first=(\d+) quantum=(\d+) fixture=(\d+) steps=(\d+) history=(\d+) now=(\d+) deadline=(\d+) pending=(\d+)',
      'new':r'NATIVE_EXMEM_CASE_PASS case=(\d+) first=(\d+) quantum=(\d+) fixture=(\d+) steps=(\d+) cpu0=(\d+) cpu1=(\d+) io=(\d+) history=(\d+) now=(\d+) deadline=(\d+) pending=(\d+)',
      'protocol':r'NATIVE_PROTOCOL_CASE_PASS case=(\d+) first=(\d+) quantum=(\d+) steps=(\d+) events=(\d+)',
      'delay':r'NATIVE_DELAY_CASE_PASS case=(\d+) first=(\d+) quantum=(\d+) continued_steps=(\d+)',
      'sync':r'NATIVE_SYNC_CASE_PASS case=(\d+) order=(\d+) peer_steps=(\d+) host_steps=(\d+)'}
    tables={'old':old,'new':new,'protocol':protocol,'delay':delay,'sync':sync};positions={k:{} for k in tables}
    for i,line in enumerate(lines[:-1]):
        matched=False
        for kind,pattern in patterns.items():
            m=re.fullmatch(pattern,line)
            if not m:continue
            values=tuple(map(int,m.groups()));width=4 if kind in ('old','new') else 2 if kind=='sync' else 3
            key=values[:width]
            if key in tables[kind]:raise ValueError('duplicate native EXMEM stage key')
            tables[kind][key]=values[width:];positions[kind][key]=i;matched=True;break
        if not matched:
            m=re.fullmatch(r'(?:POST_INIT_PASS pending_frames=3 )+NATIVE_INIT_PASS LOADER_CONNECTED_PASS cases=2 checked_memory=1 strict_returns=1 compact_checkpoints=1 interpreter_linked=0',line)
            if not m:raise ValueError('unknown/malformed native EXMEM output')
            footer.append((i,line.count('POST_INIT_PASS')))
    wanted={(r['case'],r['first'],r['quantum'],'ABCD'.index(r['exmem_fixture'])) for r in data['native_exmem_rows']}
    twelve={(c,f,q) for c in (0,1) for f in (0,1) for q in (1,2,4)}
    if set(old)!=wanted or set(new)!=wanted or set(protocol)!=twelve or set(delay)!={(0,0,1),(1,0,1)} or set(sync)!={(0,0),(1,0)}:
        raise ValueError('complete unique native EXMEM matrices required')
    if len(lines)!=114 or not lines or lines[-1]!=FINAL or len(footer)!=1 or footer[0][0]!=len(lines)-2 or footer[0][1]!=data['native_exmem_bootstrap_regions']:
        raise ValueError('native EXMEM final/loader summary differs')
    for r in data['native_exmem_rows']:
        key=r['case'],r['first'],r['quantum'],'ABCD'.index(r['exmem_fixture']);before=r['before'];after=r['after']
        if old[key]!=(141,before['whole_history_events'],before['now'],before['pending']['deadline'],1) or new[key]!=(149,128,21,4,after['whole_history_events'],after['now'],after['pending']['deadline'],1):
            raise ValueError('native EXMEM exact state/count/time payload differs')
        p=positions
        if not p['delay'][key[0],0,1]<p['protocol'][key[:3]]<p['old'][key]<p['new'][key]<p['sync'][key[0],0]<footer[0][0] or p['new'][key]!=p['old'][key]+1:
            raise ValueError('native EXMEM stage/communication order differs')
    for r in data['protocol_reports']:
        key=r['case'],r['first'],r['quantum']
        if protocol[key]!=(len(r['retired']),data['prefix_counts'][r['case']]+len(r['events'])):raise ValueError('protocol payload differs')
    for r in data['setup_reports']:
        if (r['first'],r['quantum'])==(0,1) and delay[r['case'],0,1]!=(len(r['retired']),):raise ValueError('canonical delay payload differs')
    for c in (0,1):
        reports=[r for r in data['protocol_reports'] if r['case']==c];last=reports[-1]
        starts=next(r['start_accounting'] for r in data['post_sync_proposal']['schedules'] if (r['case'],r['first'],r['quantum'])==(c,last['first'],last['quantum']))
        if sync[c,0]!=(starts['cpu_steps'][1],starts['cpu_steps'][0]):raise ValueError('actual parent return summary differs')
    return {name:[list(k+v) for k,v in sorted(table.items())] for name,table in tables.items()}

def successful(output,code,timed_out,unchanged,data):
    if type(code) is not int or code!=0 or timed_out is not False or unchanged is not True:return False
    try:outcome_details(output,data)
    except (ValueError,KeyError,TypeError,IndexError):return False
    return True

def verify(args,approved_sha=APPROVED_READINESS,translator_sha=TRANSLATOR_SHA256):
    stable();reads=Reads(args.private_root,args.source);out=reads.private(args.experiment)
    m_path=out/'native-exmem-experiment-private.json';m_raw=read_input(reads,m_path);m=private_json(reads,m_path,hashlib.sha256(m_raw).hexdigest())
    if set(m)!=MANIFEST_FIELDS or m.get('original_execution') is not False or type(m.get('schema')) is not int or m['schema']!=1 or m.get('profile')!='native-exmem-48-v1' or not same(m.get('scope'),SCOPE) or m.get('source_snapshot')!=SNAPSHOT or m.get('approved_readiness_sha256')!=approved_sha or set(m['files'])!=FILES:
        raise ValueError('complete fresh EXMEM manifest/scope required')
    data=private_json(reads,out/'expectations-private.json',m['files']['expectations-private.json'])
    if Path(data['native_exmem_upstream']).resolve()!=Path(args.source).resolve():raise ValueError('upstream relationship differs')
    verify_expectations(REPO,data,args.private_root,approved_sha)
    old=data['native_exmem_old_manifest']
    for name in ('bootstrap','checkpoint','legacy_cases'):
        if m[name]!=old[name]:raise ValueError('retained compiled input relationship differs')
    if m['inputs']!=data['inputs'] or m['upstream_headers']!=old['upstream_headers'] or m['bank_specs']!=old['bank_specs'] or Path(m['banks']).resolve()!=out/'banks':
        raise ValueError('mandatory compiled inputs/bank relationships differ')
    for name in ('public_sources','reference_sources'):
        if name in m:raise ValueError('ambiguous alternate EXMEM source table')
    plan=private_json(reads,out/'banks-plan-private.json',m['files']['banks-plan-private.json'])
    if plan['expectations_sha256']!=m['files']['expectations-private.json'] or plan['banks']!=m['bank_specs'] or plan['files']!=m['bank_files'] or set(plan['files'])!=set(old['bank_files']):
        raise ValueError('bank/expectation/mandatory file relationship differs')
    identities={c:hashlib.sha256(json.dumps(v,separators=(',',':')).encode()).hexdigest() for c,v in plan['words'].items()}
    if plan.get('identity')!=identities or plan.get('site')!=data['site'] or plan.get('site_sha256')!=data['site_sha256']:raise ValueError('catalog/site identity relationship differs')
    translator=Path(args.source).resolve()/'recompiler/build-ivalice/nds_recompile.exe'
    if plan.get('generator')!={'path':str(translator),'sha256':translator_sha,'upstream':UPSTREAM_COMMIT}:raise ValueError('pinned generator certificate differs')
    read_input(reads,translator,translator_sha,'tool')
    # Catalog expectations come from the immutable approved old plan + eight
    # image-backed words, not from a self-consistent new bank table.
    original=Path(data['native_exmem_old_experiment']);oldplan=private_json(reads,original/'banks-plan-private.json',data['inputs'][str((original/'banks-plan-private.json').resolve())])
    words=json.loads(json.dumps(oldplan['words']));extra=json.loads(json.dumps(oldplan['extra']));edges={c:set(map(tuple,v)) for c,v in oldplan['edges'].items()}
    pc=data['native_exmem_rows'][0]['before']['cpu'][0]['pc'];images=[Path(n) for n in data['inputs'] if Path(n).name=='main-image-private.bin']
    if len(images)!=1:raise ValueError('one approved main ARM9 source required')
    image=read_input(reads,images[0],data['inputs'][str(images[0])]);offset=pc-0x02000000;raw=image[offset:offset+36]
    if len(raw)!=36 or hashlib.sha256(raw[:32]).hexdigest()!=data['native_exmem_rows'][0]['proof']['prefix_sha256'] or hashlib.sha256(raw[32:]).hexdigest()!=data['native_exmem_rows'][0]['proof']['excluded_call_sha256']:raise ValueError('prefix/stop source relationship differs')
    catalog={p:list(v) for p,v in words['0']}
    if pc+32 in catalog:raise ValueError('following call must not be in the translated catalog')
    for j in range(8):
        p=pc+j*4;catalog[p]=[int.from_bytes(raw[j*4:j*4+4],'little'),0];extra['0'].pop(str(p),None);edges['0'].add((p,p+4))
    words['0']=[[p,v] for p,v in sorted(catalog.items())];extra['0'][str(pc+32)]=[int.from_bytes(raw[32:],'little'),0]
    if not same(plan['words'],words) or not same(plan['extra'],extra) or plan['edges']!={c:[list(e) for e in sorted(v)] for c,v in edges.items()}:
        raise ValueError('fresh catalog expands or changes approved code/data/modes')
    coverage={0:set(),1:set()}
    for spec in m['bank_specs']:
        name=spec['name'];c=spec['cpu']
        if type(c) is not int or c not in (0,1) or not re.fullmatch('[a-z0-9_]+',name):raise ValueError('static CPU/bank name differs')
        required={name+s for s in ('.c','.h','_dispatch.c','_identity.c','.bin','.toml','-translation-private.log')}
        if not required<=set(m['bank_files']) or m['bank_files'][name+'.bin']!=old['bank_files'][name+'.bin']:raise ValueError('bank source image/mandatory identity missing')
        base,cpu,entries=bank_config(read_input(reads,out/'banks'/(name+'.toml'),m['bank_files'][name+'.toml']))
        catalog=dict((p,tuple(v)) for p,v in plan['words'][str(c)])
        if cpu!=c or coverage[c]&set(entries) or any(p not in catalog or catalog[p][1]!=t for p,t in entries.items()):raise ValueError('bank static CPU/entry coverage differs')
        coverage[c].update(entries);selected={p:catalog[p] for p in entries}
        image=read_input(reads,out/'banks'/(name+'.bin'),m['bank_files'][name+'.bin'])
        for p,(word,t) in selected.items():
            n=2 if t else 4
            if not 0<=p-base<=len(image)-n or image[p-base:p-base+n]!=word.to_bytes(n,'little'):raise ValueError('runtime code bytes/source mapping differ')
        generated_bank(read_input(reads,out/'banks'/(name+'.c'),m['bank_files'][name+'.c']).decode(),read_input(reads,out/'banks'/(name+'_dispatch.c'),m['bank_files'][name+'_dispatch.c']).decode(),selected)
        identity=read_input(reads,out/'banks'/(name+'_identity.c'),m['bank_files'][name+'_identity.c']).decode().replace('\r\n','\n')
        if identity!='#include "runtime_arm.h"\nunsigned %s_static_cpu(void){return NDS_STATIC_CPU;}\n'%name:raise ValueError('compiled static CPU identity differs')
    if any(coverage[c]!={p for p,v in plan['words'][str(c)]} for c in (0,1)):raise ValueError('whole bank instruction coverage differs')
    for n,h in m['inputs'].items():read_input(reads,n,h)
    for folder,files in ((out,m['files']),(out/'banks',m['bank_files'])):
        for n,h in files.items():
            if Path(n).name!=n or n in ('.','..'):raise ValueError('artifact name escapes')
            read_input(reads,folder/n,h)
    for n,h in m['upstream_headers'].items():read_input(reads,n,h,'header')
    # Independently required original bootstrap/case identities cannot disappear.
    for path in [Path(m['bootstrap'])/n for n in ('native_arm9_init.c','native_arm9_init_dispatch.c','probe_config.h','abi_globals.inc')]+[Path(m['legacy_cases'])]:
        if str(path.resolve()) not in m['inputs']:raise ValueError('mandatory compiled bootstrap/legacy identity missing')
    build=private_json(reads,out/'build-record-private.json')
    if build.get('manifest_sha256')!=hashlib.sha256(m_raw).hexdigest() or build.get('source_snapshot')!=SNAPSHOT or type(build.get('configure_exit')) is not int or build['configure_exit']!=0 or type(build.get('build_exit')) is not int or build['build_exit']!=0 or build.get('target')!='native_exmem_test' or build.get('jobs')!=2:
        raise ValueError('successful bounded build identity absent')
    read_input(reads,out/'configure-private.log',build['configure_log_sha256']);read_input(reads,out/'build-private.log',build['build_log_sha256'])
    candidates=[out/'cmake-build/Release/native_exmem_test.exe',out/'cmake-build/native_exmem_test'];found=[reads.private(p) for p in candidates if reads.private(p).is_file()]
    if len(found)!=1:raise ValueError('exactly one private EXMEM executable required')
    exe=found[0];read_input(reads,exe,build['executable_sha256'])
    cache=read_input(reads,out/'cmake-build/CMakeCache.txt',build['cache_sha256']).decode().replace('\\','/').replace('\r\n','\n')
    for option in PRIVATE_OPTIONS:
        expected=out.as_posix() if option=='EXMEM' else ''
        if 'IVALICE_PRIVATE_%s_DIR:PATH=%s\n'%(option,expected) not in cache:raise ValueError('exclusive private EXMEM target selection differs')
    includes=[]
    for folder in (out/'cmake-build').iterdir():
        reads.private(folder)
        if folder.name.startswith('authored-cpu-') and (folder/'abi_globals.inc').is_file():includes.append(folder/'abi_globals.inc')
    if len(includes)!=1:raise ValueError('one fresh compiled bridge ABI include required')
    header=Path(args.source)/'recompiler/armv4t/runtime_arm.h'
    if str(header.resolve()) not in m['upstream_headers']:raise ValueError('bridge ABI header identity missing')
    expected=abi_globals(read_input(reads,header,m['upstream_headers'][str(header.resolve())],'header').decode())
    if read_input(reads,includes[0]).decode().replace('\r\n','\n')!=expected:raise ValueError('compiled bridge ABI differs')
    reads.unchanged();stable()
    checked={n:v['sha256'] for n,v in reads.observed.items()}
    for n,h in {**SNAPSHOT['python']['sources'],**SNAPSHOT['support']}.items():checked[str((REPO/n).resolve())]=h
    return exe,checked,hashlib.sha256(m_raw).hexdigest(),data

def unchanged(checked):
    try:return all(hashlib.sha256(strict_path(n).read_bytes()).hexdigest()==h for n,h in checked.items())
    except (ValueError,OSError):return False

def create_json(path,record):
    with path.open('x',encoding='utf-8') as f:f.write(json.dumps(record,indent=2)+'\n')

def run(args,approved_sha=APPROVED_READINESS,translator_sha=TRANSLATOR_SHA256):
    exe,checked,mh,data=verify(args,approved_sha,translator_sha);out=Path(args.experiment);reads=Reads(args.private_root,args.source)
    admission=reads.private(out/'admission-frozen-private.json');seal=reads.private(out/'execution-seal-private.json');result=reads.private(out/'execution-result-private.json')
    admission_record={'schema':1,'checked':checked,'manifest_sha256':mh,'scope':SCOPE,'source_snapshot':SNAPSHOT,'original_execution':False,'approved_readiness_sha256':approved_sha}
    if args.run and (not isinstance(args.reviewed_admission_sha256,str) or not re.fullmatch('[0-9a-f]{64}',args.reviewed_admission_sha256)):
        raise ValueError('externally reviewed exact admission SHA-256 required before entry')
    admission_sha=None
    if admission.exists():
        # Hash checking and parsing consume exactly the same observed bytes.
        raw=read_input(reads,admission,args.reviewed_admission_sha256 if args.run else None)
        admission_sha=hashlib.sha256(raw).hexdigest()
        if not same(decode(raw),admission_record):raise ValueError('frozen admission differs')
    if args.freeze:
        if admission.exists() or seal.exists() or result.exists():raise ValueError('admission/attempt already exists; preserve it')
        create_json(admission,admission_record);print(json.dumps({'admission_frozen':True,'sha256':hashlib.sha256(admission.read_bytes()).hexdigest(),'original_execution':False}));return
    if not args.run:
        if seal.exists() or result.exists():
            if not seal.is_file() or not result.is_file():raise ValueError('incomplete retained EXMEM attempt')
            s=private_json(reads,seal);r=private_json(reads,result);log=read_input(reads,out/'native-execution-private.log',r['execution_log_sha256']).decode()
            if admission_sha is None:raise ValueError('retained reviewed admission required')
            expected=execution_record(checked,mh,admission_sha)
            result_fields={'exit_code','timed_out','inputs_unchanged','admission_unchanged','process_started','native_verified','execution_log_sha256','executable_sha256'}
            if not same(s,expected) or set(r)!=set(expected)|result_fields or not same({k:r[k] for k in expected},expected) or r.get('native_verified') is not True or r.get('admission_unchanged') is not True or r.get('process_started') is not True or r['executable_sha256']!=checked[str(exe)] or not successful(log,r['exit_code'],r['timed_out'],r['inputs_unchanged'],data):raise ValueError('saved EXMEM result/log/outcome differs')
        reads.unchanged()
        if not unchanged(checked):raise ValueError('verification identities changed')
        print(json.dumps({'verified_only':True,'checked_files':len(checked),'original_execution':False}));return
    if admission_sha is None:raise ValueError('reviewed admission required before entry')
    if seal.exists() or result.exists():raise ValueError('immutable EXMEM attempt already exists')
    # The admission cannot be in its own checked map. Keep its exact reviewed
    # identity alongside that map, including the last check before launch and
    # the post-process check. These observations are not filesystem locking.
    admission_identity={str(admission):admission_sha}
    if not unchanged(checked) or not unchanged(admission_identity):raise ValueError('pre-entry identities changed')
    record=execution_record(checked,mh,admission_sha)
    create_json(seal,record);timeout=False;started=False;code=None
    with (out/'native-execution-private.log').open('xb') as log:
        entry_package=unchanged(checked);entry_admission=unchanged(admission_identity)
        if entry_package and entry_admission:
            try:code=subprocess.run([str(exe)],cwd=out,stdout=log,stderr=subprocess.STDOUT,timeout=40).returncode;started=True
            except subprocess.TimeoutExpired:started=True;timeout=True
            except OSError:pass # Retain the sealed unsuccessful launch; never retry.
    raw=read_input(reads,out/'native-execution-private.log')
    post_package=unchanged(checked);post_admission=unchanged(admission_identity)
    try:stable();source_stable=True
    except (ValueError,OSError):source_stable=False
    admission_stable=entry_admission and post_admission
    unmodified=entry_package and post_package and admission_stable and source_stable
    passed=started and successful(raw.decode(errors='replace'),code,timeout,unmodified,data)
    record.update(exit_code=code,timed_out=timeout,inputs_unchanged=unmodified,admission_unchanged=admission_stable,process_started=started,native_verified=passed,
        execution_log_sha256=hashlib.sha256(raw).hexdigest(),executable_sha256=checked[str(exe)])
    create_json(result,record)
    print(json.dumps({'native_verified':passed,'exit_code':code,'timed_out':timeout,'inputs_unchanged':unmodified}))
    if not passed:raise SystemExit(1)

def execution_record(checked,manifest,admission):
    return {'schema':1,'checked':checked,'manifest_sha256':manifest,'scope':SCOPE,'source_snapshot':SNAPSHOT,'reviewed_admission_sha256':admission,
        'original_execution':True,'interpreter_linked':False,'game_booted':False,'actual_boot_state_proved':False,'historical_qualifications_preserved':True}

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','source','experiment'):p.add_argument('--'+n,type=Path,required=True)
    action=p.add_mutually_exclusive_group();action.add_argument('--freeze',action='store_true');action.add_argument('--run',action='store_true')
    p.add_argument('--reviewed-admission-sha256');run(p.parse_args())
