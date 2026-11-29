"""Bounded conditional startup investigation only; never a native fallback.

The modeled port API is explicit. No BIOS instructions/results or peer replies
are supplied. A root-frame return is a declared local analysis checkpoint.
"""
from copy import deepcopy
from native_arm_admission import require_inputs
from sync_delay_contract import conservative_outputs,wrapper_return

def investigate(engine,first,quantum,site,step_limit=65536,event_limit=8192,request_limit=64,stop_frames=None,stop_depths=None,per_call_max=None,delay_budget=None):
    if first not in (0,1) or quantum not in (1,2,4) or min(step_limit,event_limit,request_limit)<=0:
        raise ValueError('unsupported investigation bounds')
    if any(v is not None and (type(v) is not int or not 0<v<=0x7fffffff) for v in (per_call_max,delay_budget)):
        raise ValueError('invalid explicit delay admission limits')
    roots=[deepcopy(p['pending'][-1]) if p['pending'] else None for p in engine.cpu]
    if any(f is None for f in roots):raise ValueError('supported protocol caller frames required')
    root_depth=[len(p['pending']) for p in engine.cpu]
    if stop_frames is not None or stop_depths is not None:
        if stop_frames is None or stop_depths is None or len(stop_frames)!=2 or len(stop_depths)!=2:
            raise ValueError('complete declared caller-stop metadata required')
        for c,(frame,depth) in enumerate(zip(stop_frames,stop_depths)):
            if type(depth) is not int or not 1<=depth<=len(engine.cpu[c]['pending']) or len(frame)!=4 or frame[0]!=c or engine.cpu[c]['pending'][depth-1]!=frame:
                raise ValueError('declared stop is not an existing ordered caller frame')
        roots=deepcopy(stop_frames);root_depth=list(stop_depths)
    now=0;turn=first;left=0;deadline=None;parked=[False,False];events=[];requests=[];retired=[];checkpoints=[]
    memory_ops=[0,0];writes=[0,0];returns=[False,False];failure=None;delay_used=0
    def emit(kind,c,pc,a,b):
        if len(events)>=event_limit:raise ValueError('offline event limit')
        events.append([kind,c,pc,a,b,now])
    def complete():
        nonlocal deadline
        if deadline is None or deadline>now:return
        p=engine.cpu[1]
        if p['pending'][-1][3]!=p['registers'][13]:raise ValueError('service caller SP differs')
        d=conservative_outputs(p['registers'],set(p['known_registers']),p['flags'],p['pending'],site)
        emit(4,1,site,site+2,0);p.update(registers=d['registers'],known_registers=d['known_registers'],flags=d['flags'],flags_known=0,pc=site+2,stopped=None)
        checkpoints.append({'why':'modeled-PC-API-completion','time':now,'cpu':deepcopy(engine.cpu)});deadline=None
    while len(retired)<step_limit and now<step_limit:
        try:
            complete()
            if all(parked):break
            def blocked(c):return parked[c] or c==1 and deadline is not None
            if blocked(turn):turn^=1;left=0
            if blocked(turn):
                if deadline is None:raise ValueError('no runnable CPU or admitted deadline')
                now=deadline;complete();continue
            c=turn;p=engine.cpu[c];pc=p['pc'];begin=len(engine.trace)
            if p['flags']&32:
                if c!=1 or pc not in (site,site+2):raise ValueError('new Thumb site requires admission')
                if pc==site:
                    if len(requests)>=request_limit:raise ValueError('offline request limit')
                    if engine.word(c,site,2)!=0xdf03 or engine.word(c,site+2,2)!=0x4770:raise ValueError('port wrapper changed')
                    conservative_outputs(p['registers'],set(p['known_registers']),p['flags'],p['pending'],site)
                    if p['pending'][-1][3]!=p['registers'][13] or any(f[2]==19 for f in p['pending']):raise ValueError('unsupported live service frame')
                    duration=p['registers'][0]
                    if per_call_max is not None and duration>per_call_max:raise ValueError('PC API per-call maximum exceeded')
                    if delay_budget is not None and duration>delay_budget-delay_used:raise ValueError('PC API cumulative delay budget exceeded')
                    if duration>step_limit-now:raise ValueError('offline delay/time bound')
                    if event_limit-len(events)<2:raise ValueError('offline request event capacity')
                    requests.append({'time':now,'input':duration,'frames':deepcopy(p['pending'])})
                    emit(3,c,pc,duration,1);deadline=now+duration;p['steps']+=1;delay_used+=duration
                    engine.trace.append({'kind':'instruction','cpu':c,'pc':pc,'raw':0xdf03,'mode':'thumb'})
                    checkpoints.append({'why':'request','time':now,'cpu':deepcopy(engine.cpu)})
                else:
                    before=len(p['pending']);d=wrapper_return(p['registers'],set(p['known_registers']),p['flags'],p['pending'],site,engine.word(c,pc,2))
                    emit(1,c,pc,d['registers'][15],before)
                    p.update(registers=d['registers'],known_registers=d['known_registers'],flags=d['flags'],pc=d['registers'][15],pending=d['pending'],steps=p['steps']+1)
                    engine.trace.append({'kind':'instruction','cpu':c,'pc':pc,'raw':0x4770,'mode':'thumb'})
                    checkpoints.append({'why':'wrapper-return','time':now,'cpu':deepcopy(engine.cpu)})
            else:
                raw=engine.word(c,pc,4)
                require_inputs(raw,sum(1<<r for r in p['known_registers']),p['flags_known'])
                if engine.step(c)!='progress':raise ValueError(str(p['stopped']))
                for e in engine.trace[begin:]:
                    if e['kind'] in ('read','write','opaque_stack_write','opaque_stack_restore','io_read','io_write'):memory_ops[c]+=1
                    if e['kind'] in ('io_read','io_write'):
                        emit(5 if e['kind']=='io_read' else 6,c,pc,e['address'],e['value'])
                        if e['kind']=='io_write':
                            writes[c]+=1;checkpoints.append({'why':'original-conditional-output','time':now,'cpu':deepcopy(engine.cpu)})
                    if e['kind']=='boundary':
                        b=e['event'];kind={1:0,2:1,4:2}.get(b['kind'])
                        if kind is None:raise ValueError('unsupported transfer')
                        emit(kind,c,pc,b['target'],b['registers'][14] if kind==0 else b['depth']+1 if kind==1 else 0)
                        if kind==1 and b['target']==roots[c][1] and len(p['pending'])==root_depth[c]-1:
                            returns[c]=True;parked[c]=True
                            checkpoints.append({'why':'protocol-caller-return','cpu_id':c,'time':now,'cpu':deepcopy(engine.cpu)})
            retired.append([c,pc]);now+=1;complete()
            left=(left or quantum)-1
            if not left:turn=c^1
        except (ValueError,KeyError,RuntimeError) as error:
            failure={'reason':str(error),'time':now,'cpu':turn,'state':deepcopy(engine.cpu),'last_trace':deepcopy(engine.trace[-12:])};break
    if not all(parked) and failure is None:failure={'reason':'offline step/time bound','time':now,'cpu':turn,'state':deepcopy(engine.cpu)}
    pending=None
    if deadline is not None:
        p=engine.cpu[1]
        pending={'active':True,'cpu':1,'request_pc':site,'continuation':site+2,'deadline':deadline,
            'entered_at':requests[-1]['time'],'input':requests[-1]['input'],'frames':deepcopy(p['pending']),
            'depth':len(p['pending']),'sp':p['registers'][13],'lr':p['registers'][14],'control':p['flags']&255}
    return {'first':first,'quantum':quantum,'cpu':deepcopy(engine.cpu),'events':events,'requests':requests,
        'retired':retired,'checkpoints':checkpoints,'memory_ops':memory_ops,'output_count':writes,'root_frames':roots,
        'protocol_returns':returns,'complete':all(parked),'failure':failure,'time':now,'ipc':deepcopy(engine.model.s),
        'native_execution':False,'BIOS_equivalence_proved':False,'park_at_each_root_return':True,
        'per_call_max':per_call_max,'delay_budget':delay_budget,'additional_delay_used':delay_used,
        'pending_delay':pending,'blocked':[False,deadline is not None],'parked':parked}
