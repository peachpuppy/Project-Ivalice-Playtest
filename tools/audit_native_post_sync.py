"""Strengthened read-only assessment of the original post-sync attempt.

Only the exact original runner source may use its pre-correction private archive.
Never imports archived code, builds, runs, rewrites or reseals original evidence.
"""
import argparse
import hashlib
import json
from pathlib import Path
from reference_source_guard import capture
REPO=Path(__file__).resolve().parents[1]
ROOTS=('tools/audit_native_post_sync.py',)
SNAPSHOT=capture(REPO,ROOTS) # Before semantic imports or private reads.
from run_native_post_sync import assess_saved_outcome,ROOTS as RUNNER_ROOTS,abi_matches
from prepare_native_post_sync import PUBLIC,ROOTS as ADMISSION_ROOTS
from prepare_native_protocol import PUBLIC_NATIVE,public_item
from prepare_post_sync_proposal import captured_private,bound_read
from prepare_native_delay import private_item,private_digest,external_item
from run_native_protocol import artifact_requirements,bridge_include,absolute
from probe_arm9_translation import digest,inside
from probe_arm9_function import abi_globals

ARCHIVED_RUNNER='tools/run_native_post_sync.py'

def stable():
    if capture(REPO,ROOTS)!=SNAPSHOT:raise ValueError('assessment source/import closure changed')

def audit(args):
    stable();scope=args.private_root;out=private_item(scope,args.experiment)
    destination=private_item(scope,args.out);archive=private_item(scope,args.preservation)
    if destination.exists():raise ValueError('fresh separate assessment required')
    observed={}
    def load(path,expected=None):
        raw,h=captured_private(scope,path)
        if expected is not None and h!=expected:raise ValueError('preserved assessment artifact identity differs')
        observed[str(absolute(path))]=h;return json.loads(raw)
    preservation=load(archive/'preservation-private.json')
    def original(name):
        path=out/name;h=preservation['original_artifact_hashes'].get(str(absolute(path)))
        if h is None:raise ValueError('required original preservation identity absent')
        return load(path,h)
    seal=original('execution-seal-private.json');result=original('execution-result-private.json')
    manifest=original('native-post-sync-experiment-private.json')
    prior_path=private_item(scope,preservation['prior_assessment'])
    prior_h=preservation['original_artifact_hashes'].get(str(absolute(prior_path)))
    if prior_h is None:raise ValueError('pre-correction log assessment identity absent')
    prior=load(prior_path,prior_h)
    checked={absolute(n):h for n,h in seal['checked'].items()}
    if len(checked)!=len(seal['checked']) or result['checked']!=seal['checked'] or prior['checked']!=seal['checked']:
        raise ValueError('original seal/result/prior checked maps differ')
    manifest_h=observed[str(absolute(out/'native-post-sync-experiment-private.json'))]
    if manifest_h!=seal['manifest_sha256'] or manifest_h!=result['manifest_sha256']:
        raise ValueError('original manifest identity differs')
    if set(manifest['public_sources'])!=set(PUBLIC) or 'native_post_sync_cases.c' not in manifest['files']:
        raise ValueError('complete original native/artifact inventory required')
    runner_snapshot=seal['runner_snapshot']
    if runner_snapshot.get('schema')!=1 or runner_snapshot.get('roots')!=list(RUNNER_ROOTS) or set(runner_snapshot['sources'])!=set(capture(REPO,RUNNER_ROOTS)['sources']):
        raise ValueError('original runner closure/schema differs')
    if result['runner_snapshot']!=runner_snapshot:raise ValueError('original runner snapshots differ')
    if manifest['reference_provenance']!={'schema':1,'roots':list(ADMISSION_ROOTS)} or manifest['reference_sources']!=capture(REPO,ADMISSION_ROOTS)['sources']:
        raise ValueError('unchanged original admission closure required')
    narrowed=dict(manifest,public_sources={n:manifest['public_sources'][n] for n in PUBLIC_NATIVE})
    required=artifact_requirements(out,narrowed,scope,args.source)
    def require(path,h):
        path=absolute(path)
        if path in required and required[path]!=h:raise ValueError('contradictory mandatory identity')
        required[path]=h
    for table in (manifest['public_sources'],manifest['reference_sources'],runner_snapshot['sources']):
        for n,h in table.items():require(public_item(n),h)
    require(out/'native-post-sync-experiment-private.json',manifest_h)
    candidates=[private_item(scope,out/'cmake-build/Release/native_post_sync_test.exe'),private_item(scope,out/'cmake-build/native_post_sync_test')]
    found=[p for p in candidates if p.is_file()]
    if len(found)!=1:raise ValueError('exactly one original executable required')
    exe=found[0];exe_h=checked.get(absolute(exe))
    if exe_h is None or result['executable_sha256']!=exe_h:raise ValueError('original executable identity absent or contradictory')
    require(exe,exe_h)
    include=bridge_include(out,scope);include_h=checked.get(absolute(include))
    if include_h is None:raise ValueError('original compiled ABI identity absent')
    require(include,include_h)
    if any(checked.get(p)!=h for p,h in required.items()):raise ValueError('mandatory artifact omitted from original seal')
    headers={absolute(n) for n in manifest['upstream_headers']};selected={};archived={}
    def version(path,h):
        path=absolute(path)
        if inside(path,REPO):
            n=path.relative_to(REPO).as_posix();current=public_item(n)
            if digest(current)==h:return current
            if n!=ARCHIVED_RUNNER or preservation['sources'].get(n)!=h:raise ValueError('unexpected historical public source change')
            saved=private_item(scope,archive/'public-sources'/n)
            if private_digest(scope,saved)!=h:raise ValueError('exact original runner archive differs')
            archived[n]=str(saved);return saved
        if path in headers:
            external_item(args.source,path)
            if path.suffix not in ('.h','.inc') or not any(inside(path,(args.source/d).resolve()) for d in ('recompiler/armv4t','external/arm-recomp-core/common')):
                raise ValueError('original external header scope differs')
            if digest(path)!=h:raise ValueError('original external header changed')
        elif private_digest(scope,path)!=h:raise ValueError('original private artifact changed')
        return path
    for p,h in checked.items():selected[str(p)]=str(version(p,h))
    data=bound_read(scope,out/'expectations-private.json',seal['checked'])
    for k in ('public_sources','reference_sources','reference_provenance','bounds'):
        if manifest[k]!=data[k]:raise ValueError('original expectation relationship differs')
    if absolute(manifest['checkpoint'])!=absolute(data['checkpoint']):raise ValueError('original checkpoint relationship differs')
    if any(manifest['inputs'].get(n)!=h for n,h in data['inputs'].items()):raise ValueError('original expectation input omitted')
    plan=bound_read(scope,out/'banks-plan-private.json',seal['checked'])
    if plan['banks']!=manifest['bank_specs'] or plan['files']!=manifest['bank_files'] or plan['expectations_sha256']!=manifest['files']['expectations-private.json']:
        raise ValueError('original bank/case relationship differs')
    namespace=str(absolute(Path(manifest['checkpoint'])/'bootstrap_namespace.h'))
    if manifest['files']['bootstrap_namespace.h']!={str(absolute(n)):h for n,h in manifest['inputs'].items()}.get(namespace):raise ValueError('original namespace relationship differs')
    if manifest['approved_proposal_sha256']!=data['approved_proposal_sha256'] or data['post_sync_proposal']['EXMEMCNT_crossing_authorized']:
        raise ValueError('original approved scope differs')
    raw,h=captured_private(scope,include)
    if h!=include_h or not abi_matches(raw,abi_globals(external_item(args.source,args.source/'recompiler/armv4t/runtime_arm.h').read_text())):raise ValueError('original ABI differs')
    log_h=preservation['original_artifact_hashes'].get(str(absolute(out/'native-execution-private.log')))
    if log_h is None or prior['immutable_artifact_hashes'].get('native-execution-private.log')!=log_h:
        raise ValueError('earlier post-run log identity differs')
    details=assess_saved_outcome(scope,out,seal,result,seal['checked'],manifest_h,exe,legacy_log_sha256=log_h)
    if details['execution_log_sha256']!=log_h:raise ValueError('captured log differs from pre-correction evidence')
    for p,h in checked.items():
        if str(version(p,h))!=selected[str(p)]:raise ValueError('selected historical source path changed')
    for p,h in observed.items():
        if private_digest(scope,p)!=h:raise ValueError('assessment metadata changed during read')
    if private_digest(scope,out/'native-execution-private.log')!=log_h:raise ValueError('execution log changed during assessment')
    stable();destination.mkdir(parents=True)
    record={'original_execution':False,'strengthened_retained_outcome_verified':True,'original_checked_files':len(checked),
        'mandatory_required_files':len(required),'original_checked_identities':seal['checked'],'current_or_archived_paths':selected,
        'exact_archived_public_sources':archived,'original_seal_result_log_unchanged':True,'metadata_identities':observed,
        'outcome':details,'assessment_snapshot':SNAPSHOT,'original_runner_snapshot':runner_snapshot,
        'current_runner_snapshot':capture(REPO,RUNNER_ROOTS),'new_sources_claimed_as_original':False,
        'historical_execution_time_log_hash_recorded':result.get('outcome_schema')==1,
        'legacy_log_binding':'matches earlier post-run assessment and pre-correction preservation; not an execution-time signature',
        'native_rerun':False,'original_rebuild':False,'historical_seals_rewritten':False,'private_result_independently_reviewed':False,
        'historical_oracle_and_read_time_link_qualifications_preserved':True,'new_Linux_validation':False,'EXMEMCNT_crossed':False}
    private_item(scope,destination/'strengthened-outcome-private.json').write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({'strengthened_retained_outcome_verified':True,'original_checked_files':len(checked),
        'archived_public_source_count':len(archived),'original_execution':False}))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','experiment','source','preservation','out'):p.add_argument('--'+n,type=Path,required=True)
    audit(p.parse_args())
