"""Independent offline ARM subset reference for bounded numeric caller pairs.

No upstream decoder, interpreter or generator imported. Never used as native
fallback. Instructions/cases from the game must only be saved privately.
"""
MASK=0xffffffff
STACK_BASE=0x02302000
STACK_SIZE=256
STACK_TOP=STACK_BASE+STACK_SIZE
RETURN_PC=0x0f000000


def form(word, stack=False, calls=False):
    if word>>28!=14:raise ValueError('conditional/extension instruction')
    if word in (0xE12FFF1E,0xE1A0F00E):return 'return'
    if word&0x0f000000==0x0b000000:
        if not calls:raise ValueError('call not admitted')
        return 'call'
    if word&0x0e000000==0x08000000:
        rn=(word>>16)&15;load=bool(word&(1<<20));registers=word&0xffff
        if not stack or rn!=13 or not registers or registers&(1<<13) or word&(1<<22):raise ValueError('block memory outside stack contract')
        if not word&(1<<21):raise ValueError('stack block must write back')
        if load:
            if word&(1<<24) or not word&(1<<23):raise ValueError('only ascending pop admitted')
        else:
            if not word&(1<<24) or word&(1<<23) or registers&0x8000:raise ValueError('only descending push admitted')
        return 'pop' if load else 'push'
    if word&0x0c000000==0x04000000:
        if not stack or (word>>16)&15!=13 or word&(1<<25) or word&(1<<22):raise ValueError('single memory outside stack contract')
        return 'load' if word&(1<<20) else 'store'
    if word&0x0c000000==0 and not word&(1<<20) and word&0x90!=0x90:
        op=(word>>21)&15;rd=(word>>12)&15;rn=(word>>16)&15
        if op not in (0,1,2,3,4,12,13,14,15) or rd==15:raise ValueError('unsupported data operation')
        if rd==13 and (not stack or op not in (2,4) or rn!=13 or not word&(1<<25)):
            raise ValueError('unknown stack-pointer update')
        if not stack and rd>=13:raise ValueError('callee modifies SP/LR')
        if op not in (13,15) and rn==15:raise ValueError('PC source not admitted')
        if not word&(1<<25):
            if word&15==15 or (word&(1<<4) and ((word>>8)&15)==15):raise ValueError('PC shift source')
        return 'data'
    raise ValueError('unsupported instruction')


def branch_target(word,pc):
    offset=word&0xffffff
    if offset&0x800000:offset-=0x1000000
    return (pc+8+4*offset)&MASK


def operand(word,regs,flags):
    if word&(1<<25):
        rotate=((word>>8)&15)*2;value=word&255
        return ((value>>rotate)|(value<<(32-rotate)))&MASK if rotate else value
    value=regs[word&15];kind=(word>>5)&3;by_register=bool(word&(1<<4))
    count=regs[(word>>8)&15]&255 if by_register else (word>>7)&31
    if by_register and count==0:return value
    if kind==0:return (value<<count)&MASK if count<32 else 0
    if kind==1:return value>>(count if by_register else count or 32) if count<32 and (by_register or count) else 0
    if kind==2:
        count=count if by_register else count or 32
        signed=value if value<0x80000000 else value-0x100000000
        return (signed>>min(count,32))&MASK
    if not by_register and count==0:return ((flags>>29)&1)<<31 | value>>1
    count%=32
    return ((value>>count)|(value<<(32-count)))&MASK if count else value


def evaluate(caller,callee,caller_address,callee_address,inputs,flags=0):
    """Concrete expectations computed offline, including complete stack effects."""
    for w in caller:form(w,True,True)
    for w in callee:form(w)
    code={caller_address+4*i:w for i,w in enumerate(caller)}
    if any(callee_address+4*i in code for i in range(len(callee))):raise ValueError('overlapping bodies')
    code.update({callee_address+4*i:w for i,w in enumerate(callee)})
    regs=list(inputs)+[STACK_TOP,RETURN_PC,caller_address]
    if len(regs)!=16:raise ValueError('thirteen general inputs required')
    stack=bytearray([0xCD]*STACK_SIZE);written=set();frames=[RETURN_PC]
    pc=caller_address;events=[];reads=writes=steps=0;maximum_depth=1

    def access(address,value=None):
        nonlocal reads,writes
        off=address-STACK_BASE
        if address%4 or not 0<=off<=STACK_SIZE-4:raise ValueError('stack bounds')
        if value is None:
            if any(off+i not in written for i in range(4)):raise ValueError('uninitialized stack read')
            reads+=1;return int.from_bytes(stack[off:off+4],'little')
        writes+=1;stack[off:off+4]=(value&MASK).to_bytes(4,'little');written.update(range(off,off+4))

    def event(kind,target):
        events.append({'kind':kind,'target':target,'depth':len(frames),'registers':list(regs),'flags':flags|0x1f})

    while pc!=RETURN_PC:
        if pc not in code or steps>=256:raise ValueError('unknown target or instruction budget')
        word=code[pc];in_caller=caller_address<=pc<caller_address+4*len(caller)
        op=form(word,in_caller,in_caller);steps+=1
        next_pc=pc+4;return_target=None
        if op=='data':
            opcode=(word>>21)&15;rd=(word>>12)&15
            left=regs[(word>>16)&15] if opcode not in (13,15) else 0
            right=operand(word,regs,flags)
            result={0:lambda:left&right,1:lambda:left^right,2:lambda:left-right,
                    3:lambda:right-left,4:lambda:left+right,12:lambda:left|right,
                    13:lambda:right,14:lambda:left&~right,15:lambda:~right}[opcode]()
            regs[rd]=result&MASK
        elif op=='call':
            target=branch_target(word,pc)
            if target!=callee_address or len(frames)!=1:raise ValueError('unknown/recursive call target')
            regs[14]=pc+4;next_pc=target;regs[15]=next_pc
            frames.append(pc+4);maximum_depth=max(maximum_depth,len(frames));event(1,target)
        elif op=='return':return_target=regs[14]
        elif op in ('push','pop'):
            numbers=[i for i in range(16) if word&(1<<i)]
            address=regs[13]-4*len(numbers) if op=='push' else regs[13]
            for i,r in enumerate(numbers):
                if op=='push':access(address+4*i,regs[r])
                else:
                    value=access(address+4*i)
                    if r==15:return_target=value
                    else:regs[r]=value
            regs[13]=(regs[13]+4*len(numbers)*(1 if op=='pop' else -1))&MASK
        elif op in ('load','store'):
            offset=(word&4095)*(1 if word&(1<<23) else -1)
            address=regs[13]+offset if word&(1<<24) else regs[13]
            rd=(word>>12)&15
            if op=='store':
                if rd==15:raise ValueError('PC stack store')
                access(address,regs[rd])
            else:
                value=access(address)
                if rd==15:return_target=value
                else:regs[rd]=value
            if word&(1<<21) or not word&(1<<24):regs[13]=(regs[13]+offset)&MASK
        if return_target is not None:
            if not frames or return_target!=frames[-1] or return_target&3:raise ValueError('invalid return order/state')
            frames.pop();next_pc=return_target;regs[15]=next_pc;event(2,next_pc)
        regs[15]=next_pc;pc=next_pc
    if frames or regs[13]!=STACK_TOP or maximum_depth!=2:raise ValueError('incomplete stack/call restoration')
    return {'registers':regs,'flags':flags|0x1f,'stack':list(stack),'events':events,
            'reads':reads,'writes':writes,'instructions':steps,'maximum_depth':maximum_depth}


def input_cases():
    cases=[]
    for c in range(12):
        special=[0,1,0xffffffff,0x80000000,0x7fffffff,0xaaaaaaaa,0x55555555,31,32,255,65535,0x12345678]
        inputs=[(special[(c+r)%len(special)] if r<4 else 0x13570000+r+c*0x10203)&MASK for r in range(13)]
        cases.append((inputs,[0,0x80000000,0x40000000,0x20000000,0x10000000,0xf0000000][c%6]))
    return cases
