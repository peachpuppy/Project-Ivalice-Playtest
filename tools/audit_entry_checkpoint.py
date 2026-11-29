"""Recheck saved loader/IPC evidence offline after proof/continuity fixes.

Never invokes a translator, compiler, native guest or interpreter fallback.
"""
import argparse
import json
from pathlib import Path
from arm9_memory_probe import private_paths,BASE,SIZE
from native_probe_paths import native_init_executable
from prepare_arm9_loader import prepare
from probe_arm9_translation import digest


def prior_fields_equal(old,new):
    if isinstance(old,dict):
        if not isinstance(new,dict) or not old.keys()<=new.keys():return False
        extra=new.keys()-old.keys()
        if extra:
            checkpoint_snapshot=old.get('kind')==6
            completed_case={'initial_sp','registers','flags','events','write_bytes','counts'}<=old.keys() and new.get('pending_returns')==[]
            if extra!={'pending_returns'} or not (checkpoint_snapshot or completed_case):return False
        return all(prior_fields_equal(v,new[k]) for k,v in old.items())
    if isinstance(old,list):return isinstance(new,list) and len(old)==len(new) and all(prior_fields_equal(a,b) for a,b in zip(old,new))
    return old==new


def audit(args):
    private_paths(args.private_root,[args.loader_analysis,args.loader_run,args.post_run,args.ipc_run,args.ime_proof,args.prefix_review,args.out])
    if args.out.exists():raise RuntimeError('Fresh audit required')
    proof=json.loads(args.ime_proof.read_text());prefix=json.loads(args.prefix_review.read_text())
    if proof['final_ime_values']!=[0] or proof['prefix_source_sha256']!=digest(Path(__file__).with_name('arm9_loader_state.py')) or proof['certificate_source_sha256']!=digest(Path(__file__).with_name('certify_arm9_ipc_entry.py')):raise ValueError('current IME proof differs')
    if proof['run_sha256']!=digest(args.post_run/'result.json') or proof['analysis_sha256']!=digest(args.loader_analysis) or proof['image_sha256']!=digest(args.ipc_run/'main-image-private.bin'):raise ValueError('IME proof inputs differ')
    if prefix['accepted']!='PASS' or prefix['candidate']!='PASS' or prefix['unknown_carry_dependencies'] or prefix['certificate_source_sha256']!=digest(Path(__file__).with_name('arm9_loader_state.py')):raise ValueError('current prefix review differs')
    for run in (args.loader_run,args.post_run,args.ipc_run):
        result=json.loads((run/'result.json').read_text())
        if not result['native_verified'] or digest(native_init_executable(run))!=result['executable_sha256']:raise ValueError('accepted native evidence differs')
    if digest(args.ipc_run/'arm9_init_harness.c')!=digest(Path(__file__).resolve().parents[1]/'tests/arm9_init_harness.c'):raise ValueError('native harness changed; separate review needed')
    args.out.mkdir(parents=True);reports=[]
    for label,run in (('loader',args.loader_run),('ipc',args.ipc_run)):
        if label=='loader':
            plan=json.loads(args.loader_analysis.read_text());plan['clearing_ranges']=[r for r in plan['connected']['write_ranges'] if BASE<=r[0]<BASE+SIZE];plan['clearing_entry']=plan['connected']['events'][-2]['target']
        else:
            plan=json.loads((run/'post-plan-private.json').read_text())
            for key in ('transfers','indirect_calls'):plan['extensions'][key]={int(k):v for k,v in plan['extensions'][key].items()}
            previous=json.loads((args.post_run/'loader-reference-private.json').read_text())['cases']
            if plan['extensions']['ipc']['prior_cases']!=previous:raise ValueError('saved prior cases differ')
        target=args.out/label
        prepare(target,args.runtime_header,(run/'main-image-private.bin').read_bytes(),BASE,plan)
        old=json.loads((run/'loader-reference-private.json').read_text());new=json.loads((target/'loader-reference-private.json').read_text())
        if not prior_fields_equal(old,new):raise ValueError('existing expected state changed')
        files=['probe_config.h','loader_expected.inc','init_cases.inc','abi_globals.inc']+(['ipc_expected.inc'] if label=='ipc' else [])
        if any(digest(run/f)!=digest(target/f) for f in files):raise ValueError('generated expectation inputs changed')
        if label=='ipc':
            for i,c in enumerate(new['cases']):
                ev=next(e for e in c['events'] if e['kind']==6 and e['target']==plan['extensions']['ipc']['previous_stop'])
                if ev['pending_returns']!=previous[i]['pending_returns']:raise ValueError('ordered prior frames differ')
        reports.append({'checkpoint':label,'existing_state_identical':True,'expectation_includes_identical':files,'ordered_boundary_frames_checked':label=='ipc'})
    result={'audit':'PASS','checkpoints':reports,'IME_final_values':[0],'native_execution_repeated':False,
            'new_metadata':'ordered frame snapshots at state checkpoints and explicit empty completed-case frame lists; all previously recorded fields unchanged',
            'proof_sha256':digest(args.ime_proof),'prefix_review_sha256':digest(args.prefix_review)}
    (args.out/'review-disposition-private.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result,indent=2))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','loader-analysis','loader-run','post-run','ipc-run','ime-proof','prefix-review','out','runtime-header'):p.add_argument('--'+name,type=Path,required=True)
    audit(p.parse_args())
