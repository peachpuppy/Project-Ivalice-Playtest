"""Narrow ARM9 resident CMP/BHI/abs32/BX candidate discovery; never admission."""
from collections import Counter
import hashlib
import re
import struct

import prepare_private_resident_links as links

ARM_FUNCTION = re.compile(links.PAIR_FUNCTION.pattern.replace('mode=thumb','mode=arm'), re.M|re.S)
INSTRUCTION = re.compile(r'^L_([0-9A-Fa-f]{8}):\n[ \t]*/\* ([0-9A-Fa-f]{8})  '
                         r'([0-9A-Fa-f]{8}) A (cmps|bhi|ldr|bx)\b[^\n]*\*/\n', re.M)
WRITE = re.compile(r'g_cpu\.R\[([^]]+)\]\s*(?:[+*/%&|^\-]?=(?!=)|\+\+|--)')


def _overlap(a,b,c,d):
    return a<d and c<b


def _shape(raw,load,pc,known,limit):
    words=struct.unpack_from('<5I',raw,pc-load)
    cmp,guard,literal,indexed,bx=words
    if cmp & 0xfff0f000 != 0xe3500000 or guard & 0xff000000 != 0x8a000000:
        raise ValueError('not_exact_cmp_bhi')
    ri=(cmp>>16)&15
    rotation=((cmp>>8)&15)*2; immediate=cmp&255
    maximum=immediate if not rotation else ((immediate>>rotation)|(immediate<<(32-rotation)))&0xffffffff
    if ri==15 or maximum+1>limit:
        raise ValueError('index_or_count_limit')
    if literal & 0xff7f0000 != 0xe51f0000 or indexed & 0xfff00ff0 != 0xe7900100 or bx & 0xfffffff0 != 0xe12fff10:
        raise ValueError('not_exact_literal_scaled_load_bx')
    rb=(literal>>12)&15; rt=(indexed>>12)&15
    if rb==15 or rt==15 or rb==ri or (indexed>>16)&15!=rb or indexed&15!=ri or bx&15!=rt:
        raise ValueError('register_flow_or_index_clobber')
    default=links.branch_target(raw,load,pc+4,'arm')
    if (default is None or default[1]!='arm' or default[0]%4 or not load<=default[0]<=load+len(raw)-4
            or (default[0],'arm') not in known or pc<=default[0]<pc+20):
        raise ValueError('default_not_separate_registered_arm')
    literal_pc=pc+8
    address=literal_pc+8+((literal&4095) if literal&(1<<23) else -(literal&4095))
    end=load+len(raw)
    if address%4 or not load<=address<=end-4 or _overlap(pc,pc+20,address,address+4):
        raise ValueError('literal_outside_or_overlaps_dispatch')
    table,=struct.unpack_from('<I',raw,address-load)
    count=maximum+1; table_end=table+count*4
    if (table%4 or not load<=table<table_end<=end or _overlap(table,table_end,address,address+4)
            or _overlap(table,table_end,pc,pc+20)):
        raise ValueError('table_outside_or_overlaps_code_literal')
    return dict(guard=pc,default=default[0],index_register=ri,base_register=rb,target_register=rt,
                maximum_index=maximum,count=count,literal=address,table=table,table_end=table_end,
                table_sha256=hashlib.sha256(raw[table-load:table_end-load]).hexdigest())


def _core_evidence(blocks,shape,words):
    """Positive emitted effects supplement raw semantics; not a general C verifier."""
    pc=shape['guard'];ri=shape['index_register'];rb=shape['base_register'];rt=shape['target_register']
    for index,(op,text) in enumerate(blocks):
        at=pc+index*4;h=f'{at:08X}';body=links._compact(text)
        if not body.startswith(f'g_cpu.R[15]=0x{h}u;if(runtime_should_yield())return;'):
            return False
        allowed={15}|({rb} if index==2 else {rt} if index==3 else set())
        writes=WRITE.findall(text)
        if any(not r.isdecimal() or int(r) not in allowed for r in writes):
            return False
        if index==0:
            n=f'0x{shape["maximum_index"]:08X}u'
            required=[f'uint32_t_rn_{h}=g_cpu.R[{ri}];',f'_r_{h}=_rn_{h}-{n};',f'arm_set_nzcv_sub(_rn_{h},{n},_r_{h});']
        elif index==1:
            direct=(f'gotoL_{shape["default"]:08X};' in body or any(
                int(a,16)==at and k=='b' and int(t,16)==shape['default'] for a,k,t in links.LINK.findall(text)))
            if not direct: return False
            required=['if(arm_cond_passes_i(0x8u)){']
        elif index in (2,3):
            base=f'0x{at+8:08X}u' if index==2 else f'g_cpu.R[{rb}]'
            sign='+' if index==3 or words[2]&(1<<23) else '-'
            required=[f'uint32_t_base_{h}={base};',f'uint32_t_ea_{h}=_base_{h}{sign}_off_{h};',
                      f'bus_read_u32(_ea_{h}&~3u)',f'g_cpu.R[{rb if index==2 else rt}]=_v_{h};']
            required += [f'_off_{h}=0x{words[2]&4095:08X}u;'] if index==2 else [
                f'uint32_t_morm_{h}=g_cpu.R[{ri}];',f'_off_{h}=_morm_{h}<<2;']
            if writes.count(str(rb if index==2 else rt))!=1: return False
        else:
            required=[f'uint32_t_bxt_{h}=g_cpu.R[{rt}];',f'runtime_dispatch_with_exchange(_bxt_{h});']
        if any(piece not in body for piece in required): return False
    return True


def collect_resident_switch_roots(sources,known,raw,load,baseline_roots=(),*,max_entries=256,max_sites=256):
    """Sources must be metadata-bound resident C, not arbitrary ROM opcode sweeps.

    Anchor only at registered emitted ARM function entries. All five consecutive
    raw instructions also need registered, labeled ARM emission in the SAME bank.
    Raw semantics establish the in-range path, even when finder splits bodies.
    """
    if (type(load) is not int or load%4 or len(raw)%4 or not 0x02000000<=load<load+len(raw)<=0x02400000
            or type(max_entries) is not int or not 1<=max_entries<=1024
            or type(max_sites) is not int or not 1<=max_sites<=4096):
        raise ValueError('aligned bounded ARM9 main-RAM image and finite limits required')
    counts=Counter();sites={};budget_hit=False
    named=sources.items() if hasattr(sources,'items') else sources
    for bank,source in named:
        source=source.replace('\r\n','\n');mask,comments=links._code_mask(source)
        evidence={};anchors=set();source_hash=hashlib.sha256(source.encode()).hexdigest()
        for fn in ARM_FUNCTION.finditer(source):
            entry,end=int(fn[1],16),int(fn[2],16)
            if fn.start() not in comments or mask[fn.start(3):fn.end(3)]!=fn[3] or entry%4 or not load<=entry<end<=load+len(raw):
                continue
            body=fn[4];code=mask[fn.start(4):fn.end(4)];labels=list(links.ALL_LABEL.finditer(body))
            rows={m.start():m for m in INSTRUCTION.finditer(body)}
            for index,label in enumerate(labels):
                row=rows.get(label.start());at=int(label[1],16)
                if (row is None or code[label.start():label.end()]!=label[0] or at%4 or not entry<=at<=end-4
                        or any(int(row[k],16)!=at for k in (1,2,3)) or (at,'arm') not in known):
                    continue
                finish=labels[index+1].start() if index+1<len(labels) else len(body)
                # Strip quoted/commented examples before checking actual effects.
                text=mask[fn.start(4)+row.end():fn.start(4)+finish]
                evidence[at]=(row[4],text,fn[3])
                if at==entry and row[4]=='cmps': anchors.add(at)
        for pc in sorted(anchors):
            counts['registered_guard_entries']+=1
            if pc not in sites and len(sites)>=max_sites:
                budget_hit=True;counts['site_budget']+=1;continue
            try:
                if not load<=pc<=load+len(raw)-20 or any(pc+offset not in evidence for offset in (0,4,8,12,16)):
                    raise ValueError('missing_positive_five_instruction_evidence')
                blocks=[evidence[pc+offset][:2] for offset in (0,4,8,12,16)]
                if [op for op,_ in blocks]!=['cmps','bhi','ldr','ldr','bx']:
                    raise ValueError('not_exact_emitted_op_sequence')
                shape=_shape(raw,load,pc,known,max_entries)
                if not _core_evidence(blocks,shape,struct.unpack_from('<5I',raw,pc-load)):
                    raise ValueError('emitted_effects_or_clobber_not_supported')
                refs=sites.setdefault(pc,dict(shape,sources=[]))['sources']
                refs.append(dict(bank=bank,generated_source_lf_sha256=source_hash,
                                 functions=[evidence[pc+o][2] for o in (0,4,8,12,16)]))
            except ValueError as error: counts[str(error)]+=1
    data=[span for row in sites.values() for span in ((row['literal'],row['literal']+4),(row['table'],row['table_end']))]
    roots={};accepted=[]
    for row in sites.values():
        entries=[]
        for index in range(row['count']):
            slot=row['table']+index*4;pointer,=struct.unpack_from('<I',raw,slot-load)
            address=pointer&~1;mode='thumb' if pointer&1 else 'arm';width=links.WIDTH[mode]
            if (address%width or not load<=address<=load+len(raw)-width
                    or any(_overlap(address,address+width,a,b) for a,b in data)
                    or any(_overlap(row['default'],row['default']+4,a,b) for a,b in data)):
                counts['invalid_target_or_identified_data_overlap']+=1;break
            entries.append((address,mode,slot,index))
        else:
            accepted.append(row)
            for address,mode,slot,index in entries:
                roots.setdefault((address,mode),[]).append(dict(guard=row['guard'],table=row['table'],slot=slot,index=index))
    baseline=set(baseline_roots);missing=set(roots)-set(known)
    return dict(schema='ivalice-resident-switch-candidates-v1',candidate_only=True,
        image=dict(cpu=0,source_kind='resident_initial_image',runtime_start=load,size=len(raw),source_sha256=hashlib.sha256(raw).hexdigest()),
        limits=dict(entries_per_table=max_entries,switch_sites=max_sites),site_limit_reached=budget_hit,
        accepted_switches=accepted,counts=dict(counts),missing_unique_targets=len(missing),
        newly_missing_targets=[dict(address=a,mode=m) for a,m in sorted(missing-baseline)],
        comparison_baseline_unique_targets=len(baseline),
        overlap_with_supplied_roots=[dict(address=a,mode=m) for a,m in sorted(missing&baseline)],
        roots=[dict(address=a,mode=m,registered=(a,m) in known,references=roots[a,m]) for a,m in sorted(roots)])


def inspect_resident_switch_roots(package,meta,*,baseline_roots=(),max_entries=256,max_sites=256):
    """Read-only metadata-bound inventory. Existing planner/generation unchanged."""
    known,raw=links.region.existing_keys(package,meta['images'],meta.get('extra_banks',[]),0)
    sources=((name,(package/(name+'.c')).read_text()) for name in links.resident_sources(meta))
    return collect_resident_switch_roots(sources,known,raw,meta['images'][0]['load'],baseline_roots,
                                        max_entries=max_entries,max_sites=max_sites)
