"""Prepare only positively supported ARM7 ARM rows with existing emitted incoming links."""
import argparse
import hashlib
import json
from pathlib import Path

import arm7_arm_coverage as coverage
import prepare_private_cpu1_links as cpu1
from private_preparation_limits import require_bank_capacity
from retain_private_dev_boot import activity, checked


def plan(package, meta, maximum=1024):
    if type(maximum) is not int or not 1<=maximum<=4096:
        raise ValueError('positive ARM7 batch budget must contain 1..4096 rows')
    initial, original, copies=cpu1.verified_inputs(package,meta)
    report=coverage.inspect(package)
    by_name={bank['id']:(bank,raw) for bank,raw,_ in copies}
    digest=hashlib.sha256(original).hexdigest();rows=[];assigned=set()
    groups=[(None,report['resident'])]+list(report['copies'].items())
    for delta,mapping in groups:
        for name,addresses in sorted(mapping['selected'].items()):
            if delta is None:
                load=meta['images'][1]['load'];raw=original;source=load;kind='resident_initial_image';shift=0
                if len(initial)+len(addresses)>cpu1.links.region.ext.MAX_BANK_ENTRIES:
                    raise ValueError('CPU1 resident entry capacity exceeded')
            else:
                bank,raw=by_name[name];load=bank['runtime_start'];source=bank['source_start'];kind='loader_image_copy';shift=int(delta)
                if load-source!=shift:raise ValueError('ARM7 relocation identity differs')
            entries=set(addresses[:max(0,maximum-len(assigned))])
            if not entries:continue
            keys={(kind,shift,a,'arm') for a in entries}
            if assigned&keys:raise ValueError('duplicate positive ARM7 identity')
            assigned.update(keys)
            rows.append(dict(mode='arm',delta=shift,raw=raw,entries=entries,evidence='cpu1-positive-arm-plan.json',
                report=dict(parent_bank=name,source_kind=kind,runtime_start=load,source_start=source,
                            source_image_sha256=digest,copy_sha256=hashlib.sha256(raw).hexdigest())))
    return dict(schema='ivalice-cpu1-positive-arm-plan-v1',cpu=1,mode='arm',inventory=report,
                maximum_new_entries=maximum,selected_entries=len(assigned),selected_windows=len(rows),
                selected=[dict(row['report'],entries=sorted(row['entries']),size=len(row['raw'])) for row in rows]),rows


def prepare(args):
    root=checked(args.private_root or cpu1.links.region.DEFAULT_ROOT)
    parent,out=[checked(p,root) for p in (args.package,args.out)]
    if parent.parent!=root or out.parent!=root or out.exists():
        raise ValueError('private parent and fresh sibling output required')
    before=(parent/'preparation.json').read_bytes();meta=json.loads(before)
    names=cpu1.links.region.parent_files(meta)
    proposal,rows=plan(parent,meta,args.max_new_entries)
    if args.plan_only:
        print(json.dumps(proposal,indent=2));return proposal
    if not rows:raise ValueError('no positive ARM7 ARM candidates')
    extra=list(meta.get('extra_banks',[]));require_bank_capacity(extra,len(rows))
    translator=cpu1.links.region.pinned_translator(args.source)
    out.mkdir();hashes,storage=cpu1.links.copy_parent_files(parent,out,names,meta)
    (out/'cpu1-positive-arm-plan.json').write_text(json.dumps(proposal,indent=2))
    generated=[]
    for number,row in enumerate(rows,1):
        result,_=cpu1.translate_window(out,extra,translator,row,number);generated.append(result)
    added=sum(row['entries'] for row in generated)
    if not added:raise ValueError('no positive ARM7 rows survived validation')
    cpu1.links.region.bind_banks(out,extra);meta['extra_banks']=extra
    # The read-only inventory deliberately consumes published metadata, so write
    # a temporary complete manifest before checking the actual emitted delta.
    manifest=out/'preparation.json';manifest.write_text(json.dumps(meta,indent=2))
    after,remaining=plan(out,meta,args.max_new_entries)
    for name,digest in hashes.items():
        if any(hashlib.sha256((folder/name).read_bytes()).hexdigest()!=digest for folder in (parent,out)):
            raise ValueError('immutable positive ARM7 parent input changed')
    if (parent/'preparation.json').read_bytes()!=before:raise ValueError('parent preparation changed')
    result=dict(schema='ivalice-cpu1-positive-arm-batch-v1',cpu=1,mode='arm',parent=str(parent),
                parent_preparation_sha256=hashlib.sha256(before).hexdigest(),plan=proposal,generated=generated,
                added_dispatch_entries=added,remaining_positive_entries=after['selected_entries'],
                remaining_inventory=after['inventory'],total_banks_after=2+len(extra),
                parent_storage=storage,execution='NOT_RUN')
    meta.update(status='CPU1_POSITIVE_ARM_GENERATED_NOT_RUN',current_preparation_operation='cpu1_positive_arm',cpu1_positive_arm=result)
    manifest.write_text(json.dumps(meta,indent=2))
    print(json.dumps({k:result[k] for k in ('added_dispatch_entries','remaining_positive_entries','total_banks_after','execution')}))
    return result


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('package','out','source'):parser.add_argument('--'+name,type=Path,required=True)
    parser.add_argument('--private-root',type=Path)
    parser.add_argument('--max-new-entries',type=int,default=1024)
    parser.add_argument('--plan-only',action='store_true')
    args=parser.parse_args()
    if args.plan_only:prepare(args)
    else:
        with activity(args.private_root or cpu1.links.region.DEFAULT_ROOT,'prepare'):prepare(args)


if __name__=='__main__':main()
