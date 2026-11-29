"""Prepare bounded ARM7 constant-link gaps in one already evidenced copied slice."""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

import prepare_private_resident_links as links
from private_overlay_coverage import prune_unused_empty_validations
from private_dev_copies import copied_target_allowed
from private_preparation_limits import require_bank_capacity
from retain_private_dev_boot import activity, checked


def verified_inputs(package, meta):
    """Read immutable source slices once; never infer a mapping across a gap."""
    initial,original=links.region.existing_keys(package,meta['images'],meta.get('extra_banks',[]),1)
    image=meta['images'][1];verified=[]
    for bank in meta.get('extra_banks',[]):
        if bank['cpu']!=1:
            continue
        if bank.get('source_kind') not in (None,'loader_image_copy'):
            continue
        name=bank['id']
        if not re.fullmatch(r'(?:copy|wram)_cpu1_\d+',name):
            raise ValueError('explicit CPU1 copied bank identifier required')
        raw=(package/(name+'.bin')).read_bytes()
        offset=bank['source_start']-image['load'];size=bank['size'];start=bank['runtime_start']
        if start==bank['source_start']:
            raise ValueError('CPU1 copied window must relocate; use the resident image route')
        if (not re.fullmatch(r'(?:copy|wram)_cpu1_\d+',name) or not copied_target_allowed(1,start,start,size) or
            not 8<=size<=16384 or len(raw)!=size or offset<0 or offset+size>len(original) or
            raw!=original[offset:offset+size]):
            raise ValueError('CPU1 copied bytes differ from original source range')
        if bank.get('source_kind')=='loader_image_copy' and (
                bank.get('source_image')!=1 or bank.get('source_sha256')!=hashlib.sha256(original).hexdigest() or
                bank.get('copy_sha256')!=hashlib.sha256(raw).hexdigest()):
            raise ValueError('CPU1 explicit copied source/version identity differs')
        header=(package/(name+'.toml')).read_text().partition('[[entry_point]]')[0].splitlines()
        for field in (f'id="{name}"','cpu="arm7"',f'load_address={start}',f'size={size}',
                      'authoritative_entry_points=true',f'sha1="{hashlib.sha1(raw).hexdigest()}"'):
            if [line for line in header if line.startswith(field.split('=')[0]+'=')]!=[field]:
                raise ValueError('CPU1 copied configuration identity differs')
        dispatch=(package/(name+'_dispatch.c')).read_text();keys=links.region.ext.dispatch_keys(dispatch)
        if len(keys)!=bank['entry_count'] or any(a%links.WIDTH[mode] or not start<=a<=start+size-links.WIDTH[mode]for a,mode in keys):
            raise ValueError('CPU1 copied dispatch extent differs')
        verified.append((bank,raw,keys))
    return initial,original,verified


def inventory(package, meta, selected_id, maximum=256, *, verified=None):
    if not 1 <= maximum <= 512:
        raise ValueError('bounded CPU1 window plan must contain 1..512 entries')
    if not re.fullmatch(r'(?:copy|wram)_cpu1_\d+',selected_id):
        raise ValueError('explicit CPU1 copied bank required')
    initial,original,verified=verified if verified is not None else verified_inputs(package,meta)
    selected=[item for item in verified if item[0]['id']==selected_id]
    if len(selected)!=1:
        raise ValueError('one verified CPU1 source window required')
    bank,raw,_=selected[0];start=bank['runtime_start'];delta=start-bank['source_start']
    group=[item for item in verified if item[0]['runtime_start']-item[0]['source_start']==delta]
    known={key for _,_,keys in group for key in keys if start<=key[0]<start+len(raw)}
    sources=[(package/(item[0]['id']+'.c')).read_text()for item in group]
    roots,references=links.collect_links(sources,known,raw,start,cpu=1)
    planned,plan=links.plan_gaps(known,roots,start,raw,maximum,8,terminals=True,cpu=1)
    report=dict(schema='ivalice-cpu1-copy-link-plan-v1',cpu=1,architecture='ARMv4T',parent_bank=selected_id,
                source_image_sha256=hashlib.sha256(original).hexdigest(),source_start=bank['source_start'],
                runtime_start=start,size=len(raw),copy_sha256=hashlib.sha256(raw).hexdigest(),
                matching_mapping_banks=len(group),resident_keys=len(initial),known_window_keys=len(known),
                missing_link_targets=len(roots),references=references,plan=plan,
                planned_by_mode=dict(Counter(mode for _,mode in planned)),execution='NOT_RUN')
    return report,raw,known,roots,planned


def batch_plan(package, meta, maximum=1024):
    """Deduplicate only within CPU1/source-image/relocation/mode identity.

    Every selected instruction remains inside one existing evidenced slice.
    Overlapping proposals share entries; disjoint slices are never joined into
    a larger compiler image. Complete planned blocks are selected atomically.
    """
    if not 1<=maximum<=4096:
        raise ValueError('CPU1 aggregate budget must contain 1..4096 entries')
    verified=verified_inputs(package,meta);windows=[];missing=set()
    for bank,raw,keys in verified[2]:
        report,raw,known,roots,planned=inventory(package,meta,bank['id'],512,verified=verified)
        delta=report['runtime_start']-report['source_start']
        thumb={key for key in planned if key[1]=='thumb'}
        missing.update((delta,a,mode)for a,mode in roots if mode=='thumb')
        if thumb:windows.append(dict(report=report,raw=raw,keys=thumb,delta=delta))
    assigned=set();selected=[]
    while windows:
        windows.sort(key=lambda row:(-len({(row['delta'],a,m)for a,m in row['keys']}-assigned),row['report']['size'],row['report']['parent_bank']))
        row=windows.pop(0);entries=set()
        for run in row['report']['plan']['runs']:
            if run['mode']!='thumb':continue
            block={(row['delta'],a,'thumb')for a in run['entries']}
            addition=block-assigned-{(row['delta'],a,'thumb')for a in entries}
            if len(assigned)+len(entries)+len(addition)>maximum:continue
            entries.update(a for _,a,_ in addition)
        if not entries:continue
        assigned.update((row['delta'],a,'thumb')for a in entries)
        selected.append(dict(report=row['report'],raw=row['raw'],entries=entries,delta=row['delta']))
    return dict(schema='ivalice-cpu1-batch-plan-v1',cpu=1,mode='thumb',source_image_sha256=hashlib.sha256(verified[1]).hexdigest(),
                verified_windows=len(verified[2]),relocation_groups=len({b['runtime_start']-b['source_start']for b,_,_ in verified[2]}),
                missing_thumb_targets=len(missing),selected_entries=len(assigned),selected_windows=len(selected),
                selected=[dict(parent_bank=row['report']['parent_bank'],runtime_start=row['report']['runtime_start'],
                               source_start=row['report']['source_start'],size=len(row['raw']),entries=sorted(row['entries']))for row in selected]),selected,missing


def translate_window(out, extra, translator, row, number):
    report,raw,entries=row['report'],row['raw'],row['entries'];name=f'copy_cpu1_{len(extra)}';mode=row.get('mode','thumb')
    kind=report.get('source_kind','loader_image_copy')
    if mode not in links.WIDTH or kind not in ('loader_image_copy','resident_initial_image'):
        raise ValueError('explicit CPU1 mode and source kind required')
    width=links.WIDTH[mode];start=report['runtime_start']
    if not entries or any(a%width or not start<=a<=start+len(raw)-width for a in entries):
        raise ValueError('whole same-mode CPU1 instructions required')
    if mode=='arm':
        from arm7_arm_coverage import instruction_kind
        if any(instruction_kind(int.from_bytes(raw[a-start:a-start+4],'little')) is None for a in entries):
            raise ValueError('CPU1 ARM generation requires positive ARMv4T instructions')
    if any((out/(name+suffix)).exists()for suffix in links.region.BANK_FILES):
        raise ValueError('fresh immutable CPU1 bank identifier required')
    with tempfile.TemporaryDirectory(prefix='cpu1-work-',dir=out)as directory:
        stage=Path(directory);binary=stage/(name+'.bin');config=stage/(name+'.toml');binary.write_bytes(raw)
        header=(f'[program]\nname="verified ARM7 copied links"\nid="{name}"\ncpu="arm7"\n'
                f'load_address={report["runtime_start"]}\nsize={len(raw)}\nentry_pc={min(entries)}\n'
                f'authoritative_entry_points=true\n[identity]\nsha1="{hashlib.sha1(raw).hexdigest()}"\n')
        def configuration(addresses):
            return header.replace(f'entry_pc={min(entries)}\n',f'entry_pc={min(addresses)}\n')+''.join(
                f'[[entry_point]]\naddr={a}\nmode="{mode}"\nname="mapped_{a:x}_{mode}"\nsize={width}\n'for a in sorted(addresses))
        config.write_text(configuration(entries))
        with(out/('cpu1-translation-%03d.log'%number)).open('x')as log:
            subprocess.run([str(translator),'--config',str(config),'--bin',str(binary),'--out',str(stage),
                            '--bank',name,'--validate-live-bytes','--inline-leaf-max-insns','0'],stdout=log,
                           stderr=subprocess.STDOUT,check=True,timeout=90,env=dict(os.environ,NDSRECOMP_NO_RELOC_SCAN='1'))
        dispatch=stage/(name+'_dispatch.c');text=dispatch.read_text();bad=links.region.rejected_rows(text,entries,mode)
        accepted=entries-bad
        if not accepted:
            return dict(parent_bank=report['parent_bank'],requested=len(entries),entries=0,rejected=len(bad)),set()
        final,removed=links.region.ext.restrict_dispatch(text,name,{(a,mode)for a in accepted})
        final,pruned=prune_unused_empty_validations(final);dispatch.write_text(final)
        if bad:(out/(name+'.translator-input.toml.txt')).write_text(config.read_text())
        config.write_text(configuration(accepted))
        (stage/(name+'_identity.c')).write_text(f'#include "runtime_arm.h"\nunsigned {name}_static(void){{return NDS_STATIC_CPU;}}\n')
        if not all((stage/(name+suffix)).is_file()for suffix in links.region.BANK_FILES):raise ValueError('missing CPU1 output')
        for suffix in links.region.BANK_FILES:(stage/(name+suffix)).rename(out/(name+suffix))
    extra.append(dict(id=name,cpu=1,source_kind=kind,source_image=1,source_start=report['source_start'],
                      runtime_start=report['runtime_start'],size=len(raw),source_sha256=report['source_image_sha256'],
                      copy_sha256=report['copy_sha256'],entry_count=len(accepted),evidence=str(out/row.get('evidence','cpu1-batch-plan.json'))))
    return dict(id=name,parent_bank=report['parent_bank'],mode=mode,requested=len(entries),entries=len(accepted),
                rejected=len(bad),removed_rows=removed,pruned=pruned),{(row['delta'],a,mode)for a in accepted}


def prepare_batch(args):
    root=checked(args.private_root or links.region.DEFAULT_ROOT);parent,out=[checked(p,root)for p in(args.package,args.out)]
    if parent.parent!=root or out.parent!=root or out.exists():raise ValueError('private parent and fresh sibling output required')
    before=(parent/'preparation.json').read_bytes();meta=json.loads(before)
    plan,selected,missing=batch_plan(parent,meta,args.max_new_entries)
    if args.plan_only:
        print(json.dumps({k:v for k,v in plan.items()if k!='selected'}));return plan
    if not selected:raise ValueError('no further complete CPU1 Thumb blocks in compatible windows')
    extra=list(meta.get('extra_banks',[]));require_bank_capacity(extra,len(selected));translator=links.region.pinned_translator(args.source)
    out.mkdir();hashes,storage=links.copy_parent_files(parent,out,links.region.parent_files(meta),meta)
    (out/'cpu1-batch-plan.json').write_text(json.dumps(plan,indent=2));generated=[];accepted=set()
    for number,row in enumerate(selected,1):
        result,keys=translate_window(out,extra,translator,row,number);generated.append(result)
        if accepted&keys:raise ValueError('CPU1 batch duplicated a source/mapping/mode key')
        accepted.update(keys)
    if not accepted:raise ValueError('no CPU1 batch proposal has usable validation')
    links.region.bind_banks(out,extra);meta['extra_banks']=extra
    after,_,remaining=batch_plan(out,meta,args.max_new_entries)
    for name,digest in hashes.items():
        if any(hashlib.sha256((folder/name).read_bytes()).hexdigest()!=digest for folder in(parent,out)):
            raise ValueError('immutable CPU1 batch parent input changed')
    if(parent/'preparation.json').read_bytes()!=before:raise ValueError('parent preparation changed')
    result=dict(schema='ivalice-cpu1-copy-link-batch-v2',cpu=1,mode='thumb',parent=str(parent),plan=plan,
                added_dispatch_entries=len(accepted),resolved_input_targets=len(missing&accepted),
                missing_targets_before=len(missing),missing_targets_after=len(remaining),
                new_missing_targets=len(remaining-missing),remaining_planned_entries=after['selected_entries'],
                generated=generated,total_banks_after=2+len(extra),parent_storage=storage,execution='NOT_RUN')
    meta.update(status='CPU1_STATIC_BATCH_GENERATED_NOT_RUN',current_preparation_operation='cpu1_copy_link_batch',cpu1_copy_link_batch=result)
    (out/'preparation.json').write_text(json.dumps(meta,indent=2));print(json.dumps({k:result[k]for k in(
        'added_dispatch_entries','resolved_input_targets','missing_targets_before','missing_targets_after','total_banks_after','execution')}));return result


def prepare(args):
    if getattr(args,'mode','thumb')!='thumb':
        raise ValueError('CPU1 generation is Thumb-only; ARM awaits positive ARMv4T decoding')
    root=checked(args.private_root or links.region.DEFAULT_ROOT)
    parent,out=[checked(p,root)for p in(args.package,args.out)]
    if parent.parent!=root or out.parent!=root or out.exists():
        raise ValueError('private parent and fresh sibling output required')
    before=(parent/'preparation.json').read_bytes();meta=json.loads(before)
    report,raw,known,roots,planned=inventory(parent,meta,args.bank,args.max_new_entries)
    selected_mode=getattr(args,'mode','thumb')
    planned={key for key in planned if key[1]==selected_mode}
    report.update(selected_mode=selected_mode,planned_by_mode=dict(Counter(mode for _,mode in planned)))
    if not planned:
        raise ValueError('no complete CPU1 link blocks fit this evidenced slice')
    modes=sorted({mode for _,mode in planned});extra=list(meta.get('extra_banks',[]));require_bank_capacity(extra,len(modes))
    if args.plan_only:
        print(json.dumps({k:report[k]for k in('cpu','parent_bank','missing_link_targets','planned_by_mode')}));return report
    translator=links.region.pinned_translator(args.source);out.mkdir()
    hashes,storage=links.copy_parent_files(parent,out,links.region.parent_files(meta),meta)
    (out/'cpu1-link-plan.json').write_text(json.dumps(report,indent=2));generated=[]
    for mode in modes:
        entries={a for a,m in planned if m==mode};name=f'copy_cpu1_{len(extra)}'
        binary=out/(name+'.bin');config=out/(name+'.toml');binary.write_bytes(raw)
        header=(f'[program]\nname="verified ARM7 copied links"\nid="{name}"\ncpu="arm7"\n'
                f'load_address={report["runtime_start"]}\nsize={len(raw)}\nentry_pc={min(entries)}\n'
                f'authoritative_entry_points=true\n[identity]\nsha1="{hashlib.sha1(raw).hexdigest()}"\n')
        config.write_text(header+''.join(f'[[entry_point]]\naddr={a}\nmode="{mode}"\nname="mapped_{a:x}_{mode}"\nsize={links.WIDTH[mode]}\n'for a in sorted(entries)))
        with(out/('translate-'+name+'.log')).open('x')as log:
            subprocess.run([str(translator),'--config',str(config),'--bin',str(binary),'--out',str(out),
                            '--bank',name,'--validate-live-bytes','--inline-leaf-max-insns','0'],stdout=log,
                           stderr=subprocess.STDOUT,check=True,timeout=90,env=dict(os.environ,NDSRECOMP_NO_RELOC_SCAN='1'))
        dispatch=out/(name+'_dispatch.c');text=dispatch.read_text();bad=links.region.rejected_rows(text,entries,mode)
        valid={(a,mode)for a in entries-bad}
        if not valid:
            raise ValueError('no CPU1 proposal has usable same-mode validation')
        text,removed=links.region.ext.restrict_dispatch(text,name,valid);text,pruned=prune_unused_empty_validations(text)
        dispatch.write_text(text)
        # Retain exact translator input; config remains the reproducible proposal,
        # metadata and dispatch count only the rows actually registered.
        if bad:(out/(name+'.translator-input.toml.txt')).write_text(config.read_text())
        config.write_text(header.replace(f'entry_pc={min(entries)}\n',f'entry_pc={min(a for a,_ in valid)}\n')+
                          ''.join(f'[[entry_point]]\naddr={a}\nmode="{mode}"\nname="mapped_{a:x}_{mode}"\nsize={links.WIDTH[mode]}\n'for a,_ in sorted(valid)))
        (out/(name+'_identity.c')).write_text(f'#include "runtime_arm.h"\nunsigned {name}_static(void){{return NDS_STATIC_CPU;}}\n')
        if not all((out/(name+suffix)).is_file()for suffix in links.region.BANK_FILES):raise ValueError('missing CPU1 output')
        extra.append(dict(id=name,cpu=1,source_kind='loader_image_copy',source_image=1,
                          source_start=report['source_start'],runtime_start=report['runtime_start'],size=len(raw),
                          source_sha256=report['source_image_sha256'],copy_sha256=report['copy_sha256'],entry_count=len(valid),
                          evidence=str(out/'cpu1-link-plan.json')))
        generated.append(dict(id=name,mode=mode,entries=len(valid),rejected=len(bad),removed_rows=removed,pruned=pruned))
    links.region.bind_banks(out,extra)
    for name,digest in hashes.items():
        if any(hashlib.sha256((folder/name).read_bytes()).hexdigest()!=digest for folder in(parent,out)):
            raise ValueError('parent/immutable copied input changed')
    if(parent/'preparation.json').read_bytes()!=before:raise ValueError('parent preparation changed')
    result=dict(report,added_dispatch_entries=sum(x['entries']for x in generated),generated=generated,
                total_banks_after=2+len(extra),parent=str(parent),parent_storage=storage)
    meta.update(extra_banks=extra,status='CPU1_STATIC_LINKS_GENERATED_NOT_RUN',current_preparation_operation='cpu1_copy_link_batch',cpu1_copy_link_batch=result)
    (out/'preparation.json').write_text(json.dumps(meta,indent=2));print(json.dumps({k:result[k]for k in('cpu','added_dispatch_entries','total_banks_after','execution')}));return result


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in('package','out','source'):parser.add_argument('--'+name,required=True,type=Path)
    choice=parser.add_mutually_exclusive_group(required=True)
    choice.add_argument('--bank');choice.add_argument('--all-windows',action='store_true')
    parser.add_argument('--private-root',type=Path)
    parser.add_argument('--mode',choices=('thumb',),default='thumb')
    parser.add_argument('--max-new-entries',type=int,default=256);parser.add_argument('--plan-only',action='store_true')
    args=parser.parse_args()
    action=prepare_batch if args.all_windows else prepare
    if args.plan_only:action(args)
    else:
        with activity(args.private_root or links.region.DEFAULT_ROOT,'prepare'):action(args)


if __name__=='__main__':main()
