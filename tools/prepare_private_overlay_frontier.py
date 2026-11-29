"""Discover native overlay code from one observed, source-bound live frontier.

Compiler input is never preloaded into guest RAM. Flow discovery and all later
live instruction/dependency validation retain their ordinary behavior.
"""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import subprocess
import tempfile

from arm_inline_switch_roots import collect as inline_switch_roots
import prepare_private_overlay_roots as rooted
from private_overlay_lineage import bind_lineage
from private_overlay_coverage import prune_unused_empty_validations
from private_preparation_limits import require_bank_capacity
from retain_private_dev_boot import activity, checked


def bound_overlay_rows(package):
    with rooted.source.OWNED_ROM.open('rb') as stream:
        return rooted.source.read_overlay_initializer_roots(stream,(package/'boot_header.bin').read_bytes(),rooted.source.ROM_SHA256)['overlays']


def compile_inline_closure(translator,row,raw,seeds,known,name,work,out,*,required=None,max_new_entries=8192,
                           log_prefix='observed-overlay-translation',call_budget=None):
    """Shared bounded translator/inline closure, without any guest execution."""
    seeds=set(seeds);required=set(seeds if required is None else required);passes=[]
    if not seeds or len(seeds)>256:raise ValueError('inline overlay root budget exceeded')
    for number in range(16):
        if call_budget is not None:
            if call_budget['remaining']<1:raise ValueError('aggregate translator call budget exhausted')
            call_budget['remaining']-=1
        stage=work/('pass-%02d'%number);stage.mkdir();(stage/(name+'.bin')).write_bytes(raw)
        roots=[dict(address=address,mode=selected_mode) for address,selected_mode in sorted(seeds)]
        rooted.write_config(stage/(name+'.toml'),name,row,raw,roots)
        with (out/(log_prefix+'-%02d.log'%number)).open('x') as log:
            subprocess.run([str(translator),'--config',str(stage/(name+'.toml')),'--bin',str(stage/(name+'.bin')),
                            '--out',str(stage),'--bank',name,'--validate-live-bytes','--inline-leaf-max-insns','0'],
                           stdout=log,stderr=subprocess.STDOUT,check=True,timeout=90,
                           env=dict(os.environ,NDSRECOMP_NO_RELOC_SCAN='1'))
        dispatch=stage/(name+'_dispatch.c')
        text,valid,filtering=rooted.filter_dispatch(dispatch.read_text(),name,roots,row['runtime_start'],len(raw))
        cases,sites=inline_switch_roots((stage/(name+'.c')).read_text(),valid,raw,row['runtime_start'])
        additional={(address,'arm') for address in cases}-seeds
        passes.append(dict(seeds=len(seeds),valid_rows=len(valid),inline_switches=sites,new_case_seeds=len(additional)))
        if additional:
            if len(seeds|additional)>256:raise ValueError('inline overlay root budget exceeded')
            seeds.update(additional);continue
        novel=valid-known
        if not required<=novel or not 1<=len(novel)<=max_new_entries:
            raise ValueError('actual frontier and bounded novel overlay entries required: '
                             'frontier_present=%s valid=%d novel=%d budget=%d' %
                             (required<=novel,len(valid),len(novel),max_new_entries))
        text,removed=rooted.region.ext.restrict_dispatch(text,name,novel)
        text,pruned=prune_unused_empty_validations(text);dispatch.write_text(text)
        for suffix in ('.bin','.toml','.c','_dispatch.c','.h'):(stage/(name+suffix)).rename(out/(name+suffix))
        break
    else:raise ValueError('inline switch closure exceeded sixteen translator passes')
    return dict(valid=valid,novel=novel,seeds=seeds,passes=passes,filtering=filtering,removed=removed,pruned=pruned)


def exact_overlay_keys(parent,meta,row,raw):
    known=set();legacy_rows=None
    for bank in meta.get('extra_banks',[]):
        same=all(bank.get(field)==row[field] for field in rooted.IDENTITY if field!='overlay_table_index')
        if bank.get('cpu')==0 and bank.get('source_kind')=='owned_rom_overlay' and same:
            if 'overlay_table_index' not in bank:
                if legacy_rows is None:legacy_rows=bound_overlay_rows(parent)
                matched=[candidate for candidate in legacy_rows if all(candidate.get(field)==row[field] for field in rooted.IDENTITY if field!='overlay_table_index')]
                if len(matched)!=1 or matched[0].get('overlay_table_index')!=row['overlay_table_index']:
                    raise ValueError('legacy overlay lacks a unique bound table row')
            elif bank['overlay_table_index']!=row['overlay_table_index']:continue
            if (parent/(bank['id']+'.bin')).read_bytes()!=raw:raise ValueError('prior exact overlay input differs')
            text=(parent/(bank['id']+'_dispatch.c')).read_text();keys=rooted.region.ext.dispatch_keys(text)
            for selected_mode in rooted.resident.WIDTH:
                if rooted.region.rejected_rows(text,{a for a,m in keys if m==selected_mode},selected_mode):
                    raise ValueError('prior exact overlay has incomplete validation')
            known.update(keys)
    return known


def prepare(args):
    root=checked(args.private_root or rooted.region.DEFAULT_ROOT)
    parent,run,out=[checked(path,root) for path in (args.package,args.run,args.out)]
    evidence=checked(args.evidence,root)
    origin=checked(getattr(args,'observation_package',None) or parent,root)
    if parent.parent!=root or run.parent!=origin or out.parent!=root or out.exists():
        raise ValueError('private parent/run and fresh sibling output required')
    if type(args.max_new_entries) is not int or not 1<=args.max_new_entries<=65536:
        raise ValueError('bounded overlay discovery budget required')
    before=(parent/'preparation.json').read_bytes();meta=json.loads(before)
    evidence_bytes=evidence.read_bytes();observation=json.loads(evidence_bytes)
    lineage=None
    if origin!=parent:
        if getattr(args,'guard_source_bank',None):
            raise ValueError('older guard proofs are not admitted across preparations')
        lineage=bind_lineage(parent,origin,run,evidence,root)
    prefix=rooted.source.observed_prefix(origin,run)
    if (observation.get('observation_kind')!='live_frontier_prefix'
            or checked(observation.get('origin_run',''),root)!=run or observation.get('frontier_prefix')!=prefix):
        raise ValueError('same requested run and exact live frontier prefix required')
    # Reuses complete ROM/header/FAT/payload identity and exact retained live
    # prefix checks. It does not infer that the whole overlay loaded/executed.
    row,raw=rooted.source.load_overlay(origin,run,evidence)
    if (row['pc'],row['thumb'])!=(prefix['pc'],prefix['thumb']):raise ValueError('requested frontier PC or mode differs')
    mode='thumb' if row['thumb'] else 'arm';key=(row['pc'],mode)
    known=exact_overlay_keys(parent,meta,row,raw)
    if key in known:raise ValueError('observed exact overlay frontier already registered')
    extra=list(meta.get('extra_banks',[]));require_bank_capacity(extra)
    seeds={key};passes=[];guard_proof=None
    if getattr(args,'guard_source_bank',None):
        import observed_guard_cases
        extra_seeds,guard_proof=observed_guard_cases.certify(parent,meta,row,raw,run,key,args.guard_source_bank)
        seeds.update(extra_seeds)
    translator=rooted.region.pinned_translator(args.source)
    out.mkdir();hashes,storage=rooted.resident.copy_parent_files(parent,out,rooted.region.parent_files(meta),meta)
    name='copy_cpu0_%d'%len(extra)
    with tempfile.TemporaryDirectory(prefix='overlay-work-',dir=out) as temporary:
        work=checked(temporary,out)
        closure=compile_inline_closure(translator,row,raw,seeds,known,name,work,out,
            required=seeds if guard_proof is not None else {key},max_new_entries=args.max_new_entries)
        seeds,passes=closure['seeds'],closure['passes']
        valid,novel=closure['valid'],closure['novel']
        filtering,removed,pruned=closure['filtering'],closure['removed'],closure['pruned']
    (out/(name+'_identity.c')).write_text('#include "runtime_arm.h"\nunsigned %s_static(void){return NDS_STATIC_CPU;}\n'%name)
    if not all((out/(name+suffix)).is_file() for suffix in rooted.region.BANK_FILES):raise ValueError('missing rooted overlay output')
    bank={field:row[field] for field in rooted.IDENTITY}
    bank.update(id=name,cpu=0,source_kind='owned_rom_overlay',source_start=row['source_rom_offset'],entry_count=len(novel),
                root_evidence_kind='observed_frontier_cfg_entry',evidence=str(out/'observed-overlay-root.json'))
    extra.append(bank);rooted.region.bind_banks(out,extra)
    for filename,digest in hashes.items():
        if any(rooted.source.sha256((folder/filename).read_bytes())!=digest for folder in (parent,out)):
            raise ValueError('immutable observed-overlay parent input changed')
    if (parent/'preparation.json').read_bytes()!=before or evidence.read_bytes()!=evidence_bytes:raise ValueError('parent preparation or frontier evidence changed')
    result=dict(schema='ivalice-observed-overlay-root-v1',parent=str(parent),parent_preparation_sha256=rooted.source.sha256(before),
                origin_run=str(run),evidence=str(evidence),
                identity={field:row[field] for field in rooted.IDENTITY},root=dict(address=key[0],mode=mode),
                prior_exact_overlay_keys=len(known),discovered_valid_keys=len(valid),added_dispatch_entries=len(novel),
                added_by_mode=dict(Counter(m for _,m in novel)),filtering=filtering,duplicate_rows_removed=removed,
                pruned_empty_arrays=pruned,total_banks_after=2+len(extra),parent_storage=storage,
                translator_passes=passes,typed_seeds=[dict(address=a,mode=m) for a,m in sorted(seeds)],
                compiler_input_preloaded=False,live_validation_required=True,execution='NOT_RUN')
    if lineage is not None:
        if bind_lineage(parent,origin,run,evidence,root)!=lineage:
            raise ValueError('observation provenance changed during preparation')
        result['observation_lineage']=lineage
    if guard_proof is not None:result['guard_cases']=guard_proof
    (out/'observed-overlay-root.json').write_text(json.dumps(result,indent=2))
    meta.update(extra_banks=extra,status='OBSERVED_OVERLAY_CFG_GENERATED_NOT_RUN',
                current_preparation_operation='observed_overlay_cfg',observed_overlay_cfg=result)
    (out/'preparation.json').write_text(json.dumps(meta,indent=2))
    print(json.dumps({k:result[k] for k in ('prior_exact_overlay_keys','discovered_valid_keys','added_dispatch_entries','added_by_mode','total_banks_after','execution')}));return result


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('package','run','out','source','evidence'):parser.add_argument('--'+name,type=Path,required=True)
    parser.add_argument('--private-root',type=Path);parser.add_argument('--max-new-entries',type=int,default=8192)
    parser.add_argument('--observation-package',type=Path,help='original stop package, the direct predecessor of an observed-overlay or inline-switch extension')
    parser.add_argument('--guard-source-bank',help='optional exact-source guarded ARM jump-table bank; the last executed jump must match')
    args=parser.parse_args()
    with activity(args.private_root or rooted.region.DEFAULT_ROOT,'prepare'):prepare(args)


if __name__=='__main__':main()
