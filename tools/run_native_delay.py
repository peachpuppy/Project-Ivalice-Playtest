"""Sealed one-delay experiment runner. Verification is the default; no ROM input."""
import argparse
import json
from pathlib import Path
import subprocess
from arm9_memory_probe import private_paths
from native_sync_verification import scoped_digest
from probe_arm9_translation import digest,inside
from reference_source_guard import verify_record

def verify(args):
    out=args.experiment.resolve();repo=Path(__file__).resolve().parents[1]
    private_paths(args.private_root,[out]);manifest_path=out/'native-delay-experiment-private.json'
    manifest=json.loads(manifest_path.read_text());checked={}
    verify_record(repo,manifest)
    expectations_path=out/'expectations-private.json'
    private_paths(args.private_root,[expectations_path])
    if manifest.get('files',{}).get('expectations-private.json')!=digest(expectations_path):raise ValueError('frozen expectations absent or changed')
    expectations=json.loads(expectations_path.read_text())
    if any(expectations.get(k)!=manifest.get(k) for k in ('reference_sources','reference_provenance')):
        raise ValueError('expectation/manifest reference identities disagree')
    def check(path,sha,public=False):
        path=Path(path).resolve();scoped_digest(path,sha,repo,args.private_root,public);checked[str(path)]=sha
    for name,sha in manifest['public_sources'].items():check(repo/name,sha,True)
    for name,sha in manifest['reference_sources'].items():check(repo/name,sha,True)
    for name,sha in manifest['files'].items():check(out/name,sha)
    banks=Path(manifest['banks']);private_paths(args.private_root,[banks])
    for name,sha in manifest['bank_files'].items():check(banks/name,sha)
    for name,sha in manifest['inputs'].items():check(Path(name),sha)
    checkpoint=Path(manifest['checkpoint']);old=json.loads((checkpoint/'execution-result-private.json').read_text())
    if not old['native_verified']:raise ValueError('accepted checkpoint not verified')
    # Current runtime intentionally differs from old seal; historical private
    # inputs/binary remain bound. Do not reseal the historical execution.
    check(checkpoint/'cmake-build/Release/native_sync_test.exe',old['executable_sha256'])
    found=[p for p in [out/'cmake-build/Release/native_delay_test.exe',out/'cmake-build/native_delay_test'] if p.is_file()]
    if len(found)!=1:raise ValueError('one fresh native executable required')
    exe=found[0];check(exe,digest(exe))
    check(Path(__file__),digest(Path(__file__)),True)
    cache=(out/'cmake-build/CMakeCache.txt').read_text()
    if 'IVALICE_PRIVATE_SYNC_DIR:PATH=\n' not in cache or 'IVALICE_PRIVATE_DELAY_DIR:PATH='+out.as_posix() not in cache.replace('\\','/'):
        raise ValueError('private target selection differs')
    return exe,checked,digest(manifest_path)

def run(args):
    out=args.experiment;exe,checked,manifest_sha=verify(args)
    result=out/'execution-result-private.json';seal=out/'execution-seal-private.json'
    if not args.run:
        if result.exists() or seal.exists():
            if not result.is_file() or not seal.is_file():raise ValueError('incomplete retained attempt')
            old=json.loads(result.read_text());original=json.loads(seal.read_text())
            if not old.get('native_verified') or old['checked']!=original['checked'] or old['checked']!=checked or old['executable_sha256']!=digest(exe) or original['manifest_sha256']!=manifest_sha or old['manifest_sha256']!=manifest_sha:
                raise ValueError('retained successful execution identity differs')
        print(json.dumps({'sealed_inputs_verified':True,'original_execution':False,'checked_files':len(checked)}));return
    if result.exists() or seal.exists():raise ValueError('attempt already exists; preserve and use a fresh attempt')
    record={'checked':checked,'manifest_sha256':manifest_sha,'original_execution':True,'interpreter_linked':False,
        'profile':'IvalicePortDelayV1','BIOS_equivalence_proved':False,'actual_boot_state_proved':False,
        'execution_limit_seconds':40,'platform':'Windows x86-64' if exe.suffix=='.exe' else 'local POSIX'}
    seal.write_text(json.dumps(record,indent=2)+'\n')
    timed_out=False
    with (out/'native-execution-private.log').open('wb') as log:
        try:code=subprocess.run([str(exe)],cwd=out,stdout=log,stderr=subprocess.STDOUT,timeout=40).returncode
        except subprocess.TimeoutExpired:code=None;timed_out=True
    output=(out/'native-execution-private.log').read_text(errors='replace')
    stable=all(digest(Path(p))==sha for p,sha in checked.items())
    passed=code==0 and not timed_out and stable and output.count('NATIVE_DELAY_CASE_PASS ')==12 and 'NATIVE_DELAY_PASS conditional_schedules=12' in output
    record.update(exit_code=code,timed_out=timed_out,inputs_unchanged=stable,native_verified=passed,
        executable_sha256=digest(exe),game_booted=False,peer_replies_injected=False)
    result.write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({'native_verified':passed,'exit_code':code,'timed_out':timed_out,'inputs_unchanged':stable}))
    if not passed:raise SystemExit(1)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--private-root',type=Path,required=True);p.add_argument('--experiment',type=Path,required=True);p.add_argument('--run',action='store_true')
    run(p.parse_args())
