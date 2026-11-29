"""Verify the fresh private post-sync target; explicit --run seals one attempt."""
import argparse
import hashlib
import json
import re
from pathlib import Path
import subprocess
from reference_source_guard import capture
REPO=Path(__file__).resolve().parents[1]
ROOTS=('tools/run_native_post_sync.py',)
SNAPSHOT=capture(REPO,ROOTS) # BEFORE importing local admission or reading inputs.
from prepare_native_post_sync import PUBLIC,verify_record
from prepare_native_protocol import PUBLIC_NATIVE,public_item
from prepare_post_sync_proposal import bound_read,captured_private
from prepare_native_delay import private_item,private_digest,external_item
from run_native_protocol import artifact_requirements,bind_relationships,bridge_include,absolute,checked_unchanged
from probe_arm9_translation import digest,inside
from probe_arm9_function import abi_globals

def stable():
    if capture(REPO,ROOTS)!=SNAPSHOT:raise ValueError('runner source/import closure changed')

def abi_matches(raw,expected):
    # The compiled file keeps its exact byte hash; generated declarations may
    # use Windows CRLF while the declaration generator returns LF.
    return raw.decode().replace('\r\n','\n')==expected

def verify(args):
    stable();out=private_item(args.private_root,args.experiment);scope=args.private_root
    path=out/'native-post-sync-experiment-private.json';blob,manifest_h=captured_private(scope,path);m=json.loads(blob)
    if set(m['public_sources'])!=set(PUBLIC):raise ValueError('complete post-sync native inventory required')
    if 'native_post_sync_cases.c' not in m['files']:raise ValueError('post-sync cases identity absent')
    narrowed=dict(m,public_sources={n:m['public_sources'][n] for n in PUBLIC_NATIVE})
    required=artifact_requirements(out,narrowed,scope,args.source)
    checked={}
    def add(p,h,kind):
        if kind=='public':p=public_item(p);value=digest(p)
        elif kind=='external':p=external_item(args.source,Path(p));value=digest(p)
        else:p=private_item(scope,p);value=private_digest(scope,p)
        name=str(absolute(p))
        if name in checked and checked[name]!=h:raise ValueError('conflicting checked identities')
        if value!=h:raise ValueError('frozen post-sync artifact changed')
        checked[name]=h
    for table in ('public_sources','reference_sources'):
        for n,h in m[table].items():add(n,h,'public')
    for n,h in SNAPSHOT['sources'].items():add(n,h,'public')
    for n,h in m['inputs'].items():add(n,h,'private')
    for directory,files in ((out,m['files']),(Path(m['banks']),m['bank_files'])):
        for n,h in files.items():
            if Path(n).name!=n or n in ('.','..'):raise ValueError('artifact name escapes directory')
            add(directory/n,h,'private')
    for n,h in m['upstream_headers'].items():add(n,h,'external')
    if not all(checked.get(str(p))==h for p,h in required.items()):raise ValueError('mandatory artifact omitted')
    file_inputs={str(absolute(out/n)):h for n,h in m['files'].items()}
    data=bound_read(scope,out/'expectations-private.json',file_inputs);verify_record(REPO,data,scope)
    bind_relationships(out,m,data,scope)
    if m['approved_proposal_sha256']!=data['approved_proposal_sha256'] or data['post_sync_proposal']['EXMEMCNT_crossing_authorized']:
        raise ValueError('approved pre-EXMEMCNT scope differs')
    candidates=[private_item(scope,out/'cmake-build/Release/native_post_sync_test.exe'),private_item(scope,out/'cmake-build/native_post_sync_test')]
    found=[p for p in candidates if p.is_file()]
    if len(found)!=1:raise ValueError('exactly one fresh executable required')
    exe=found[0];add(exe,private_digest(scope,exe),'private')
    include=bridge_include(out,scope)
    raw,h=captured_private(scope,include)
    if not abi_matches(raw,abi_globals(external_item(args.source,args.source/'recompiler/armv4t/runtime_arm.h').read_text())):raise ValueError('bridge ABI differs')
    add(include,h,'private')
    cache=private_item(scope,out/'cmake-build/CMakeCache.txt').read_text().replace('\\','/')
    if 'IVALICE_PRIVATE_POST_SYNC_DIR:PATH='+out.resolve().as_posix()+'\n' not in cache:raise ValueError('post-sync target selection differs')
    for option in ('SYNC','DELAY','PROTOCOL','LEAF','MEMORY','PAIR','INIT'):
        if 'IVALICE_PRIVATE_%s_DIR:PATH=\n'%option not in cache:raise ValueError('another private target selected')
    add(path,manifest_h,'private');stable()
    if not checked_unchanged(checked,args):raise ValueError('inputs changed during verification')
    return exe,checked,manifest_h

def outcome_details(output,data=None):
    """Require unique exact stage keys, paired ordering and bounded payloads."""
    patterns={
        'delay':('NATIVE_DELAY_CASE_PASS',r'NATIVE_DELAY_CASE_PASS case=(\d+) first=(\d+) quantum=(\d+) continued_steps=(\d+)'),
        'protocol':('NATIVE_PROTOCOL_CASE_PASS',r'NATIVE_PROTOCOL_CASE_PASS case=(\d+) first=(\d+) quantum=(\d+) steps=(\d+) events=(\d+)'),
        'post':('NATIVE_POST_SYNC_CASE_PASS',r'NATIVE_POST_SYNC_CASE_PASS case=(\d+) first=(\d+) quantum=(\d+) steps=(\d+) history=(\d+) pending=(\d+)')}
    lines=output.splitlines();rows={};positions={}
    matrix={(c,f,q) for c in (0,1) for f in (0,1) for q in (1,2,4)}
    for stage,(prefix,pattern) in patterns.items():
        rows[stage]={};positions[stage]={}
        for index,line in enumerate(lines):
            if not line.startswith(prefix):continue
            match=re.fullmatch(pattern,line)
            if not match:raise ValueError('malformed execution stage marker')
            values=tuple(map(int,match.groups()));key=values[:3]
            if key in rows[stage]:raise ValueError('duplicate execution schedule key')
            rows[stage][key]=values[3:];positions[stage][key]=index
        expected={(c,0,1) for c in (0,1)} if stage=='delay' else matrix
        if set(rows[stage])!=expected:raise ValueError('missing or unexpected execution schedule key')
    final='NATIVE_POST_SYNC_PASS conditional_schedules=12'
    if not lines or lines[-1]!=final or sum(l.startswith('NATIVE_POST_SYNC_PASS') for l in lines)!=1:
        raise ValueError('complete final execution marker absent or repeated')
    for key in matrix:
        p=rows['post'][key];s=rows['protocol'][key]
        if p[0]!=141 or p[2]!=1 or not 426<=p[1]<=428 or not 2040<=s[0]<=2056 or not 408<=s[1]<=410 or p[1]!=s[1]+18:
            raise ValueError('execution stage payload differs')
        if not positions['delay'][key[0],0,1]<positions['protocol'][key]<positions['post'][key]<len(lines)-1:
            raise ValueError('execution stage order differs')
    if any(v!=(300,) for v in rows['delay'].values()):raise ValueError('canonical setup count differs')
    if data is not None:
        for r in data['post_sync_proposal']['schedules']:
            key=r['case'],r['first'],r['quantum']
            if rows['post'][key]!=(len(r['retired']),r['endpoint']['whole_history_events'],1):raise ValueError('post-sync log differs from frozen expectations')
        for r in data['protocol_reports']:
            key=r['case'],r['first'],r['quantum']
            if rows['protocol'][key]!=(len(r['retired']),data['prefix_counts'][r['case']]+len(r['events'])):raise ValueError('protocol log differs from frozen expectations')
        for r in data['setup_reports']:
            if (r['first'],r['quantum'])==(0,1) and rows['delay'][r['case'],0,1]!=(len(r['retired']),):raise ValueError('setup log differs from frozen expectations')
    return {stage:[list(k+v) for k,v in sorted(values.items())] for stage,values in rows.items()}

def successful(output,code,timeout,unchanged,data=None):
    if type(code) is not int or code!=0 or timeout is not False or unchanged is not True:return False
    try:outcome_details(output,data)
    except (ValueError,KeyError,TypeError):return False
    return True

def assess_saved_outcome(scope,out,seal,result,checked,manifest_h,exe,legacy_log_sha256=None):
    """Read-only success assessment; legacy log binding is explicitly external."""
    if result.get('native_verified') is not True or seal['checked']!=checked or result['checked']!=checked or seal['manifest_sha256']!=manifest_h or result['manifest_sha256']!=manifest_h or result['executable_sha256']!=checked[str(absolute(exe))]:
        raise ValueError('retained original attempt differs')
    if type(result.get('exit_code')) is not int or result['exit_code']!=0 or result.get('timed_out') is not False or result.get('inputs_unchanged') is not True:
        raise ValueError('retained execution outcome was not successful')
    recorded=result.get('execution_log_sha256')
    if result.get('outcome_schema')==1 and seal.get('outcome_schema')==1:
        if not isinstance(recorded,str) or not re.fullmatch('[0-9a-f]{64}',recorded):raise ValueError('saved log identity absent')
    elif 'outcome_schema' not in result and 'outcome_schema' not in seal and legacy_log_sha256 is not None:
        recorded=legacy_log_sha256
    else:raise ValueError('legacy saved outcome requires a separate explicit assessment')
    path=private_item(scope,out/'native-execution-private.log');raw,h=captured_private(scope,path)
    if h!=recorded:raise ValueError('captured execution log identity differs')
    data=bound_read(scope,out/'expectations-private.json',checked)
    details=outcome_details(raw.decode(),data)
    if private_digest(scope,path)!=h:raise ValueError('execution log changed during assessment')
    return {'execution_log_sha256':h,'log_identity_in_original_result':result.get('outcome_schema')==1,
        'external_legacy_log_identity_used':result.get('outcome_schema') is None,'stage_matrices':details}

def run(args):
    exe,checked,manifest_h=verify(args);out=args.experiment;scope=args.private_root
    seal=private_item(scope,out/'execution-seal-private.json');result=private_item(scope,out/'execution-result-private.json')
    if not args.run:
        if seal.exists() or result.exists():
            if not seal.is_file() or not result.is_file():raise ValueError('incomplete historical attempt')
            s,h=captured_private(scope,seal);r,rh=captured_private(scope,result);s=json.loads(s);r=json.loads(r)
            assess_saved_outcome(scope,out,s,r,checked,manifest_h,exe)
            if private_digest(scope,seal)!=h or private_digest(scope,result)!=rh or not checked_unchanged(checked,args):raise ValueError('retained assessment inputs changed')
        stable()
        print(json.dumps({'inputs_verified':True,'checked_files':len(checked),'original_execution':False}));return
    if seal.exists() or result.exists():raise ValueError('attempt already exists; preserve it')
    record={'checked':checked,'manifest_sha256':manifest_h,'runner_snapshot':SNAPSHOT,'outcome_schema':1,
        'platform':'Windows x86-64' if exe.suffix=='.exe' else 'local POSIX','execution_limit_seconds':40,
        'original_execution':True,'interpreter_linked':False,'game_booted':False,'historical_oracle_identity_proved':False,
        'actual_boot_order_proved':False,'BIOS_equivalence_proved':False,'EXMEMCNT_crossing':False}
    private_item(scope,seal).write_text(json.dumps(record,indent=2)+'\n');timeout=False
    with private_item(scope,out/'native-execution-private.log').open('wb') as log:
        try:code=subprocess.run([str(exe)],cwd=out,stdout=log,stderr=subprocess.STDOUT,timeout=40).returncode
        except subprocess.TimeoutExpired:code=None;timeout=True
    raw,log_h=captured_private(scope,out/'native-execution-private.log');stable()
    unchanged=checked_unchanged(checked,args) and private_digest(scope,out/'native-execution-private.log')==log_h
    data=bound_read(scope,out/'expectations-private.json',checked);passed=successful(raw.decode(),code,timeout,unchanged,data)
    record.update(exit_code=code,timed_out=timeout,inputs_unchanged=unchanged,native_verified=passed,executable_sha256=private_digest(scope,exe),execution_log_sha256=log_h)
    private_item(scope,result).write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({'native_verified':passed,'exit_code':code,'timed_out':timeout,'inputs_unchanged':unchanged}))
    if not passed:raise SystemExit(1)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','experiment','source'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--run',action='store_true');run(p.parse_args())
