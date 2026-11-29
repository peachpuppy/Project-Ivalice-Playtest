"""Optional fresh multi-overlay ARM inline case child; source generation only."""
from arm9_inline_switch_patterns import CALLBACK_PATTERNS, REPLAYED_PATTERNS, TASK_PATTERNS
import argparse
import hashlib
import json
from pathlib import Path
import struct
import tempfile

import arm9_inline_switch_inventory as inventory
import prepare_private_overlay_frontier as frontier

rooted=frontier.rooted


def digest(value):
    return hashlib.sha256(json.dumps(value,sort_keys=True,separators=(',',':')).encode()).hexdigest()


def plan(parent,meta,root,*,case_pattern='adjacent',callback_anchor_bank=None,_ancestors=(),_proof_cache=None):
    if callback_anchor_bank is not None and case_pattern not in CALLBACK_PATTERNS:
        raise ValueError('callback anchor requires field callback mode')
    if case_pattern in TASK_PATTERNS:
        import static_task_callbacks as tasks
        result=tasks.inspect(parent,meta,root,callback_anchor_bank,ancestors=_ancestors,proof_cache=_proof_cache,
                             memory_setup=case_pattern=='r1_task_memory_entries',nested=case_pattern=='r1_nested_task_entries')
        groups=result['groups']
    elif case_pattern=='r2_factory_arguments':
        import static_r2_factory_callbacks as factory
        result=factory.inspect(parent,meta,root,callback_anchor_bank,ancestors=_ancestors,proof_cache=_proof_cache)
        groups=result['groups']
    elif case_pattern=='r1_c8_callbacks':
        import static_c8_callbacks as c8
        result=c8.inspect(parent,meta,root,callback_anchor_bank,ancestors=_ancestors,proof_cache=_proof_cache)
        groups=result['groups']
    elif case_pattern=='indexed_event_callbacks':
        import static_event_callbacks as events
        result=events.inspect(parent,meta,root,callback_anchor_bank,ancestors=_ancestors,proof_cache=_proof_cache)
        groups=result['groups']
    elif case_pattern=='r1_fifo_channel':
        if callback_anchor_bank is not None:
            raise ValueError('FIFO callbacks bind the resident channel table directly')
        import static_fifo_callbacks as fifo
        result=fifo.inspect(parent,meta,root,ancestors=_ancestors,proof_cache=_proof_cache)
        groups=result['groups']
    elif case_pattern=='r1_paired_task_fields':
        import static_paired_task_fields as paired
        result=paired.inspect(parent,meta,root,callback_anchor_bank,ancestors=_ancestors,proof_cache=_proof_cache)
        groups=result['groups']
    elif case_pattern=='r1_callback_field':
        import static_field_callbacks as callbacks
        result=callbacks.inspect(parent,meta,root,callback_anchor_bank)
        groups=result['groups']
    elif case_pattern=='stack_reload_bhi':
        import static_stack_switch as stack
        result=stack.inspect(parent,meta,root)
        groups=result['groups']
    elif case_pattern in ('signed_two_bound','signed_two_bound_mov_zero','signed_two_bound_ldr_word'):
        import static_signed_switch as signed
        variants={'signed_two_bound':None,'signed_two_bound_mov_zero':'mov_zero','signed_two_bound_ldr_word':'ldr_word'}
        result=signed.inspect(parent,meta,root,interposed=variants[case_pattern])
        groups=result['groups']
    elif case_pattern=='cmp_mov_zero':
        import arm9_move_switch_inventory as moves
        result=moves.inspect(parent,private_root=root,_ancestors=_ancestors,_proof_cache=_proof_cache)
        groups=[dict(g,novelty_known=True,novel_case_count=len(g['novel_case_heads']),
                     novel_case_roots=g['novel_case_heads']) for g in result['groups'] if g['novel_case_heads']]
    elif case_pattern=='adjacent':
        result=inventory.inspect(parent,meta,private_root=root,_ancestors=_ancestors,_proof_cache=_proof_cache)
        groups=[g for g in result['groups'] if g['identity']['source_kind']=='owned_rom_overlay'
                and g['novelty_known'] and g['novel_case_count']]
    else:raise ValueError('supported finite case pattern required')
    for group in groups:
        roots={(r['address'],r['mode']) for r in group['novel_case_roots']}
        if len(roots)!=group['novel_case_count'] or any(m!='arm' for _,m in roots) or len(roots)>256:
            raise ValueError('bounded proven novel ARM case seeds required')
    return result,groups,digest(groups)


def bind_rom(parent,meta,rom,groups):
    """Same pinned ROM/header/FAT/payload and resident-byte checks as preparers."""
    expected=(parent/'boot_header.bin').read_bytes();payloads=[]
    with rom.open('rb') as stream:
        total,header,table,fat=rooted.source._read_overlay_tables(stream,expected,rooted.source.ROM_SHA256)
        if meta.get('ROM_sha256')!=rooted.source.ROM_SHA256:raise ValueError('parent ROM identity differs')
        offset,_,load,size=struct.unpack_from('<4I',header,0x20)
        if (load,size)!=(meta['images'][0]['load'],meta['images'][0]['bytes']) or rooted.source.read_exact(stream,offset,size,total)!=(parent/'image0.bin').read_bytes():
            raise ValueError('original resident image differs from bound ROM')
        for group in groups:
            expected=group['identity']
            row,raw,_,_,_=rooted.source._read_overlay_payload(stream,total,header,table,fat,expected['overlay_table_index'])
            if any(row.get(k)!=expected[k] for k in rooted.IDENTITY):raise ValueError('planned overlay identity differs from bound ROM')
            payloads.append((group,row,raw))
        if rooted.source._source_sha256(stream)!=rooted.source.ROM_SHA256:raise ValueError('ROM changed during batch binding')
    return payloads


def prepare(args):
    root=rooted.resident.checked(args.private_root or rooted.region.DEFAULT_ROOT)
    parent,out=[rooted.resident.checked(path,root) for path in (args.package,args.out)]
    if parent.parent!=root or out.parent!=root or out.exists():raise ValueError('immutable parent and fresh sibling child required')
    for value,upper in ((args.max_new_entries,65536),(args.max_per_identity,32768),(args.max_translator_calls,256)):
        if type(value) is not int or not 1<=value<=upper:raise ValueError('finite batch/per-identity/call bounds required')
    before=(parent/'preparation.json').read_bytes();meta=json.loads(before)
    case_pattern=getattr(args,'case_pattern','adjacent')
    options=dict(case_pattern=case_pattern,callback_anchor_bank=getattr(args,'callback_anchor_bank',None))
    scanned,groups,fingerprint=plan(parent,meta,root,**options)
    if args.expect_plan and args.expect_plan!=fingerprint:raise ValueError('stale plan fingerprint; child not created')
    summary=dict(plan_sha256=fingerprint,identities=len(groups),proven_case_seeds=sum(g['novel_case_count'] for g in groups),
                 inventory_complete=scanned['novelty_complete'],execution='NOT_RUN')
    if not groups:return dict(status='NO_PROVEN_NOVEL_CASES_NO_CHILD',**summary)
    if summary['proven_case_seeds']>args.max_new_entries:raise ValueError('case seeds exceed aggregate entry budget')
    if any(g['novel_case_count']>args.max_per_identity for g in groups):raise ValueError('case seeds exceed per-identity entry budget')
    extra=list(meta.get('extra_banks',[]));frontier.require_bank_capacity(extra,len(groups))
    payloads=bind_rom(parent,meta,args.rom,groups)
    names=rooted.region.parent_files(meta)
    main=(parent/'private_main.c').read_text()
    if not all(hook in main for hook in ('#include "extra_banks.inc"','private_bind_banks(&p);','private_release_banks();')):
        raise ValueError('immutable bank registration hooks required')
    if any(not rooted.resident.checked(parent/name,root).is_file() for name in names):raise ValueError('immutable parent input missing/compacted')
    if (parent/'preparation.json').read_bytes()!=before:raise ValueError('parent changed during planning')
    if args.plan_only:return dict(status='PLAN_ONLY_NO_CHILD',groups=groups,**summary)
    translator=rooted.region.pinned_translator(args.source)
    out.mkdir();hashes,storage=rooted.resident.copy_parent_files(parent,out,names,meta)
    generated=[];total=0;budget={'remaining':args.max_translator_calls}
    with tempfile.TemporaryDirectory(prefix='inline-batch-work-',dir=out) as temporary:
        work=Path(temporary)
        for group,row,raw in payloads:
            name='copy_cpu0_%d'%len(extra);stage=work/name;stage.mkdir()
            seeds={(r['address'],r['mode']) for r in group['novel_case_roots']}
            # Reconstruct all exact same-version registrations; report counts alone
            # are never used as a membership oracle.
            known=set()
            for bank_id in group['registration_banks']:
                if (parent/(bank_id+'.bin')).read_bytes()!=raw:raise ValueError('same-version parent payload changed')
                known.update(inventory._dispatch(bank_id,(parent/(bank_id+'_dispatch.c')).read_text(),raw,row['runtime_start']))
            if seeds&known:raise ValueError('plan became stale: seed already registered')
            remaining=min(args.max_per_identity,args.max_new_entries-total)
            closure=frontier.compile_inline_closure(translator,row,raw,seeds,known,name,stage,out,
                required=seeds,max_new_entries=remaining,log_prefix='inline-'+name,call_budget=budget)
            novel=closure['novel'];total+=len(novel)
            (out/(name+'_identity.c')).write_text('#include "runtime_arm.h"\nunsigned %s_static(void){return NDS_STATIC_CPU;}\n'%name)
            bank={k:row[k] for k in rooted.IDENTITY}
            bank.update(id=name,cpu=0,source_kind='owned_rom_overlay',source_start=row['source_rom_offset'],entry_count=len(novel),
                        root_evidence_kind=('static_field_callback_cfg_entry' if case_pattern in CALLBACK_PATTERNS else 'inline_switch_case_cfg_entry'),evidence=str(out/'inline-switch-batch.json'))
            extra.append(bank)
            generated.append(dict(id=name,identity={k:row[k] for k in rooted.IDENTITY},case_seed_proof=group,
                typed_seeds=[dict(address=a,mode=m) for a,m in sorted(closure['seeds'])],
                added_dispatch_entries=len(novel),passes=closure['passes'],filtering=closure['filtering']))
    if not total:raise ValueError('zero net coverage; no child manifest published')
    for name,sha in hashes.items():
        if any(rooted.source.sha256((folder/name).read_bytes())!=sha for folder in (parent,out)):
            raise ValueError('immutable parent/copy changed; no child manifest published')
    if (parent/'preparation.json').read_bytes()!=before or plan(parent,meta,root,**options)[2]!=fingerprint:
        raise ValueError('parent plan/evidence changed; no child manifest published')
    rooted.region.bind_banks(out,extra)
    report=dict(schema='ivalice-inline-switch-batch-v1',parent=str(parent),parent_preparation_sha256=rooted.source.sha256(before),
        parent_storage=storage,groups=generated,added_dispatch_entries=total,translator_calls=args.max_translator_calls-budget['remaining'],
        compiler_input_preloaded=False,live_validation_required=True,**summary)
    if case_pattern in CALLBACK_PATTERNS:report['callback_anchor_bank']=options['callback_anchor_bank']
    if case_pattern!='adjacent':report['case_pattern']=case_pattern
    (out/'inline-switch-batch.json').write_text(json.dumps(report,indent=2))
    meta.update(extra_banks=extra,status='INLINE_SWITCH_BATCH_GENERATED_NOT_RUN',current_preparation_operation='inline_switch_batch',inline_switch_batch=report)
    (out/'preparation.json').write_text(json.dumps(meta,indent=2))  # Publication is last.
    return report


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for key in ('package','out','source'):p.add_argument('--'+key,required=True,type=Path)
    p.add_argument('--rom',type=Path,default=rooted.source.OWNED_ROM);p.add_argument('--private-root',type=Path)
    p.add_argument('--max-new-entries',type=int,default=65536);p.add_argument('--max-per-identity',type=int,default=16384)
    p.add_argument('--max-translator-calls',type=int,default=64);p.add_argument('--expect-plan')
    p.add_argument('--case-pattern',choices=('adjacent',*REPLAYED_PATTERNS),default='adjacent')
    p.add_argument('--callback-anchor-bank',help='observed callback bank, reviewed R2 bank, or comma-separated direct and stack task-entry banks')
    p.add_argument('--plan-only',action='store_true');args=p.parse_args()
    if args.plan_only:report=prepare(args)
    else:
        with rooted.activity(args.private_root or rooted.region.DEFAULT_ROOT,'prepare'):report=prepare(args)
    print(json.dumps(report,indent=2))


if __name__=='__main__':main()
