"""Independent raw ARM subset proof for fixed, disjoint-buffer copy routines.

No upstream decoder imported. This is offline analysis, never native fallback.
Native expected memory is a direct byte copy, not instruction execution.
"""


def prove_copy(words):
    regs={0:('ptr',0,0),1:('ptr',1,0)}
    writes=[]
    source=None
    for index,w in enumerate(words):
        if w>>28!=14:raise ValueError('Conditional/extension encoding')
        if w in (0xE12FFF1E,0xE1A0F00E):
            if index!=len(words)-1 or not writes:raise ValueError('Return boundary')
            covered=set()
            for destination,origin,width in writes:
                if destination!=origin:raise ValueError('Not an identity-offset copy')
                covered.update(range(destination,destination+width))
            size=max(covered)+1
            if covered!=set(range(size)) or size>128:raise ValueError('Copy has holes/out-of-contract size')
            return {'registers':regs,'transfers':writes,'source_root':source,
                    'destination_root':1-source,'copy_bytes':size}
        # Block transfer, no PSR/user bank, no base in list or PC/SP/LR.
        if w&0x0e000000==0x08000000:
            rn=(w>>16)&15
            numbers=[i for i in range(16) if w&(1<<i)]
            if w&(1<<22) or not numbers or max(numbers)>=13 or rn in numbers:raise ValueError('Unsupported block registers')
            pointer=regs.get(rn)
            if not pointer or pointer[0]!='ptr':raise ValueError('Unknown block base')
            up=bool(w&(1<<23));pre=bool(w&(1<<24));load=bool(w&(1<<20))
            offset=pointer[2]+(4 if pre else 0) if up else pointer[2]-4*len(numbers)+(0 if pre else 4)
            if offset<0 or offset+4*len(numbers)>128 or offset%4:raise ValueError('Block range')
            for n,reg in enumerate(numbers):
                at=offset+4*n
                if load:
                    if source is not None and source!=pointer[1]:raise ValueError('Multiple source roots')
                    source=pointer[1];regs[reg]=('value',at,4)
                else:
                    value=regs.get(reg)
                    if source is None or pointer[1]==source or not value or value[0]!='value' or value[2]!=4:raise ValueError('Unknown store value')
                    writes.append((at,value[1],4))
            if w&(1<<21):regs[rn]=('ptr',pointer[1],pointer[2]+4*len(numbers)*(1 if up else -1))
        elif w&0x0c000000==0x04000000 and not w&(1<<25):
            rn=(w>>16)&15;rd=(w>>12)&15
            if not w&(1<<24) or w&(1<<21) or rd>=13:raise ValueError('Memory form')
            pointer=regs.get(rn)
            if not pointer or pointer[0]!='ptr':raise ValueError('Memory base')
            width=1 if w&(1<<22) else 4
            at=pointer[2]+((w&4095) if w&(1<<23) else -(w&4095))
            if at<0 or at+width>128 or at%width:raise ValueError('Memory range')
            if w&(1<<20):
                if source is not None and source!=pointer[1]:raise ValueError('Memory source')
                source=pointer[1];regs[rd]=('value',at,width)
            else:
                value=regs.get(rd)
                if source is None or pointer[1]==source or not value or value[0]!='value' or value[2]!=width:raise ValueError('Memory store')
                writes.append((at,value[1],width))
        elif w&0x0c000000==0 and not w&(1<<20):
            op=(w>>21)&15;rd=(w>>12)&15;rn=(w>>16)&15
            if rd>=13:raise ValueError('Non-return PC/SP/LR modification')
            if op==13 and not w&(1<<25) and w&0xff0==0:
                rm=w&15
                if rm not in regs:raise ValueError('Unknown move')
                regs[rd]=regs[rm]
            elif op in (2,4) and w&(1<<25):
                rotate=((w>>8)&15)*2;imm=w&255
                amount=((imm>>rotate)|(imm<<(32-rotate)))&0xffffffff if rotate else imm
                pointer=regs.get(rn)
                if not pointer or pointer[0]!='ptr':raise ValueError('Non-pointer arithmetic')
                regs[rd]=('ptr',pointer[1],pointer[2]+(amount if op==4 else -amount))
            else:raise ValueError('Unsupported data operation')
        else:raise ValueError('Outside independently supported encoding subset')
    raise ValueError('No complete return')


def expected_registers(proof, source_bytes, source_address, destination_address):
    result={}
    roots={proof['source_root']:source_address,proof['destination_root']:destination_address}
    for reg,term in proof['registers'].items():
        if term[0]=='ptr':result[int(reg)]=(roots[term[1]]+term[2])&0xffffffff
        else:
            _,offset,width=term
            result[int(reg)]=int.from_bytes(source_bytes[offset:offset+width],'little')
    return result
