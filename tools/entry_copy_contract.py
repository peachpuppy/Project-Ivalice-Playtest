"""Prove address effects of an exact word-copy loop without inventing bytes.

This is an analysis certificate only, never a native service replacement.
"""
from arm9_pair_reference import branch_target


def word_copy_summary(rows,start,registers,known,psr,mapper=lambda a,w:a):
    index={r['pc']:r['raw'] for r in rows};words=[index.get(start+4*i) for i in range(4)]
    if any(w is None or w>>28!=14 for w in words[:3]) or words[3] is None:raise ValueError('copy-loop instructions missing/conditional')
    load,store,compare,branch=words;source=(load>>16)&15;temp=(load>>12)&15;dest=(store>>16)&15;limit=compare&15
    # Exact unconditional LDR/STR word postincrement by four, CMP destination,
    # limit with no shift, and a proved below/equal-bound back edge. No call, flag store or aliasing
    # register arrangement can be hidden inside the summary.
    if load&0x0ff00fff!=0x04900004 or store&0x0ff00fff!=0x04800004 or (store>>12)&15!=temp:
        raise ValueError('unsupported copy accesses')
    if compare&0x0ff0fff0!=0x01500000 or (compare>>16)&15!=dest:
        raise ValueError('unsupported copy comparison')
    if branch>>28 not in (1,3,4) or branch&0x0f000000!=0x0a000000 or branch_target(branch,start+12)!=start:
        raise ValueError('unsupported copy back edge')
    if len({source,dest,limit,temp})!=4 or any(r>=13 for r in (source,dest,limit,temp)):
        raise ValueError('copy register alias or special register')
    if not {source,dest,limit}.issubset(known):raise ValueError('unknown copy bounds')
    src,dst,end=(registers[r] for r in (source,dest,limit));size=end-dst
    if src%4 or dst%4 or not 0<size<=1024*1024 or size%4 or src+size>0x100000000 or end>0xffffffff:
        raise ValueError('invalid copy bounds/wrap')
    a=mapper(src,size);b=mapper(dst,size)
    if a<b+size and b<a+size:raise ValueError('copy physical overlap')
    out=list(registers);out[source]=src+size;out[dest]=end;out[15]=start+16
    remaining=set(known)-{temp};remaining.add(15)
    # Final CMP equal addresses: N=0 Z=1 C=1 V=0. The loaded data register and
    # all destination bytes stay unknown, rather than receiving placeholder zero.
    return {'source':src,'destination':dst,'size':size,'physical_source':a,'physical_destination':b,
            'registers':out,'known_registers':sorted(remaining),'flags':(psr&0x0fffffff)|0x60000000,
            'exit':start+16,'unknown_registers':[temp],'unknown_output_ranges':[[b,size]],
            'iterations':size//4,'instructions':size,'copy_semantics':'opaque byte-preserving word copy; contents not established',
            'native_admission':False}


def arm7_main_ram_address(address,width):
    if 0x02000000<=address<0x03000000:
        a=0x02000000+((address-0x02000000)&0x3fffff)
        if a+width>0x02400000:raise ValueError('main-RAM mirror crossing')
        return a
    return address


def opaque_push_summary(word,pc,registers,known,mapper=lambda a,w:a):
    """Analysis-only STMDB SP! summary, retaining unknown saved values."""
    if word&0xffff0000!=0xe92d0000 or not word&0xffff or word&0xa000:raise ValueError('unsupported opaque stack save')
    if 13 not in known:raise ValueError('unknown stack address')
    regs=[r for r in range(16) if word&(1<<r)];size=4*len(regs);sp=registers[13]
    if sp%4 or sp<size:raise ValueError('stack alignment/wrap')
    address=mapper(sp-size,size);writes={};unknown=[]
    for i,r in enumerate(regs):
        a=address+4*i
        if r in known:
            for j in range(4):writes[a+j]=(registers[r]>>(8*j))&255
        else:unknown.append([a,4])
    out=list(registers);out[13]=sp-size;out[15]=pc+4
    return {'registers':out,'known_registers':sorted(set(known)|{15}),'known_writes':writes,'unknown_ranges':unknown,
            'stack_range':[address,size],'exit':pc+4,'native_admission':False}
