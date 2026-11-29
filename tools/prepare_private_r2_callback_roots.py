"""Prepare one exact overlay from independently reviewed R2 callback callers."""
import argparse
import hashlib
import json
from pathlib import Path
import tempfile

import arm9_r2_callbacks as callbacks
import prepare_private_inline_switch_batch as batch

frontier=batch.frontier
rooted=frontier.rooted


def bind_review(request,review_bytes,resident,load):
    review=json.loads(review_bytes)
    if (hashlib.sha256(review_bytes).hexdigest()!=request['independent_review_sha256']
            or review.get('schema')!='ivalice-r2-object-callback-review-v1'
            or review.get('status')!='STATIC_REVIEWED_NOT_NEW_CALLBACK_EXECUTION'
            or review.get('resident_sha256')!=hashlib.sha256(resident).hexdigest()
            or review.get('resident_load')!=load or review.get('callee')!=request['contract']['callee']
            or review.get('callback_register')!=2 or review.get('record_callback_offset')!=0):
        raise ValueError('independent resident callback review binding differs')
    if not review.get('ranges'):raise ValueError('exact reviewed resident instruction ranges required')
    for row in review['ranges']:
        start,size=row['start'],row['size']
        if type(start) is not int or type(size) is not int:raise ValueError('integer reviewed instruction range required')
        offset=start-load
        if (start%4 or size%4 or size<=0 or not 0<=offset<=len(resident)-size
                or hashlib.sha256(resident[offset:offset+size]).hexdigest()!=row['sha256']):
            raise ValueError('reviewed resident instruction bytes differ')
    return review


def reproduce(parent,request,root):
    entries=[(r['address'],r['mode']) for r in request['reached_entries']]
    return callbacks.inspect(parent,request['bank'],request['identity'],entries,request['contract'],private_root=root)


def prepare(args):
    root=rooted.resident.checked(args.private_root or rooted.region.DEFAULT_ROOT)
    parent,out=[rooted.resident.checked(p,root) for p in (args.package,args.out)]
    if parent.parent!=root or out.parent!=root or out.exists():raise ValueError('immutable parent and fresh sibling required')
    if type(args.max_new_entries) is not int or not 1<=args.max_new_entries<=16384:raise ValueError('finite callback row budget required')
    before=(parent/'preparation.json').read_bytes();meta=json.loads(before)
    request_path=rooted.resident.checked(args.request,root);request_bytes=request_path.read_bytes();request=json.loads(request_bytes)
    review_path=rooted.resident.checked(request['independent_review'],root);review_bytes=review_path.read_bytes()
    bind_review(request,review_bytes,(parent/'image0.bin').read_bytes(),meta['images'][0]['load'])
    plan=reproduce(parent,request,root);fingerprint=batch.digest(plan)
    if args.expect_plan and fingerprint!=args.expect_plan:raise ValueError('stale R2 callback plan')
    seeds={(r['address'],r['mode']) for r in plan['typed_seeds']}
    if (plan.get('coverage_complete') is not True or not seeds or len(seeds)>256
            or any(mode!='arm' for _,mode in seeds) or len(seeds)!=plan['novel_count']):
        raise ValueError('complete exact-identity novel ARM callback seeds required')
    _,row,raw=batch.bind_rom(parent,meta,args.rom,[dict(identity=request['identity'])])[0]
    known=set()
    for name in plan['registration_banks']:
        if (parent/(name+'.bin')).read_bytes()!=raw:raise ValueError('callback registration payload differs')
        known.update(batch.inventory._dispatch(name,(parent/(name+'_dispatch.c')).read_text(),raw,row['runtime_start']))
    if seeds&known:raise ValueError('callback root already registered')
    extra=list(meta.get('extra_banks',[]));frontier.require_bank_capacity(extra)
    if args.plan_only:return dict(plan_sha256=fingerprint,novel_count=len(seeds),execution='NOT_RUN')
    translator=rooted.region.pinned_translator(args.source);out.mkdir()
    hashes,storage=rooted.resident.copy_parent_files(parent,out,rooted.region.parent_files(meta),meta)
    name='copy_cpu0_%d'%len(extra)
    with tempfile.TemporaryDirectory(prefix='r2-work-',dir=out) as temporary:
        closure=frontier.compile_inline_closure(translator,row,raw,seeds,known,name,Path(temporary),out,
            required=seeds,max_new_entries=args.max_new_entries,log_prefix='r2-callback')
    (out/(name+'_identity.c')).write_text('#include "runtime_arm.h"\nunsigned %s_static(void){return NDS_STATIC_CPU;}\n'%name)
    for filename,digest in hashes.items():
        if any(rooted.source.sha256((folder/filename).read_bytes())!=digest for folder in (parent,out)):
            raise ValueError('immutable callback parent/copy changed')
    if ((parent/'preparation.json').read_bytes()!=before or request_path.read_bytes()!=request_bytes
            or review_path.read_bytes()!=review_bytes or batch.digest(reproduce(parent,request,root))!=fingerprint):
        raise ValueError('callback request, review or parent plan changed')
    report=dict(schema='ivalice-reviewed-r2-callback-roots-v1',parent=str(parent),
        parent_preparation_sha256=rooted.source.sha256(before),request=request,request_path=str(request_path),
        request_sha256=rooted.source.sha256(request_bytes),review_sha256=rooted.source.sha256(review_bytes),
        plan=plan,plan_sha256=fingerprint,identity={k:row[k] for k in rooted.IDENTITY},bank=name,
        caller_input_claim='Reviewed statically registered argument windows in a positive rooted bank; no per-site execution witness or complete constructor CFG claim.',
        typed_seeds=[dict(address=a,mode=m) for a,m in sorted(closure['seeds'])],
        added_dispatch_entries=len(closure['novel']),passes=closure['passes'],filtering=closure['filtering'],
        parent_storage=storage,compiler_input_preloaded=False,live_validation_required=True,execution='NOT_RUN')
    bank={k:row[k] for k in rooted.IDENTITY}
    bank.update(id=name,cpu=0,source_kind='owned_rom_overlay',source_start=row['source_rom_offset'],
        entry_count=len(closure['novel']),root_evidence_kind='reviewed_r2_callback_cfg_entry',evidence=str(out/'r2-callback-roots.json'))
    extra.append(bank);rooted.region.bind_banks(out,extra)
    (out/'r2-callback-roots.json').write_text(json.dumps(report,indent=2))
    meta.update(extra_banks=extra,status='REVIEWED_R2_CALLBACK_GENERATED_NOT_RUN',current_preparation_operation='reviewed_r2_callback',reviewed_r2_callback=report)
    (out/'preparation.json').write_text(json.dumps(meta,indent=2))
    return report


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for key in ('package','out','source','request'):p.add_argument('--'+key,type=Path,required=True)
    p.add_argument('--private-root',type=Path);p.add_argument('--rom',type=Path,default=rooted.source.OWNED_ROM)
    p.add_argument('--max-new-entries',type=int,default=8192);p.add_argument('--expect-plan');p.add_argument('--plan-only',action='store_true')
    args=p.parse_args()
    if args.plan_only:result=prepare(args)
    else:
        with rooted.activity(args.private_root or rooted.region.DEFAULT_ROOT,'prepare'):result=prepare(args)
    print(json.dumps({k:result[k] for k in ('plan_sha256','added_dispatch_entries','novel_count','execution') if k in result}))


if __name__=='__main__':main()
