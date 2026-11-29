"""Verify a fresh private protocol target; --run explicitly executes it once."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
from arm9_memory_probe import private_paths
from native_sync_verification import scoped_digest
from probe_arm9_translation import digest,inside
from prepare_native_protocol import verify_protocol_record,PUBLIC_NATIVE,REPO,public_item
from prepare_native_delay import private_item,private_json,private_digest,external_item
from probe_arm9_function import abi_globals

def absolute(path):return Path(os.path.abspath(path))

def artifact_requirements(out,manifest,private_root,source):
    """Enumerate mandatory historical artifacts; never infer a missing hash now."""
    required={}
    def add(path,sha):
        if not isinstance(sha,str) or not re.fullmatch('[0-9a-f]{64}',sha):raise ValueError('invalid declared artifact identity')
        path=absolute(path)
        if path in required and required[path]!=sha:raise ValueError('conflicting artifact declarations')
        required[path]=sha
    if manifest.get('schema')!=1 or set(manifest['public_sources'])!=set(PUBLIC_NATIVE):raise ValueError('native source inventory incomplete')
    for table in ('public_sources','reference_sources'):
        for n,h in manifest[table].items():add(public_item(n),h)
    if not manifest['reference_sources']:raise ValueError('reference sources absent')
    folders=((out,manifest['files']),(Path(manifest['banks']),manifest['bank_files']))
    for directory,files in folders:
        private_item(private_root,directory)
        for n,h in files.items():
            if Path(n).name!=n or n in ('.','..'):raise ValueError('artifact name escapes declared directory')
            p=private_item(private_root,directory/n)
            if not inside(p.resolve(),directory.resolve()):raise ValueError('artifact child escapes declared directory')
            add(p,h)
    needed={'expectations-private.json','banks-plan-private.json','native_delay_cases.c','native_protocol_cases.c','bootstrap_namespace.h'}
    if not needed<=set(manifest['files']):raise ValueError('required cases/metadata absent from manifest')
    for n,h in manifest['inputs'].items():add(private_item(private_root,n),h)
    for n,h in manifest['upstream_headers'].items():
        p=external_item(source,n)
        if p.suffix not in ('.h','.inc') or not any(inside(p.resolve(),(source/d).resolve()) for d in ('recompiler/armv4t','external/arm-recomp-core/common')):
            raise ValueError('external ABI scope differs')
        add(p,h)
    def declared_input(p):
        p=private_item(private_root,p)
        if absolute(p) not in {absolute(n) for n in manifest['inputs']}:raise ValueError('compiled input lacks manifest identity')
    bootstrap=private_item(private_root,manifest['bootstrap']);checkpoint=private_item(private_root,manifest['checkpoint'])
    for n in ('native_arm9_init.c','native_arm9_init_dispatch.c','probe_config.h','abi_globals.inc'):declared_input(bootstrap/n)
    legacy=private_item(private_root,manifest['legacy_cases'])
    if legacy.resolve()!=(checkpoint/'native_sync_cases.c').resolve():raise ValueError('legacy cases/checkpoint disagree')
    declared_input(legacy);declared_input(checkpoint/'bootstrap_namespace.h')
    specs=manifest['bank_specs']
    if not specs or {b['cpu'] for b in specs}!={0,1} or len({b['name'] for b in specs})!=len(specs):raise ValueError('bank CPU/name coverage incomplete')
    for b in specs:
        if type(b['cpu']) is not int or not re.fullmatch('[a-z0-9_]+',b['name']):raise ValueError('invalid compiled bank identity')
        for suffix in ('.c','_dispatch.c','_identity.c','.bin','.toml'):
            if b['name']+suffix not in manifest['bank_files']:raise ValueError('compiled bank artifact identity absent')
    header=absolute(source/'recompiler/armv4t/runtime_arm.h')
    if header not in {absolute(n) for n in manifest['upstream_headers']}:raise ValueError('bridge ABI header identity absent')
    return required

def bind_relationships(out,manifest,expectations,private_root):
    for k in ('reference_sources','reference_provenance','public_sources','bounds'):
        if manifest[k]!=expectations[k]:raise ValueError('frozen expectation identity disagrees')
    if Path(manifest['checkpoint']).resolve()!=Path(expectations['checkpoint']).resolve():raise ValueError('checkpoint relationship differs')
    for n,h in expectations['inputs'].items():
        if manifest['inputs'].get(n)!=h:raise ValueError('expectation input omitted or changed')
    plan=private_json(private_root,out/'banks-plan-private.json')
    if plan['banks']!=manifest['bank_specs'] or plan['files']!=manifest['bank_files'] or plan['expectations_sha256']!=manifest['files']['expectations-private.json']:
        raise ValueError('bank plan/manifest/expectations relationship differs')
    original={absolute(n):h for n,h in manifest['inputs'].items()}
    namespace=absolute(Path(manifest['checkpoint'])/'bootstrap_namespace.h')
    if manifest['files']['bootstrap_namespace.h']!=original.get(namespace):raise ValueError('bootstrap namespace relationship differs')

def retained_executable(out,private_root):
    candidates=[private_item(private_root,p) for p in (out/'cmake-build/Release/native_protocol_test.exe',out/'cmake-build/native_protocol_test')]
    found=[p for p in candidates if p.is_file()]
    if len(found)!=1:raise ValueError('exactly one retained protocol executable required')
    return found[0]

def bridge_include(out,private_root):
    found=[]
    for folder in private_item(private_root,out/'cmake-build').iterdir():
        if folder.name.startswith('authored-cpu-'):
            private_item(private_root,folder)
            p=private_item(private_root,folder/'abi_globals.inc')
            if p.is_file():found.append(p)
    if len(found)!=1:raise ValueError('one generated bridge ABI required')
    return found[0]

def verify(args):
    out=args.experiment.resolve();private_paths(args.private_root,[out])
    path=private_item(args.private_root,out/'native-protocol-experiment-private.json');manifest=private_json(args.private_root,path);checked={}
    verify_protocol_record(REPO,manifest,private_root=args.private_root)
    source=Path(args.source).resolve();artifact_requirements(out,manifest,args.private_root,source)
    def check(p,h,public=False):
        p=Path(p).resolve();scoped_digest(p,h,REPO,args.private_root,public);checked[str(p)]=h
    for n,h in manifest['public_sources'].items():check(REPO/n,h,True)
    for n,h in manifest['reference_sources'].items():check(REPO/n,h,True)
    for n,h in manifest['files'].items():check(out/n,h)
    for n,h in manifest['bank_files'].items():check(Path(manifest['banks'])/n,h)
    for n,h in manifest['inputs'].items():check(n,h)
    for n,h in manifest['upstream_headers'].items():
        p=external_item(source,n)
        if p.suffix not in ('.h','.inc') or digest(p)!=h:raise ValueError('pinned external ABI header differs')
        checked[str(p)]=h
    expectations=private_json(args.private_root,out/'expectations-private.json');verify_protocol_record(REPO,expectations,private_root=args.private_root)
    bind_relationships(out,manifest,expectations,args.private_root)
    exe=retained_executable(out,args.private_root);check(exe,private_digest(args.private_root,exe))
    cache=private_item(args.private_root,out/'cmake-build/CMakeCache.txt').read_text().replace('\\','/')
    if 'IVALICE_PRIVATE_PROTOCOL_DIR:PATH='+out.as_posix()+'\n' not in cache:raise ValueError('private protocol selection differs')
    for option in ('SYNC','DELAY','LEAF','MEMORY','PAIR','INIT'):
        if 'IVALICE_PRIVATE_%s_DIR:PATH=\n'%option not in cache:raise ValueError('another private target selected')
    include=bridge_include(out,args.private_root)
    if private_item(args.private_root,include).read_text()!=abi_globals(external_item(source,source/'recompiler/armv4t/runtime_arm.h').read_text()):
        raise ValueError('generated bridge ABI declarations differ')
    checked[str(include.resolve())]=private_digest(args.private_root,include)
    checked[str(path.resolve())]=private_digest(args.private_root,path)
    return exe,checked,private_digest(args.private_root,path)

def successful(output,code,timeout,stable):
    return (code==0 and not timeout and stable and output.count('NATIVE_PROTOCOL_CASE_PASS ')==12
        and output.count('NATIVE_DELAY_CASE_PASS ')==2 and 'NATIVE_PROTOCOL_PASS conditional_schedules=12' in output)

def checked_unchanged(checked,args):
    try:
        for p,h in checked.items():
            p=absolute(p)
            if inside(p,REPO):actual=digest(public_item(p.relative_to(REPO)))
            elif inside(p,absolute(args.source)):actual=digest(external_item(args.source,p))
            else:actual=private_digest(args.private_root,p)
            if actual!=h:return False
        return True
    except (OSError,ValueError,RuntimeError):return False

def run(args):
    out=args.experiment;exe,checked,manifest_sha=verify(args)
    seal=private_item(args.private_root,out/'execution-seal-private.json');result=private_item(args.private_root,out/'execution-result-private.json')
    if not args.run:
        if seal.exists() or result.exists():
            if not seal.is_file() or not result.is_file():raise ValueError('incomplete retained attempt')
            s=private_json(args.private_root,seal);r=private_json(args.private_root,result)
            if not r.get('native_verified') or s['checked']!=checked or r['checked']!=checked or s['manifest_sha256']!=manifest_sha or r['manifest_sha256']!=manifest_sha or r.get('executable_sha256')!=checked.get(str(exe.resolve())):
                raise ValueError('retained attempt identity differs')
        print(json.dumps({'sealed_inputs_verified':True,'checked_files':len(checked),'original_execution':False}));return
    if seal.exists() or result.exists():raise ValueError('attempt already exists; retain it')
    record={'checked':checked,'manifest_sha256':manifest_sha,'original_execution':True,'interpreter_linked':False,
        'profile':'IvalicePortDelayV1','historical_oracle_identity_proved':False,'BIOS_equivalence_proved':False,
        'actual_boot_state_proved':False,'execution_limit_seconds':40,
        'platform':'Windows x86-64' if exe.suffix=='.exe' else 'local POSIX'}
    private_item(args.private_root,seal).write_text(json.dumps(record,indent=2)+'\n');timeout=False
    with private_item(args.private_root,out/'native-execution-private.log').open('wb') as log:
        try:code=subprocess.run([str(exe)],cwd=out,stdout=log,stderr=subprocess.STDOUT,timeout=40).returncode
        except subprocess.TimeoutExpired:code=None;timeout=True
    output=private_item(args.private_root,out/'native-execution-private.log').read_text(errors='replace')
    stable=checked_unchanged(checked,args)
    passed=successful(output,code,timeout,stable)
    record.update(exit_code=code,timed_out=timeout,inputs_unchanged=stable,native_verified=passed,
        executable_sha256=private_digest(args.private_root,exe),game_booted=False,peer_replies_injected=False)
    private_item(args.private_root,result).write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({'native_verified':passed,'exit_code':code,'timed_out':timeout,'inputs_unchanged':stable}))
    if not passed:raise SystemExit(1)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','experiment','source'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--run',action='store_true');run(p.parse_args())
