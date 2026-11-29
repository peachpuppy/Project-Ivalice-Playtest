"""Read-only retained-result audit after admission-only path-guard correction.

Never imports archived code, rewrites historical seals, builds or executes code.
Only the three named preparation/runner sources may differ; their exact sealed
versions must exist in the private preservation snapshot. Current independent
reports must match every old non-identity field, not merely final registers.
"""
import argparse
import json
from pathlib import Path
from arm9_memory_probe import private_paths
from probe_arm9_translation import digest,inside
from prepare_native_protocol import verify_protocol_record,REPO,public_item
from prepare_native_delay import private_item,private_json,private_digest,external_item
from run_native_protocol import successful,absolute,artifact_requirements,bind_relationships,retained_executable,bridge_include

ADMISSION_ONLY={'tools/prepare_native_protocol.py','tools/run_native_protocol.py','tools/prepare_native_delay.py'}

def version_path(path,sha,private_root,source,archive,headers):
    # Classify the declared path BEFORE following links. A private child that
    # resolves into the public tree must not silently become a public input.
    path=absolute(path)
    if inside(path,REPO):
        public_item(path.relative_to(REPO))
        if digest(path)==sha:return path
        name=path.relative_to(REPO).as_posix()
        if name not in ADMISSION_ONLY:raise ValueError('unexpected execution/reference source change')
        saved=private_item(private_root,archive/name)
        if digest(private_item(private_root,saved))!=sha:raise ValueError('exact sealed admission source absent')
        return saved
    if path in headers:
        external_item(source,path)
        allowed=(source/'recompiler/armv4t',source/'external/arm-recomp-core/common')
        if path.suffix not in ('.h','.inc') or not any(inside(path,p) for p in allowed):raise ValueError('external source scope differs')
    else:private_item(private_root,path)
    if digest(path)!=sha:raise ValueError('retained evidence changed')
    return path

def audit(args):
    private_paths(args.private_root,[args.experiment,args.recheck,args.out])
    if args.out.exists():raise ValueError('fresh audit output required')
    own=digest(Path(__file__));out=args.experiment;paths={}
    def load(p):
        private_item(args.private_root,p);paths[str(absolute(p))]=private_digest(args.private_root,p);return private_json(args.private_root,p)
    seal=load(out/'execution-seal-private.json');result=load(out/'execution-result-private.json')
    manifest=load(out/'native-protocol-experiment-private.json');old=load(out/'expectations-private.json')
    current=load(args.recheck/'expectations-private.json')
    if not result.get('native_verified') or result['checked']!=seal['checked'] or result['manifest_sha256']!=seal['manifest_sha256']:
        raise ValueError('retained successful seal/result binding absent')
    manifest_path=private_item(args.private_root,out/'native-protocol-experiment-private.json')
    if private_digest(args.private_root,manifest_path)!=seal['manifest_sha256']:raise ValueError('original manifest changed')
    required=artifact_requirements(out,manifest,args.private_root,args.source.resolve())
    checked={absolute(p):h for p,h in seal['checked'].items()}
    if len(checked)!=len(seal['checked']):raise ValueError('duplicate normalized seal paths')
    if absolute(manifest_path) in required and required[absolute(manifest_path)]!=seal['manifest_sha256']:
        raise ValueError('manifest self-identity conflicts with original seal')
    required[absolute(manifest_path)]=seal['manifest_sha256']
    for p,h in required.items():
        if checked.get(p)!=h:raise ValueError('manifest artifact absent or different in original execution seal')
    exe=retained_executable(out,args.private_root);exe_sha=checked.get(absolute(exe))
    if exe_sha is None or exe_sha!=result.get('executable_sha256') or private_digest(args.private_root,exe)!=exe_sha:
        raise ValueError('retained executable/result/original seal identity disagrees')
    include=bridge_include(out,args.private_root)
    if absolute(include) not in checked:raise ValueError('compiled bridge ABI absent from original seal')
    bind_relationships(out,manifest,old,args.private_root)
    verify_protocol_record(REPO,current,private_root=args.private_root)
    for key in old:
        if key not in ('public_sources','reference_sources') and old[key]!=current.get(key):raise ValueError('independent reference changed: '+key)
    if set(old)!=set(current) or set(old['reference_sources'])!=set(current['reference_sources']):raise ValueError('reference schema/closure changed')
    for table in ('public_sources','reference_sources'):
        if set(old[table])!=set(current[table]) or any(old[table][n]!=h and n not in ADMISSION_ONLY for n,h in current[table].items()):
            raise ValueError('non-admission implementation changed')
    archive=out/'sealed-public-sources';private_paths(args.private_root,[archive])
    inventory=load(archive/'source-preservation-private.json');archived=[];headers={absolute(p) for p in manifest['upstream_headers']}
    for table in ('public_sources','reference_sources'):
        for n,h in old[table].items():
            if checked.get(absolute(public_item(n)))!=h:raise ValueError('old reference was not execution sealed')
    for p,h in checked.items():
        selected=version_path(p,h,args.private_root,args.source.resolve(),archive,headers)
        paths[str(selected)]=h
        if selected!=p:
            name=p.relative_to(REPO).as_posix()
            if inventory.get(name)!=h:raise ValueError('preservation inventory mismatch')
            archived.append(name)
    if set(archived)!=ADMISSION_ONLY:raise ValueError('unexpected admission correction disposition')
    log=private_item(args.private_root,out/'native-execution-private.log');paths[str(absolute(log))]=private_digest(args.private_root,log)
    if not successful(private_item(args.private_root,log).read_text(errors='replace'),result['exit_code'],result['timed_out'],result['inputs_unchanged']):raise ValueError('retained execution markers differ')
    for n,h in current['reference_sources'].items():paths[str(public_item(n))]=h
    for n,h in current['public_sources'].items():
        if digest(public_item(n))!=h:raise ValueError('current integration identity changed')
        paths[str(public_item(n))]=h
    if digest(Path(__file__))!=own:raise ValueError('audit source changed')
    for p,h in paths.items():version_path(p,h,args.private_root,args.source.resolve(),archive,headers)
    args.out.mkdir(parents=True)
    report={'original_execution':False,'retained_native_verified':True,'current_independent_reports_identical':True,
        'exact_archived_admission_sources':archived,'checked_current_or_archived_files':paths,'audit_source_sha256':own,
        'historical_seals_rewritten':False,'native_rerun_needed':False,'source_bound_recheck':str(args.recheck),
        'actual_paths_all_in_scope':True,'historical_one_delay_identity_proved':False,
        'required_manifest_artifacts':len(required),'retained_executable_original_entry_verified':True,
        'retained_executable_sha256':exe_sha,'review_fixes':'individual child scope before access; mandatory historical artifact/executable identity'}
    report['historical_read_time_link_resolution_attested']=False
    report['path_scope_assessment']='original declared paths and present resolved paths verified; no retroactive attestation of every historical read-time link target'
    private_item(args.private_root,args.out/'retained-audit-private.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps({'retained_native_verified':True,'current_reports_identical':True,'original_execution':False,'archived_admission_sources':len(archived)}))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','experiment','recheck','out','source'):p.add_argument('--'+n,type=Path,required=True)
    audit(p.parse_args())
