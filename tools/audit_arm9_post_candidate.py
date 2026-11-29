"""Recheck private prefix certificates after review; never executes original code."""
import argparse
import csv
import json
from pathlib import Path
from arm9_memory_probe import private_paths
from arm9_loader_state import constant_states,prior_state_certificate,call_sp_evidence
from arm9_certificate_inputs import load_arm_rows,validate_arm_rows
from probe_arm9_translation import digest
from native_probe_paths import native_init_executable


def audit(args):
    private_paths(args.private_root,[args.analysis,args.candidate,args.run,args.route,args.decoded,args.out])
    if args.out.exists():raise RuntimeError('Fresh review directory required')
    plan=json.loads(args.analysis.read_text());candidate=json.loads(args.candidate.read_text());route=json.loads(args.route.read_text())
    image=(args.run/'main-image-private.bin').read_bytes()
    result=json.loads((args.run/'result.json').read_text())
    executable=native_init_executable(args.run)
    if not result['native_verified'] or digest(executable)!=result['executable_sha256']:raise RuntimeError('accepted evidence fingerprint differs')
    rows=load_arm_rows(args.decoded)
    used={p for p in route['entry']['visited'] if p<plan['entry']}|{p for c in route['children'] for p in c['visited']}
    validate_arm_rows(image,rows,used)
    for records in (plan['rows'],candidate['rows']):
        if len({r['pc'] for r in records})!=len(records):raise ValueError('duplicate planned decoder address')
        validate_arm_rows(image,{r['pc']:r for r in records},[r['pc'] for r in records])
    dependencies=[];prefix=[p for p in route['entry']['visited'] if p<plan['entry']]
    sp_effects,_=call_sp_evidence(rows,route)
    constant_states(image,rows,prefix,route['entry']['start'],plan['entry'],dependencies,call_sp_preserved=sp_effects)
    proofs={}
    for name,extra in [('accepted',[]),('candidate',candidate['rows'])]:
        critical=[[r['pc'],4] for r in plan['rows']+extra]+[[r['address'],r['width']] for r in plan['connected']['reads']]
        if name=='candidate':
            # Main-image literals/data need the same earlier-write exclusion as
            # code. Runtime stack/TCM reads have separate loader/write provenance.
            critical += [[r['address'],r['width']] for r in candidate['fault']['reads']
                         if 0x02000000<=r['address']<0x02000000+len(image)]
        proofs[name]=prior_state_certificate(image,rows,route,plan['entry'],critical)
    if dependencies:raise RuntimeError('unresolved carry-dependent prefix proof')
    args.out.mkdir(parents=True)
    record={'accepted':'PASS','candidate':'PASS','unknown_carry_dependencies':len(dependencies),
            'analysis_sha256':digest(args.analysis),'candidate_sha256':digest(args.candidate),
            'image_sha256':__import__('hashlib').sha256(image).hexdigest(),
            'certificate_source_sha256':digest(Path(__file__).with_name('arm9_loader_state.py')),
            'decoder_sha256':digest(args.decoded),'decoder_image_identity_verified':True,
            'decoder_guard_sha256':digest(Path(__file__).with_name('arm9_certificate_inputs.py')),
            'processor_encoding':'complete CP15 opcode1=0 selector validation','certificates':proofs,'original_execution_repeated':False}
    (args.out/'audit-private.json').write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({k:record[k] for k in ('accepted','candidate','unknown_carry_dependencies','processor_encoding','original_execution_repeated')},indent=2))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','analysis','candidate','run','route','decoded','out'):p.add_argument('--'+name,type=Path,required=True)
    audit(p.parse_args())
