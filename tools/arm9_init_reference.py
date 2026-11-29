"""Independent offline initialization reference. Never linked as execution fallback."""
from collections import Counter
import struct
from arm9_pair_reference import operand,branch_target,MASK


def condition(code,psr):
    n,z,c,v=(bool(psr&(1<<b)) for b in (31,30,29,28))
    return [z,not z,c,not c,n,not n,v,not v,c and not z,not c or z,n==v,n!=v,not z and n==v,z or n!=v,True,False][code]


def shift_carry(word,regs,psr):
    value=operand(word,regs,psr);carry=(psr>>29)&1
    if word&(1<<25):
        if (word>>8)&15:carry=value>>31
        return value,carry
    raw=regs[word&15];kind=(word>>5)&3;by=bool(word&(1<<4));count=regs[(word>>8)&15]&255 if by else (word>>7)&31
    if by and not count:return value,carry
    if kind==0:
        if count:carry=(raw>>(32-count))&1 if count<=32 else 0
    elif kind==1:
        count=count if by else count or 32;carry=(raw>>(count-1))&1 if count<=32 else 0
    elif kind==2:
        count=count if by else count or 32;carry=(raw>>(min(count,32)-1))&1
    elif not by and count==0:carry=raw&1
    else:carry=value>>31
    return value,carry


def evaluate(root,callee,entry,stop,callee_entry,image,image_base,initial_sp=0x023FF000,pattern=0xA5,step_limit=2000000,initial_regs=None,initial_psr=0xDF,trace=None,audit=None,allowed_writes=None,root_return=False,cp15_contract=None,initial_memory=None,state_out=None,address_mapper=None,tail_targets=None,computed_targets=None,masked_psr=False,allow_suspended=False,state_checkpoints=(),initial_frames=(),io_read=None,io_write=None,analysis_banked_modes=False,analysis_status_contract=None,analysis_opaque_stack=None,initial_opaque_stack=None,analysis_signed_offset_loads=False):
    code={r['pc']:r['raw'] for r in root+callee}
    regs=[0x13570000+i for i in range(16)];regs[13]=initial_sp;regs[14]=stop;regs[15]=entry
    known={13,14,15};psr=initial_psr;pc=entry;frames=list(initial_frames);events=[];writes={};reads=[];counts=Counter();steps=0
    if initial_psr&0xff!=0xDF and not (analysis_banked_modes and (initial_psr&0xff in (0xd2,0xd3) or
        analysis_status_contract is not None and analysis_status_contract(initial_psr))):raise ValueError('requires masked ARM System state')
    banks={};mode=psr&31
    opaque=dict(initial_opaque_stack or {})
    if opaque and analysis_opaque_stack is None:raise ValueError('opaque stack requires analysis contract')
    if analysis_opaque_stack is not None:
        stack_base,stack_size=analysis_opaque_stack
        if not 0<=stack_base<stack_base+stack_size<=0x100000000 or stack_size>65536 or any(not stack_base<=a<stack_base+stack_size for a in opaque):raise ValueError('invalid opaque stack contract')
    if initial_sp is None:regs[13]=0;known.discard(13)
    if state_out is not None:state_out.update(registers=regs,counts=counts,writes=writes,reads=reads,frames=frames,events=events,opaque_stack=opaque)
    for r,value in (initial_regs or {}).items():
        r=int(r)
        if value is None:regs[r]=0;known.discard(r)
        else:regs[r]=value;known.add(r)

    def reg(i):
        if i not in known:raise ValueError('initial register dependence r{}'.format(i))
        return (pc+8)&MASK if i==15 else regs[i]

    def read(address,width):
        guest=address
        if io_read is not None:
            value=io_read(address,width)
            if value is not None:
                counts['io_reads']+=1
                if audit:audit({'kind':'io_read','pc':pc,'address':address,'width':width,'value':value})
                return value
        if address_mapper is not None:address=address_mapper(address,width)
        if address%width:raise ValueError('unaligned reference read')
        values=[]
        for a in range(address,address+width):
            if a in opaque:raise ValueError('opaque stack data consumed')
            if a in writes:values.append(writes[a])
            elif initial_memory is not None and a in initial_memory:values.append(initial_memory[a])
            elif image_base<=a<image_base+len(image):values.append(image[a-image_base])
            else:
                if audit:audit({'kind':'uninitialized_read','pc':pc,'address':address,'guest_address':guest,'width':width})
                raise ValueError('unknown external memory read')
        reads.append({'address':address,'width':width,'value':int.from_bytes(bytes(values),'little')})
        if guest!=address:reads[-1]['guest_address']=guest
        if audit:audit({'kind':'read','pc':pc,**reads[-1]})
        return reads[-1]['value']

    def write(address,width,value):
        guest=address
        value &= (1<<(8*width))-1
        if io_write is not None and io_write(address,width,value):
            counts['io_writes']+=1
            if audit:audit({'kind':'io_write','pc':pc,'address':address,'width':width,'value':value&MASK})
            return
        if address_mapper is not None:address=address_mapper(address,width)
        if audit:audit({'kind':'write','pc':pc,'address':address,'guest_address':guest,'width':width,'value':value&MASK})
        if address%width:raise ValueError('unaligned reference write')
        permitted=any(a<=address and address+width<=a+n for a,n in allowed_writes) if allowed_writes is not None else ((0<=address and address+width<=0x8000) or (0x02000000<=address and address+width<=0x04000000))
        if not permitted:
            raise ValueError('hardware or outside-memory write')
        for a in range(address,address+width):
            if (a&~3) in code:raise ValueError('write overlaps admitted code')
        for i in range(width):writes[address+i]=(value>>(8*i))&255;opaque.pop(address+i,None)
        counts['memory_writes']+=1

    def opaque_save(address,register):
        if analysis_opaque_stack is None:reg(register)
        if address_mapper is not None:address=address_mapper(address,4)
        base,size=analysis_opaque_stack
        if address%4 or not base<=address<=base+size-4 or any((a&~3) in code for a in range(address,address+4)) or image_base<=address<image_base+len(image):raise ValueError('opaque stack bounds/code overlap')
        if allowed_writes is not None and not any(a<=address and address+4<=a+n for a,n in allowed_writes):raise ValueError('opaque stack write not allowed')
        for a in range(address,address+4):writes.pop(a,None);opaque[a]='unresolved saved register'
        counts['memory_writes']+=1
        if audit:audit({'kind':'opaque_stack_write','pc':pc,'address':address,'register':register,'width':4})

    def opaque_restore(address,register):
        if address_mapper is not None:address=address_mapper(address,4)
        if not any(a in opaque for a in range(address,address+4)):return False
        if analysis_opaque_stack is None or register in (13,15) or not all(a in opaque for a in range(address,address+4)):raise ValueError('opaque return/stack target')
        base,size=analysis_opaque_stack
        if address%4 or not base<=address<=base+size-4:raise ValueError('opaque stack bounds')
        regs[register]=0;known.discard(register);counts['memory_reads']+=1
        if audit:audit({'kind':'opaque_stack_restore','pc':pc,'address':address,'register':register,'width':4})
        return True

    while pc!=stop:
        if state_out is not None:state_out.update(pc=pc,flags=psr,known_registers=sorted(known))
        if pc in state_checkpoints:
            events.append({'kind':6,'target':pc,'registers':list(regs),'flags':psr,'depth':len(frames),'pending_returns':list(frames)})
            if audit:audit({'kind':'boundary','event':events[-1]})
        if pc not in code:raise ValueError('unresolved control-flow target')
        steps+=1
        if steps>step_limit:raise ValueError('reference instruction budget')
        w=code[pc];cond=w>>28;counts['instructions']+=1
        if audit:audit({'kind':'instruction','pc':pc,'raw':w})
        if trace is not None:trace.write(struct.pack('<17I',*regs,psr))
        if cond==15:raise ValueError('extension/interworking not admitted')
        nxt=pc+4
        if not condition(cond,psr):regs[15]=nxt;pc=nxt;continue
        returned=None
        if (masked_psr or analysis_banked_modes) and w&0x0fff0fff==0x010f0000:
            rd=(w>>12)&15
            if rd>=13:raise ValueError('unsupported status destination')
            regs[rd]=psr;known.add(rd);counts['status_reads']+=1
        elif analysis_banked_modes and (w&0x0fb0fff0==0x0120f000 or w&0x0fb0f000==0x0320f000):
            if w&(1<<22):raise ValueError('unsupported saved-status analysis')
            field_mask=(w>>16)&15
            if field_mask not in (1,9,15):raise ValueError('unsupported analysis status mask')
            value=operand(w,regs,psr) if w&(1<<25) else reg(w&15)
            if field_mask==15 and value&0x0fffff00:raise ValueError('reserved analysis status bits')
            if value&255 not in (0xd2,0xd3,0xdf):
                if analysis_status_contract is None or not analysis_status_contract(value):raise ValueError('unsupported analysis processor mode')
            new=value&31
            if new!=mode:
                banks[mode]=[(regs[r],r in known) for r in (13,14)]
                for r,(v,k) in zip((13,14),banks.get(new,[(0,False),(0,False)])):
                    regs[r]=v
                    if k:known.add(r)
                    else:known.discard(r)
                mode=new
            psr=(psr&~255)|(value&255)
            if field_mask&8:psr=(psr&0x0fffffff)|(value&0xf0000000)
            counts['analysis_mode_writes']+=1
        elif masked_psr and w&0x0ff0fff0==0x0120f000:
            value=reg(w&15)
            if (w>>16)&15!=1 or value&255!=0xDF:raise ValueError('status changes masked mode contract')
            psr=(psr&~255)|(value&255);counts['status_writes']+=1
        elif w&0x0e000000==0x0a000000:
            nxt=branch_target(w,pc)
            if w&(1<<24):
                targets={callee_entry} if isinstance(callee_entry,int) else set(callee_entry)
                if nxt not in targets:raise ValueError('unknown call target')
                regs[14]=pc+4;known.add(14);frames.append(pc+4);regs[15]=nxt
                events.append({'kind':1,'target':nxt,'registers':list(regs),'flags':psr,'depth':len(frames)})
                if audit:audit({'kind':'boundary','event':events[-1]})
                counts['calls']+=1
            elif nxt<pc:counts['back_edges']+=1
        elif w&0x0ffffff0==0x012fff30:
            nxt=reg(w&15)
            if nxt&1:raise ValueError('Thumb call requires separate admission')
            if nxt&3:raise ValueError('unaligned indirect call')
            targets={callee_entry} if isinstance(callee_entry,int) else set(callee_entry)
            if nxt not in targets:raise ValueError('unknown indirect call target')
            regs[14]=pc+4;known.add(14);frames.append(pc+4);regs[15]=nxt
            events.append({'kind':1,'target':nxt,'registers':list(regs),'flags':psr,'depth':len(frames)})
            if audit:audit({'kind':'boundary','event':events[-1]})
            counts['calls']+=1
        elif w&0x0ffffff0==0x012fff10:
            target=reg(w&15)
            if w&15!=14:
                if target&1:raise ValueError('Thumb tail requires separate admission')
                if tail_targets is None or target not in tail_targets:raise ValueError('unknown tail target')
                nxt=target;regs[15]=target
                events.append({'kind':4,'target':target,'registers':list(regs),'flags':psr,'depth':len(frames)})
                if audit:audit({'kind':'boundary','event':events[-1]})
                counts['tail_transfers']+=1
            else:returned=target
        elif w&0x0e000000==0x08000000:
            rn=(w>>16)&15;load=bool(w&(1<<20));numbers=[i for i in range(16) if w&(1<<i)]
            if w&(1<<22) or not numbers or (15 in numbers and not load) or (w&(1<<21) and rn in numbers):raise ValueError('unsupported block form')
            base=reg(rn);up=bool(w&(1<<23));pre=bool(w&(1<<24))
            address=base+(4 if pre else 0) if up else base-4*len(numbers)+(0 if pre else 4)
            for i,r in enumerate(numbers):
                if load:
                    if rn==13 and opaque_restore(address+4*i,r):continue
                    value=read(address+4*i,4);counts['memory_reads']+=1
                    if r==15:returned=value
                    else:regs[r]=value;known.add(r)
                else:
                    if rn==13 and r not in known and analysis_opaque_stack is not None:opaque_save(address+4*i,r)
                    else:write(address+4*i,4,reg(r))
            if w&(1<<21):regs[rn]=(base+4*len(numbers)*(1 if up else -1))&MASK;known.add(rn)
        elif analysis_signed_offset_loads and w&0x0f7000d0==0x015000d0:
            # LDRSB/LDRSH with an immediate offset and no writeback.
            rd=(w>>12)&15
            if rd>=13:raise ValueError('unsupported signed-load destination')
            offset=((w>>4)&0xf0)|(w&15)
            address=(reg((w>>16)&15)+(offset if w&(1<<23) else -offset))&MASK
            width=2 if w&0x20 else 1
            value=read(address,width)
            sign=1<<(8*width-1)
            regs[rd]=((value^sign)-sign)&MASK
            known.add(rd);counts['memory_reads']+=1
        elif w&0x0e0000f0==0x000000b0:
            rn=(w>>16)&15;rd=(w>>12)&15
            if rd>=13:raise ValueError('unsupported halfword destination')
            base=reg(rn);off=(((w>>4)&0xf0)|(w&15)) if w&(1<<22) else reg(w&15)
            off=off if w&(1<<23) else -off;address=(base+off if w&(1<<24) else base)&MASK
            if w&(1<<20):regs[rd]=read(address,2);known.add(rd);counts['memory_reads']+=1
            else:write(address,2,reg(rd))
            if w&(1<<21) or not w&(1<<24):regs[rn]=(base+off)&MASK;known.add(rn)
        elif w&0x0c000000==0x04000000:
            rn=(w>>16)&15;rd=(w>>12)&15;width=1 if w&(1<<22) else 4
            if rd==15:raise ValueError('memory PC target not admitted')
            base=reg(rn)
            if w&(1<<25):
                reg(w&15);offset=operand(w&~(1<<25),regs,psr)
            else:offset=w&4095
            offset=offset if w&(1<<23) else -offset
            address=(base+offset if w&(1<<24) else base)&MASK
            if w&(1<<20):regs[rd]=read(address,width);known.add(rd);counts['memory_reads']+=1
            else:write(address,width,reg(rd))
            if w&(1<<21) or not w&(1<<24):regs[rn]=(base+offset)&MASK;known.add(rn)
        elif w&0x0fc000f0==0x00000090:
            rd=(w>>16)&15
            if w&(1<<20) or any(r>=13 for r in (rd,(w>>12)&15,(w>>8)&15,w&15)):raise ValueError('unsupported multiply form')
            value=reg(w&15)*reg((w>>8)&15)+(reg((w>>12)&15) if w&(1<<21) else 0)
            regs[rd]=value&MASK;known.add(rd)
        elif w&0x0c000000==0 and (w&(1<<25) or w&0x90!=0x90):
            opcode=(w>>21)&15;rd=(w>>12)&15;rn=(w>>16)&15;set_flags=bool(w&(1<<20))
            if opcode in (8,9,10,11) and not set_flags:raise ValueError('PSR transfer not admitted')
            left=reg(rn) if opcode not in (13,15) else 0
            if not w&(1<<25):
                reg(w&15)
                if w&(1<<4):reg((w>>8)&15)
            # PC reads use architectural PC+8 rather than the dispatch address.
            temp=list(regs);temp[15]=pc+8
            right,carry=shift_carry(w,temp,psr);old_c=(psr>>29)&1
            if opcode in (0,8):value=left&right
            elif opcode in (1,9):value=left^right
            elif opcode in (2,10):value=left-right
            elif opcode==3:value=right-left
            elif opcode in (4,11):value=left+right
            elif opcode==5:value=left+right+old_c
            elif opcode==6:value=left-right-(1-old_c)
            elif opcode==7:value=right-left-(1-old_c)
            elif opcode==12:value=left|right
            elif opcode==13:value=right
            elif opcode==14:value=left&~right
            else:value=~right
            result=value&MASK
            if set_flags:
                if opcode in (2,3,4,5,6,7,10,11):
                    a,b=(right,left) if opcode in (3,7) else (left,right)
                    subtraction=opcode in (2,3,6,7,10)
                    carry=int(value>=0) if subtraction else int(value>MASK)
                    overflow=((a^b)&(a^result)&0x80000000)!=0 if subtraction else ((~(a^b)&(a^result))&0x80000000)!=0
                else:overflow=bool(psr&0x10000000)
                psr=(psr&0x0fffffff)|(result&0x80000000)|(0x40000000 if result==0 else 0)|(carry<<29)|(int(overflow)<<28)
            if opcode not in (8,9,10,11):
                if rd==15:
                    if set_flags or result&3 or computed_targets is None or result not in computed_targets:
                        if state_out is not None:state_out['computed_target']=result
                        raise ValueError('computed PC write not admitted')
                    nxt=result
                    counts['computed_transfers']+=1
                else:regs[rd]=result;known.add(rd)
        elif w&0x0f100f10==0x0e000f10 and cp15_contract is not None:
            if audit:audit({'kind':'cp15','pc':pc,'raw':w,'operand':reg((w>>12)&15)})
            cp15_contract(w,reg((w>>12)&15))
            counts['processor_operations']+=1
        else:raise ValueError('hardware/unsupported instruction')
        if returned is not None:
            if frames:
                if returned!=frames[-1] or returned&3:raise ValueError('invalid return order')
                frames.pop()
            elif not root_return or returned!=stop or returned&3:raise ValueError('invalid return order')
            nxt=returned;regs[15]=nxt
            events.append({'kind':2,'target':nxt,'registers':list(regs),'flags':psr,'depth':len(frames)})
            if audit:audit({'kind':'boundary','event':events[-1]})
        regs[15]=nxt;pc=nxt
    if frames and not allow_suspended:raise ValueError('pending returns at checkpoint')
    if state_out is not None:state_out.update(pc=pc,flags=psr,known_registers=sorted(known))
    events.append({'kind':3,'target':stop,'registers':list(regs),'flags':psr,'depth':len(frames)})
    addresses=sorted(writes);ranges=[]
    for address in addresses:
        if ranges and address==ranges[-1][0]+ranges[-1][1]:ranges[-1][1]+=1
        else:ranges.append([address,1])
    if sum(n for _,n in ranges)>1024*1024:raise ValueError('write footprint exceeds experiment cap')
    return {'registers':regs,'flags':psr,'events':events,'counts':dict(counts),'reads':reads,
            'write_ranges':ranges,'write_bytes':[[a,writes[a]] for a in addresses],
            'all_written_bytes_zero':all(v==0 for v in writes.values()),'initial_sp':initial_sp,'pattern':pattern,'pending_returns':list(frames)}
