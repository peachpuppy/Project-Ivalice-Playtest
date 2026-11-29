"""Pure, authored-testable checkpoint rules. No CPU/service execution.

Spatial nonobservation is conditional on the supplied effect envelope. This
module never infers BIOS confinement from an unobserved range or caller wrapper.
"""
from copy import deepcopy

CALL_VOLATILE=(0,1,2,3,12)

def state_checkpoint(state,reason):
    """Freeze useful observed boundaries without a per-instruction CPU trace."""
    return {'reason':reason,'registers':list(state['registers']),
        'known_registers':list(state['known_registers']),'flags':state['flags'],
        'flags_known':state['flags_known'],'pc':state['pc'],
        'pending':deepcopy(state['pending']),'steps':state['steps']}

def typed_boundary(pending,event,cpu):
    result=deepcopy(pending);kind=event['kind'];mode=event['flags']&31
    if kind==1:result.append([cpu,event['registers'][14],mode,event['registers'][13]])
    elif kind==2:
        if not result or result[-1]!=[cpu,event['target'],mode,event['registers'][13]]:
            raise ValueError('typed return/order/SP differs')
        result.pop()
    elif kind!=4:raise ValueError('unsupported boundary kind')
    return result

def effect_ranges(sys_sp,irq_sp,svc_sp,mapper):
    """An entry-layout POLICY, not a measured handler footprint.

    Use original initialized bank pointers, not a guessed scratch byte count.
    The whole physical bank below System SP and the SVC/IRQ-top interval are
    candidate exclusions only. No confinement or lifetime proof is supplied.
    """
    if any(type(v) is not int or v&3 for v in (sys_sp,irq_sp,svc_sp)):
        raise ValueError('unknown/misaligned bank pointers')
    sys_key,irq_key,svc_key=(mapper(1,v) for v in (sys_sp,irq_sp,svc_sp))
    low=mapper(1,sys_sp&~0xffff)
    if not low<=sys_key<irq_key<svc_key or svc_key-low>65536:
        raise ValueError('stack layout not a single ordered physical bank')
    return {'ranges':[(low,sys_key-low),(irq_key,svc_key-irq_key)],
        'handler_confinement_proved':False,'role':'entry-layout policy, not BIOS footprint'}

def range_observations(ranges,accesses,frames,mapper):
    hits=[];live=[]
    for e in accesses:
        if e['kind'] not in ('read','instruction','opaque_stack_restore'):continue
        cpu=e['cpu'];a=e.get('guest_address',e.get('address',e.get('pc')))
        width=e.get('width',4 if e.get('mode','arm')=='arm' else 2)
        off=e['physical_address'] if 'physical_address' in e else mapper(cpu,a)
        if any(off<b+n and b<off+width for b,n in ranges):hits.append(e)
    for cpu,tag,mode,sp in frames:
        # A pending SP is a necessary boundary marker, not a complete frame size.
        off=mapper(cpu,sp)
        if any(b<=off<b+n for b,n in ranges):live.append([cpu,tag,mode,sp])
    return {'observations':hits,'frame_boundaries_inside':live,
            'handler_confinement_proved':False,'complete_frame_extent_proved':False}

def protected_overlaps(ranges,protected):
    """Already-executable or required continuation bytes cannot be scratch."""
    return [(a,n) for a,n in protected if any(a<b+m and b<a+n for b,m in ranges)]

def stack_gap(low,sp,protected):
    """Largest descending interval not crossing a known protected object.

    It is a maximum allowable budget, not proof that a handler fits in it.
    """
    if not 0<=low<sp or (low|sp)&3:raise ValueError('invalid stack gap bounds')
    if any(a<sp<a+n for a,n in protected):raise ValueError('SP lies inside protected object')
    boundary=max([low]+[a+n for a,n in protected if low<=a<sp and a+n<=sp])
    boundary=(boundary+3)&~3
    return {'range':(boundary,sp-boundary),'handler_fits_proved':False}

def conservative_outputs(registers,known,flags,pending,site):
    if flags&63!=63 or not pending or pending[-1][0]!=1 or pending[-1][2]!=31:
        raise ValueError('System Thumb service with ordered caller required')
    if not {0,13,14,15}.issubset(known) or registers[15]!=site or pending[-1][1]!=registers[14] or pending[-1][3]<registers[13]:
        raise ValueError('unproved service input/return')
    if not 1<=registers[0]<=0x7fffffff:raise ValueError('unsupported duration')
    out=list(registers);valid=set(known)-set(CALL_VOLATILE)
    for r in CALL_VOLATILE:out[r]=0 # unavailable backing, never a supplied value
    out[15]=site+2
    return {'registers':out,'known_registers':sorted(valid),'flags':flags,
        'flags_known':0,'pending':deepcopy(pending),'service_ran':False,
        'scope':'hypothetical caller-compatible API outputs; not BIOS evidence'}

def wrapper_return(registers,known,flags,pending,site,raw):
    if raw!=0x4770 or flags&63!=63 or registers[15]!=site+2 or 14 not in known:
        raise ValueError('unproved Thumb wrapper return')
    tag=registers[14]
    if not pending or pending[-1]!=[1,tag,31,registers[13]]:
        raise ValueError('mixed-mode return order/SP differs')
    if not tag&1 and tag&3:raise ValueError('unaligned ARM return')
    out=list(registers);out[15]=tag&~1
    return {'registers':out,'known_registers':sorted(known),
        'flags':(flags&~32)|((tag&1)<<5),'pending':deepcopy(pending[:-1])}
