"""Independent offline bounded port-API schedule; never linked to native code."""
from copy import deepcopy
from native_arm_admission import require_inputs
from sync_delay_contract import conservative_outputs,wrapper_return

def run(engine,first,quantum,site,limit,event_base=0):
    if first not in (0,1) or quantum not in (1,2,4) or limit<=0:raise ValueError('schedule bounds')
    now=0;turn=first;left=0;deadline=None;requests=0;halted=[False,False]
    output_count=[0,0];events=[];checkpoints=[];retired=[];memory=[0,0]
    def event(kind,c,pc,a,b):
        if len(events)+event_base>=256:raise ValueError('independent event bound')
        events.append([kind,c,pc,a,b,now])
    def complete():
        nonlocal deadline
        if deadline is None or now<deadline:return
        p=engine.cpu[1];d=conservative_outputs(p['registers'],set(p['known_registers']),p['flags'],p['pending'],site)
        if p['pending'][-1][3]!=p['registers'][13]:raise ValueError('exact caller SP required')
        event(4,1,site,site+2,0)
        p.update(registers=d['registers'],known_registers=d['known_registers'],flags=d['flags'],flags_known=0,pc=site+2,stopped=None)
        deadline=None;checkpoints.append({'why':'completion','time':now,'cpu':deepcopy(engine.cpu)})
    for _ in range(limit+1):
        complete()
        if all(halted):break
        def blocked(c):return halted[c] or c==1 and deadline is not None
        if blocked(turn):turn^=1;left=0
        if blocked(turn):
            if deadline is None:raise ValueError('no runnable peer or deadline')
            now=deadline;complete();continue
        if len(retired)>=limit or now>=limit:raise ValueError('independent execution bound')
        c=turn;p=engine.cpu[c];pc=p['pc'];begin=len(engine.trace)
        if p['flags']&32:
            if c!=1:raise ValueError('unsupported Thumb CPU')
            if pc==site:
                if requests:raise ValueError('second request must not execute')
                if engine.word(c,pc,2)!=0xdf03 or engine.word(c,pc+2,2)!=0x4770:raise ValueError('wrapper identity')
                d=conservative_outputs(p['registers'],set(p['known_registers']),p['flags'],p['pending'],site)
                if p['pending'][-1][3]!=p['registers'][13] or any(f[2]==19 for f in p['pending']):raise ValueError('unsupported live frame')
                duration=p['registers'][0]
                if duration>limit-now:raise ValueError('deadline bound')
                event(3,c,pc,duration,1);deadline=now+duration;requests+=1
                p['steps']+=1;engine.trace.append({'kind':'instruction','cpu':c,'pc':pc,'raw':0xdf03,'mode':'thumb'})
                checkpoints.append({'why':'request','time':now,'cpu':deepcopy(engine.cpu)})
            elif pc==site+2:
                before_depth=len(p['pending']);a=wrapper_return(p['registers'],set(p['known_registers']),p['flags'],p['pending'],site,engine.word(c,pc,2))
                event(1,c,pc,a['registers'][15],before_depth)
                p.update(registers=a['registers'],known_registers=a['known_registers'],flags=a['flags'],pc=a['registers'][15],pending=a['pending'],steps=p['steps']+1)
                engine.trace.append({'kind':'instruction','cpu':c,'pc':pc,'raw':0x4770,'mode':'thumb'})
                checkpoints.append({'why':'wrapper-return','time':now,'cpu':deepcopy(engine.cpu)})
            else:raise ValueError('unsupported Thumb site')
        else:
            raw=engine.word(c,pc,4)
            require_inputs(raw,sum(1<<r for r in p['known_registers']),p['flags_known'])
            if engine.step(c)!='progress':raise ValueError('independent ARM continuation rejected: '+str(p['stopped']))
            for e in engine.trace[begin:]:
                if e['kind'] in ('read','write','opaque_stack_write','opaque_stack_restore','io_read','io_write'):memory[c]+=1
                if e['kind'] in ('io_read','io_write'):
                    event(5 if e['kind']=='io_read' else 6,c,pc,e['address'],e['value'])
                    if e['kind']=='io_write':
                        output_count[c]+=1
                        if c==1:
                            if not requests or deadline is not None or not any(x['why']=='wrapper-return' for x in checkpoints):raise ValueError('premature peer signal')
                            halted[c]=True
                        elif output_count[c]==2:halted[c]=True
                if e['kind']=='boundary':
                    b=e['event'];k={1:0,2:1,4:2}.get(b['kind'])
                    if k is None:raise ValueError('unsupported boundary')
                    event(k,c,pc,b['target'],b['registers'][14] if k==0 else b['depth']+1 if k==1 else 0)
        retired.append([c,pc]);now+=1;complete()
        left=(left or quantum)-1
        if not left:turn=c^1
    else:raise ValueError('independent loop bound')
    if not all(halted) or requests!=1 or output_count!=[2,1]:raise ValueError('connected stop not established')
    return {'cpu':deepcopy(engine.cpu),'events':events,'retired':retired,'memory_ops':memory,
        'time':now,'requests':requests,'ipc':deepcopy(engine.model.s),'checkpoints':checkpoints,
        'first':first,'quantum':quantum,'instruction_count':[sum(c==j for c,_ in retired) for j in (0,1)]}
