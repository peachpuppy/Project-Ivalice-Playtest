"""Root ARM7 ARM candidates in source-bound copy dataflow, never a byte sweep.

Copy provenance is conditional historical evidence, not proof that a byte survived
or executed. Every new compiler slice still requires ordinary live validation.
"""
import argparse
from bisect import bisect_right
from collections import Counter, deque
import hashlib
import json
from pathlib import Path

import arm7_arm_coverage as arm
import prepare_private_cpu1_links as cpu1
from copied_word_provenance import copied_word_sources
from entry_copy_contract import arm7_main_ram_address
from private_preparation_limits import require_bank_capacity
from retain_private_dev_boot import activity, checked


def canonical(address, width, mirrors):
    return arm7_main_ram_address(address,width) if mirrors else address


def verify_record(record, image, load):
    """Recompute individual byte origins; bind every audited control word to image1."""
    if (record.get('source_image_sha256')!=hashlib.sha256(image).hexdigest()
            or record.get('no_native_execution') is not True
            or record.get('unknown_output_values_supplied') is not False
            or record.get('second_blocker')!='unknown tail target'):
        raise ValueError('source-bound conditional copy record required')
    events=record.get('second_audit')
    if not isinstance(events,list) or not 1<=len(events)<=2000000:
        raise ValueError('finite copy instruction audit required')
    controls=0;pcs=set()
    for event in events:
        if event['kind']!='instruction':continue
        pc=event['pc'];word=event['raw'];flags=event.get('flags')
        if (type(pc) is not int or pc%4 or not load<=pc<=load+len(image)-4
                or type(word) is not int or not 0<=word<=0xffffffff
                or type(flags) is not int or not 0<=flags<=0xffffffff
                or int.from_bytes(image[pc-load:pc-load+4],'little')!=word):
            raise ValueError('audited copy control differs from current image1')
        controls+=1;pcs.add(pc)
    if not controls:raise ValueError('copy audit has no source-bound controls')
    mapping,values=copied_word_sources(events,image,load)
    excluded=[]
    for field in ('copy','additional_copy'):
        copy=record[field];start=copy['physical_destination'];size=copy['size']
        if (copy.get('native_admission') is not False or type(start) is not int or type(size) is not int
                or not 0<size<=1024*1024 or not 0<=start<start+size<=0x100000000):
            raise ValueError('explicit opaque-copy exclusion required')
        excluded.append((start,start+size))
        for address in range(start,start+size):mapping.pop(address,None)
    for address,fact in mapping.items():
        source=fact['source']
        if not load<=source<load+len(image) or values[address]!=image[source-load]:
            raise ValueError('reconstructed copy byte differs from immutable source')
    if not mapping:raise ValueError('no image-derived copied byte origins')
    spans=[]
    for address,fact in sorted(mapping.items()):
        source=fact['source']
        if spans and address==spans[-1]['end'] and source==spans[-1]['source']+address-spans[-1]['start']:
            spans[-1]['end']+=1
        else:spans.append(dict(start=address,end=address+1,source=source))
    return mapping,spans,dict(source_image_sha256=hashlib.sha256(image).hexdigest(),
        mapped_bytes=len(mapping),origin_spans=spans,opaque_ranges=excluded,
        audited_instructions=controls,unique_control_words=len(pcs),native_execution=False,
        scope='conditional byte origins; no survival, code ownership or execution claim')


def bind_copies(copies,mapping,image,load,mirrors):
    covered=set()
    for bank,raw,_ in copies:
        start=bank['runtime_start'];source=bank['source_start']
        base=canonical(start,len(raw),mirrors)
        for offset,byte in enumerate(raw):
            fact=mapping.get(base+offset)
            if fact is None or fact['source']!=source+offset or byte!=image[source+offset-load]:
                raise ValueError('existing CPU1 slice differs from certified byte origins')
            covered.add(base+offset)
    return len(covered)


def compiler_slice(pc,spans,starts,mirrors,image,load):
    """One aligned <=16KiB slice inside one uninterrupted source-origin span."""
    if type(pc) is not int or pc%4 or not 0<=pc<=0xfffffffc:return None
    try:physical=canonical(pc,4,mirrors)
    except ValueError:return None
    index=bisect_right(starts,physical)-1
    if index<0:return None
    span=spans[index];low=(span['start']+3)&~3;high=span['end']&~3
    if not low<=physical<=high-4:return None
    beginning=low+((physical-low)//16384)*16384;size=min(16384,high-beginning)
    if size<8:return None  # Do not pad an isolated word with unproved bytes.
    source=span['source']+beginning-span['start'];runtime=beginning+pc-physical
    raw=image[source-load:source-load+size]
    if runtime==source or len(raw)!=size or not cpu1.copied_target_allowed(1,runtime,pc,size):return None
    return runtime,source,raw


def walk(roots,known,spans,image,load,mirrors,maximum=4096):
    """Follow positive ARMv4T fallthrough/direct edges only, with finite row budget."""
    if type(maximum) is not int or not 1<=maximum<=4096:raise ValueError('mapped ARM row budget must be 1..4096')
    starts=[row['start'] for row in spans];queue=deque((pc,dict(kind='emitted_incoming_link')) for pc in sorted(roots))
    visited=set();selected={};deferred=Counter();kinds=Counter()
    while queue and len(selected)<maximum:
        pc,evidence=queue.popleft()
        if pc in visited or (pc,'arm') in known:continue
        visited.add(pc);window=compiler_slice(pc,spans,starts,mirrors,image,load)
        if window is None:deferred['outside_whole_proven_compiler_slice']+=1;continue
        start,source,raw=window;word=int.from_bytes(raw[pc-start:pc-start+4],'little');kind=arm.instruction_kind(word)
        if kind is None:deferred['outside_positive_armv4t_subset']+=1;continue
        selected[pc]=dict(window=window,evidence=evidence,word=word);kinds[kind]+=1
        edge=cpu1.links.branch_target(word.to_bytes(4,'little'),pc,pc,'arm',cpu=1)
        if edge is not None:queue.append((edge[0],dict(kind='decoded_direct_edge',origin=pc)))
        if word>>28<14 or kind not in ('return','branch','tail'):
            queue.append((pc+4,dict(kind='decoded_possible_fallthrough',origin=pc)))
    return selected,dict(selected_entries=len(selected),visited_missing_entries=len(visited),
                         pending_work=len(queue),deferred=dict(deferred),instruction_kinds=dict(kinds))


def plan(package,meta,record,maximum=4096,command_table_run=None):
    initial,image,copies=cpu1.verified_inputs(package,meta);load=meta['images'][1]['load']
    code,_=cpu1.links._code_mask((package/'private_main.c').read_text());code=cpu1.links._compact(code)
    mirrors='p.main_ram_mirrors=1;' in code
    if 'p.ds_wram=1;' not in code:raise ValueError('explicit CPU1 WRAM runtime mapping required')
    mapping,spans,binding=verify_record(record,image,load)
    binding['existing_slice_origin_bytes']=bind_copies(copies,mapping,image,load,mirrors)
    binding['main_ram_mirrors']=mirrors
    # A resident row can only suppress this copied identity when every byte
    # has the same source origin. Same runtime PC/mode alone is insufficient.
    known=set().union(*(keys for _,_,keys in copies))
    for pc,mode in initial:
        width=cpu1.links.WIDTH[mode]
        try:physical=canonical(pc,width,mirrors)
        except ValueError:continue
        if all(mapping.get(physical+i,{}).get('source')==pc+i for i in range(width)):
            known.add((pc,mode))
    roots={};sources={}
    for bank,raw,keys in copies:
        name=bank['id'];text=(package/(name+'.c')).read_text();sources[name]=hashlib.sha256(text.encode()).hexdigest()
        for origin,target,slot in arm.emitted_edges(raw,bank['runtime_start'],keys,text):
            if (target,'arm') not in known:roots.setdefault(target,[]).append(dict(bank=name,origin=origin,slot=slot))
    command_table=None
    table_roots=set()
    if command_table_run is not None:
        from arm7_copy_command_table import bind
        command_table=bind(package,command_table_run,mapping,image,load,mirrors,copies)
        table_roots={pc for pc in command_table['indexed_targets'] if (pc,'arm') not in known}
    selected,stats=walk(set(roots)|table_roots,known,spans,image,load,mirrors,maximum)
    if command_table is not None:
        if not table_roots or not table_roots<=selected.keys():
            raise ValueError('every new command root must fit the verified ARMv4T walk')
        for pc in table_roots:
            selected[pc]['evidence']=dict(kind='indexed_command_target',
                indices=[i for i,target in enumerate(command_table['indexed_targets']) if target==pc])
        command_table['novel_roots']=sorted(table_roots)
    windows={}
    for pc,row in sorted(selected.items()):
        start,source,raw=row['window'];key=(start,source)
        if key not in windows:
            windows[key]=dict(mode='arm',delta=start-source,raw=raw,entries=set(),evidence='cpu1-mapped-arm-plan.json',
                report=dict(parent_bank='source_bound_copy_dataflow',source_kind='loader_image_copy',runtime_start=start,
                            source_start=source,source_image_sha256=binding['source_image_sha256'],copy_sha256=hashlib.sha256(raw).hexdigest()))
        windows[key]['entries'].add(pc)
    rows=list(windows.values())
    report=dict(schema='ivalice-cpu1-mapped-arm-plan-v1',cpu=1,mode='arm',binding=binding,maximum_new_entries=maximum,
        missing_emitted_targets=len(roots),selected_windows=len(rows),walk=stats,generated_source_hashes=sources,
        roots=[dict(address=pc,references=refs) for pc,refs in sorted(roots.items())],
        selected=[dict(address=pc,word=row['word'],evidence=row['evidence']) for pc,row in sorted(selected.items())],
        windows=[dict(row['report'],size=len(row['raw']),entries=sorted(row['entries'])) for row in rows],execution='NOT_RUN')
    if command_table is not None:report['command_table']=command_table
    return report,rows


def prepare(args):
    root=checked(args.private_root or cpu1.links.region.DEFAULT_ROOT)
    parent,out=[checked(p,root) for p in (args.package,args.out)]
    proof=checked(args.provenance,root.parent)
    if parent.parent!=root or out.parent!=root or out.exists():raise ValueError('private parent and fresh sibling output required')
    before=(parent/'preparation.json').read_bytes();meta=json.loads(before);proof_bytes=proof.read_bytes()
    table_run=getattr(args,'command_table_run',None)
    report,rows=plan(parent,meta,json.loads(proof_bytes),args.max_new_entries,table_run)
    report['provenance']=dict(path=str(proof),sha256=hashlib.sha256(proof_bytes).hexdigest())
    if args.plan_only:
        preview={k:report[k] for k in ('binding','missing_emitted_targets','selected_windows','walk')}
        if table_run is not None:preview['command_table']=report['command_table']
        print(json.dumps(preview));return report
    if not rows:raise ValueError('no positive mapped ARM7 candidates')
    extra=list(meta.get('extra_banks',[]));require_bank_capacity(extra,len(rows));translator=cpu1.links.region.pinned_translator(args.source)
    out.mkdir();hashes,storage=cpu1.links.copy_parent_files(parent,out,cpu1.links.region.parent_files(meta),meta)
    (out/'cpu1-mapped-arm-plan.json').write_text(json.dumps(report,indent=2));generated=[];accepted=set()
    for number,row in enumerate(rows,1):
        result,keys=cpu1.translate_window(out,extra,translator,row,number);generated.append(result)
        addresses={address for _,address,_ in keys}
        if accepted&addresses:raise ValueError('duplicate mapped ARM7 runtime key')
        accepted.update(addresses)
    added=sum(row['entries'] for row in generated)
    if not added or added!=len(accepted):raise ValueError('no unique mapped ARM7 rows survived validation')
    if table_run is not None and not set(report['command_table']['novel_roots'])<=accepted:
        raise ValueError('a source-bound command root lost live validation')
    cpu1.links.region.bind_banks(out,extra);meta['extra_banks']=extra
    after,_=plan(out,meta,json.loads(proof_bytes),args.max_new_entries)
    for name,digest in hashes.items():
        if any(hashlib.sha256((folder/name).read_bytes()).hexdigest()!=digest for folder in (parent,out)):
            raise ValueError('immutable mapped ARM7 parent input changed')
    if (parent/'preparation.json').read_bytes()!=before or proof.read_bytes()!=proof_bytes:raise ValueError('parent or copy proof changed')
    if table_run is not None:
        for name,digest in report['command_table']['evidence_sha256'].items():
            if hashlib.sha256(checked(table_run/name,parent).read_bytes()).hexdigest()!=digest:
                raise ValueError('observed command-table evidence changed during preparation')
    before_targets={row['address'] for row in report['roots']};after_targets={row['address'] for row in after['roots']}
    result=dict(schema='ivalice-cpu1-mapped-arm-batch-v1',parent=str(parent),plan=report,generated=generated,
        added_dispatch_entries=added,remaining_missing_emitted_targets=after['missing_emitted_targets'],
        resolved_input_targets=len(before_targets&accepted),new_missing_emitted_targets=len(after_targets-before_targets),
        remaining_positive_entries=after['walk']['selected_entries'],total_banks_after=2+len(extra),parent_storage=storage,execution='NOT_RUN')
    meta.update(status='CPU1_MAPPED_ARM_GENERATED_NOT_RUN',current_preparation_operation='cpu1_mapped_arm',cpu1_mapped_arm=result)
    (out/'preparation.json').write_text(json.dumps(meta,indent=2))
    print(json.dumps({k:result[k] for k in ('added_dispatch_entries','remaining_missing_emitted_targets','remaining_positive_entries','total_banks_after','execution')}));return result


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('package','out','source','provenance'):parser.add_argument('--'+name,type=Path,required=True)
    parser.add_argument('--private-root',type=Path);parser.add_argument('--max-new-entries',type=int,default=4096)
    parser.add_argument('--command-table-run',type=Path,help='same-package ARM7 stop reached through the reviewed indexed command queue')
    parser.add_argument('--plan-only',action='store_true');args=parser.parse_args()
    if args.plan_only:prepare(args)
    else:
        with activity(args.private_root or cpu1.links.region.DEFAULT_ROOT,'prepare'):prepare(args)


if __name__=='__main__':main()
