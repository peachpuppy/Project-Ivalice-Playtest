"""Conservative flag liveness gates for bounded offline ARM admission audits.

No instruction execution or service result is implemented here.
"""
N,Z,C,V=(1<<b for b in (31,30,29,28))
ALL=N|Z|C|V
CONDITION=(Z,Z,C,C,N,N,V,V,C|Z,C|Z,N|V,N|V,N|Z|V,N|Z|V,0,ALL)

class FlagValidity:
    def __init__(self,known=0):self.known=known
    def before(self,word):
        required=CONDITION[word>>28]
        mrs=word&0x0fbf0fff==0x010f0000
        msr=word&0x0fb0fff0==0x0120f000 or word&0x0fb0f000==0x0320f000
        if (mrs or msr) and word&(1<<22):raise ValueError('unproved saved-status dependence')
        if mrs:required|=ALL # A full CPSR value must not launder hidden flags into a GPR.
        data=word&0x0c000000==0 and not (word&0x0fc000f0==0x00000090)
        if data and (word>>21)&15 in (5,6,7):required|=C
        shifted=(data and not word&(1<<25)) or word&0x0c000000==0x04000000 and word&(1<<25)
        if shifted and word&0xff0==0x60:required|=C
        if required&~self.known:raise ValueError('post-service unknown flag dependence')
    def after(self,word,taken=True):
        if not taken:return
        if word&0x0fb0fff0==0x0120f000 or word&0x0fb0f000==0x0320f000:
            if (word>>16)&8:self.known=ALL
        elif word&0x0fc000f0==0x00000090:
            if word&(1<<20):self.known|=N|Z
        elif word&0x0c000000==0 and word&(1<<20):
            op=(word>>21)&15
            if op in (2,3,4,5,6,7,10,11):self.known=ALL
            else:
                self.known|=N|Z
                if word&(1<<25):changes_c=bool(word&0xf00)
                else:changes_c=not word&(1<<4) and bool(word&0xff0)
                if changes_c:self.known|=C

def merge_known(existing,required):
    """Reject conflicts in a shared physical snapshot; never overwrite to fit."""
    conflicts=[a for a,v in required.items() if a in existing and existing[a]!=v]
    return {'compared':sum(a in existing for a in required),'conflicts':conflicts}

def physical_wram(cpu,address,mode):
    """Public-spec mapping for an explicitly supplied WRAMCNT hypothesis.

    No mode is inferred or chosen. Physical kinds separate ARM7 private WRAM.
    """
    if cpu not in (0,1) or mode not in range(4):raise ValueError('unknown WRAM ownership')
    if 0x02000000<=address<0x03000000:return ('main',address&0x3fffff)
    if cpu==1 and 0x03800000<=address<0x04000000:return ('arm7-private',address&0xffff)
    if 0x03000000<=address<(0x03800000 if cpu else 0x04000000):
        if cpu==1 and mode==0:return ('arm7-private',address&0xffff)
        if cpu==0 and mode==3:raise ValueError('unallocated ARM9 WRAM')
        if mode in (0,3):return ('shared',address&0x7fff)
        offset=0x4000 if (cpu==0 and mode==1) or (cpu==1 and mode==2) else 0
        return ('shared',offset+(address&0x3fff))
    raise ValueError('outside bounded RAM mapping')

def check_saved_memory(events,image,base,mode):
    """Replay saved reads/stores/fetch bytes, not CPU instructions or services."""
    memory={physical_wram(1,base+i,mode):v for i,v in enumerate(image)};checked=0
    for group,opaque in events:
        for a,n in opaque:
            for i in range(n):memory.pop(physical_wram(1,a+i,mode),None)
        for e in group:
            if e['kind'] not in ('instruction','read','write','opaque_stack_write'):continue
            if e['kind']=='instruction':a=e['pc'];n=4;v=e['raw']
            else:a=e['address'];n=e['width'];v=e.get('value')
            for i in range(n):
                key=physical_wram(1,a+i,mode)
                if e['kind']=='write':memory[key]=(v>>(8*i))&255
                elif e['kind']=='opaque_stack_write':memory.pop(key,None)
                else:
                    if key not in memory:return {'consistent':False,'reason':'uninitialized physical byte','address':a,'checked_bytes':checked}
                    if memory[key]!=(v>>(8*i))&255:return {'consistent':False,'reason':'physical alias changes saved byte','address':a,'checked_bytes':checked}
                    checked+=1
    return {'consistent':True,'checked_bytes':checked,'actual_ownership_proved':False}
