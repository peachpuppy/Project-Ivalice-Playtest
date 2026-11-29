"""Restore a native-checked projection for offline analysis, never execution.

Frozen expected state may seed this independent analysis only. A future native
driver must replay setup and continue ACTUAL native output, not this projection.
"""
from copy import deepcopy
from prepare_native_sync_cases import key,TOTAL
from native_arm_admission import metadata,require_inputs
from prepare_native_delay import SourceBoundReference
from arm9_init_reference import condition
from arm9_pair_reference import operand
import hashlib

BASE=0x10000000

class PostSyncReference(SourceBoundReference):
    """Independent exchange semantics for offline expectations only.

    The native implementation never calls this class. Other instructions retain
    the existing reference, input validity and byte-provenance gates.
    """
    def step(self,c):
        p=self.cpu[c];pc=p['pc']
        if p.get('stopped'):return p['stopped']
        try:raw=self.word(c,pc,4)
        except ValueError as error:p['stopped']=str(error);return p['stopped']
        before=deepcopy(p);begin=len(self.trace)
        if raw&0x0fb00ff0!=0x01000090:
            result=super().step(c)
            if result=='progress':
                seal_trace(self,self.trace[begin:]);record_effect(self,c,pc,raw,before,self.trace[begin:])
            return result
        events=[]
        try:
            m=require_inputs(raw,sum(1<<r for r in p['known_registers']),p['flags_known'])
            if p['flags']&63!=31:raise ValueError('exchange requires ARM System mode')
            rn=(raw>>16)&15;rd=(raw>>12)&15;rm=raw&15;n=m['memory_width'];taken=condition(raw>>28,p['flags'])
            if taken:
                a=p['registers'][rn]
                if a&(n-1) or 0x04000000<=a<0x05000000:raise ValueError('unsupported exchange alignment/I/O')
                physical=[BASE+key(c,a+j) for j in range(n)]
                current={BASE+key(c,pc+j) for j in range(4)}
                if any(v in self.sealed or v in current for v in physical):raise ValueError('exchange modifies executable bytes')
                if physical!=list(range(physical[0],physical[0]+n)):raise ValueError('noncontiguous exchange mapping')
                if any(v not in self.memory or self.mask[v-BASE]!=1 for v in physical):
                    events.append({'kind':'uninitialized_read','cpu':c,'pc':pc,'address':physical[0],'guest_address':a,'width':n})
                    raise ValueError('unknown exchange target')
                old=sum(self.memory[v]<<(8*j) for j,v in enumerate(physical));new=p['registers'][rm]&((1<<(8*n))-1)
                events.extend([{'kind':'read','cpu':c,'pc':pc,'physical_address':physical[0],'address':physical[0],'guest_address':a,'width':n,'value':old},
                    {'kind':'write','cpu':c,'pc':pc,'physical_address':physical[0],'address':physical[0],'guest_address':a,'width':n,'value':new}])
                apply_effects(self,[events[-1]]);p['registers'][rd]=old
                p['known_registers']=sorted(set(p['known_registers'])|{rd})
            p['pc']=p['registers'][15]=pc+4;p['steps']+=1
            self.sealed.update(BASE+key(c,pc+j) for j in range(4))
            self.trace.extend([{'kind':'instruction','cpu':c,'pc':pc,'raw':raw,'mode':'arm'}]+events)
            record_effect(self,c,pc,raw,before,events)
            return 'progress'
        except (ValueError,KeyError,RuntimeError) as error:
            p['stopped']=str(error);self.trace.append({'kind':'failed_instruction','cpu':c,'pc':pc,'raw':raw,'reason':str(error),'partial_events':events});return p['stopped']

def apply_effects(engine,trace):
    for e in trace:
        if e['kind'] not in ('write','opaque_stack_write'):continue
        address=e['physical_address'];width=e['width']
        if width not in (1,2,4) or not BASE<=address<=BASE+TOTAL-width:raise ValueError('unmapped checkpoint effect')
        if any(address+j in engine.sealed for j in range(width)):raise ValueError('checkpoint effect modifies sealed code')
        for j in range(width):
            a=address+j
            if e['kind']=='write':
                engine.memory[a]=(e['value']>>(8*j))&255;engine.mask[a-BASE]=1
                for opaque in engine.opaque:opaque.pop(a,None)
            else:
                engine.memory.pop(a,None);engine.mask[a-BASE]=2;engine.opaque[e['cpu']][a]='unresolved saved register'

def seal_trace(engine,trace,cpu=None,site=None):
    """Include actual bridge call/return continuations, not all mapped words."""
    for e in trace:
        c=e.get('cpu',cpu)
        if c not in (0,1):raise ValueError('trace CPU unavailable')
        targets=[]
        if e['kind']=='instruction':
            n=2 if e.get('mode')=='thumb' else 4;targets.append((e['pc'],n))
            if n==2 and site is not None and e['pc']==site:targets.append((site+2,2))
        elif e['kind']=='boundary':
            b=e['event']
            if b['kind'] not in (1,2,4):continue
            target=b['target'];targets.append((target&~1,2 if target&1 else 4))
            if b['kind']==1:
                tag=b['registers'][14];targets.append((tag&~1,2 if tag&1 else 4))
        for pc,n in targets:
            engine.word(c,pc,n)
            engine.sealed.update(BASE+key(c,pc+j) for j in range(n))

def restore(engine,setup,protocol,site):
    if not protocol.get('complete') or protocol.get('protocol_returns')!=[True,True]:raise ValueError('complete checked protocol projection required')
    for report in (setup,protocol):
        # Effects and seals are interleaved: later stores must not modify an
        # already fetched word, but a prior supported copy can produce code.
        for e in report['trace']:
            apply_effects(engine,[e]);seal_trace(engine,[e],site=site)
    engine.cpu=deepcopy(protocol['cpu'])
    for p in engine.cpu:
        if p['flags']&63!=31 or 13 not in p['known_registers'] or 15 not in p['known_registers']:raise ValueError('unsupported returned entry validity')
        p['steps']=0;p['stopped']=None
    for c,p in enumerate(engine.cpu):engine.word(c,p['pc'],4)
    engine.trace=[]
    return engine

def summarize_candidate(engine,c):
    p=engine.cpu[c];n=2 if p['flags']&32 else 4
    try:
        raw=engine.word(c,p['pc'],n)
        result={'cpu':c,'pc':p['pc'],'mode':'thumb' if n==2 else 'arm','raw':raw}
        if n==4:result['admission']=metadata(raw)
        if n==4 and p.get('stopped')=='outside bounded RAM mapping':result['blocked_access']=memory_operand(raw,p)
        return result
    except ValueError as error:return {'cpu':c,'pc':p['pc'],'reason':str(error),'unavailable':deepcopy(engine.last_unavailable)}

def memory_operand(raw,p):
    m=require_inputs(raw,sum(1<<r for r in p['known_registers']),p['flags_known'])
    if m['kind'] not in ('load','store'):raise ValueError('single memory operand required')
    regs=list(p['registers']);regs[15]=p['pc']+8
    if raw&0x0c000000==0x04000000:off=operand(raw&~(1<<25),regs,p['flags']) if raw&(1<<25) else raw&0xfff
    elif raw&0x0e0000f0==0x000000b0:off=((raw>>4)&0xf0)|(raw&15) if raw&(1<<22) else regs[raw&15]
    else:raise ValueError('unsupported memory operand description')
    address=(regs[(raw>>16)&15]+(off if raw&(1<<23) else -off))&0xffffffff if raw&(1<<24) else regs[(raw>>16)&15]
    return {'address':address,'width':m['memory_width'],'writing':m['kind']=='store',
        'basis':'known operands of actually reached, unretired instruction; no bus value supplied'}

def record_effect(engine,c,pc,raw,before,events):
    m=metadata(raw)
    if not condition(raw>>28,before['flags']):return
    engine.trace.append({'kind':'register_effect','cpu':c,'pc':pc,'raw':raw,'reads':m['reads'],'writes':m['writes'],
        'known_before':before['known_registers'],'before':{r:before['registers'][r] for r in range(16) if m['reads']&(1<<r) and r in before['known_registers']},
        'known_after':engine.cpu[c]['known_registers'],'result':{r:engine.cpu[c]['registers'][r] for r in range(15) if m['writes']&(1<<r) and r in engine.cpu[c]['known_registers']},
        'flags_required':m['flags_required'],'flags_known_before':before['flags_known'],
        'memory_reads':[deepcopy(e) for e in events if e['kind']=='read']})

def memory_checkpoint(engine):
    normalized=bytearray(TOTAL);permissions=bytearray([3])*TOTAL
    for a,v in engine.memory.items():
        if engine.mask[a-BASE]==1:normalized[a-BASE]=v
    for a in engine.sealed:permissions[a-BASE]=5
    return {'state_sha256':hashlib.sha256(engine.mask).hexdigest(),
        'known_bytes_sha256':hashlib.sha256(normalized).hexdigest(),
        'derived_permissions_sha256':hashlib.sha256(permissions).hexdigest(),
        'hash_encoding':'physical-order bytes; unavailable bytes normalized only for hash, validity mask separate; never execution data',
        'seal_count':len(engine.sealed)}

def duration_derivation(trace,entry,observed):
    """Dynamic def-use evidence for known R0, independent of the translator."""
    effects=[e for e in trace if e['kind']=='register_effect' and e['cpu']==1]
    index=next((i for i in range(len(effects)-1,-1,-1) if effects[i]['writes']&1),None)
    if index is None:raise ValueError('delay duration lacks an observed R0 definition')
    nodes=[];seen=set()
    def visit(i,r):
        if (i,r) in seen:return
        seen.add((i,r));e=effects[i]
        if e['flags_required']&~e['flags_known_before']:raise ValueError('unknown duration predicate/carry dependency')
        result=e['result'].get(r,e['result'].get(str(r)))
        if r not in e['known_after'] or result is None:raise ValueError('unknown duration definition output')
        nodes.append({'register':r,'definition':deepcopy(e)})
        for source in range(15):
            if not e['reads']&(1<<source):continue
            if source not in e['known_before']:raise ValueError('unknown duration dependency')
            prior=next((j for j in range(i-1,-1,-1) if effects[j]['writes']&(1<<source)),None)
            value=e['before'].get(source,e['before'].get(str(source)))
            if prior is not None:
                previous=effects[prior]['result'].get(source,effects[prior]['result'].get(str(source)))
                if previous!=value:raise ValueError('duration def-use value mismatch')
                visit(prior,source)
            elif source not in entry['known_registers'] or entry['registers'][source]!=value:
                raise ValueError('duration dependency lacks checked entry provenance')
    visit(index,0)
    actual=effects[index]['result'].get(0,effects[index]['result'].get('0'))
    if actual!=observed or type(observed) is not int or observed<=0:raise ValueError('observed delay differs from known R0 derivation')
    return {'known_positive':True,'observed_input':observed,'nodes':nodes,
        'basis':'executed known-register definitions and observed initialized memory reads from the source-bound offline reference',
        'translator_used_for_expectations':False,'native_execution':False}

def seek_producer(engine,c,address,width,limit):
    """Conditional dependency probe with the peer held at its returned entry.

    It neither supplies the missing value nor establishes real CPU chronology.
    Stop at the first complete original write, enclosing return, or dependency.
    """
    if c not in (0,1) or width not in (1,2,4) or limit<=0 or not BASE<=address<=BASE+TOTAL-width:
        raise ValueError('invalid producer search bounds')
    if all(engine.mask[address-BASE+j]==1 for j in range(width)):raise ValueError('producer probe requires unavailable input')
    root=deepcopy(engine.cpu[c]['pending']);peer=deepcopy(engine.cpu[c^1]);retired=[];reason=None;produced=False
    for _ in range(limit):
        p=engine.cpu[c];pc=p['pc'];before=len(engine.trace)
        try:
            if p['flags']&63!=31:raise ValueError('new mode/service requires admission')
            raw=engine.word(c,pc,4);require_inputs(raw,sum(1<<r for r in p['known_registers']),p['flags_known'])
            if engine.step(c)!='progress':raise ValueError(str(p['stopped']))
            seal_trace(engine,engine.trace[before:]);retired.append([c,pc])
            if engine.cpu[c^1]!=peer:raise ValueError('producer probe changed held peer CPU')
            if all(engine.mask[address-BASE+j]==1 and address+j in engine.memory for j in range(width)):
                produced=True;break
            if len(p['pending'])<len(root):reason='enclosing caller returned before producing input';break
        except (ValueError,KeyError,RuntimeError) as error:reason=str(error);break
    else:reason='producer investigation step bound'
    return {'produced':produced,'reason':reason,'retired':retired,'cpu':deepcopy(engine.cpu),
        'value':sum(engine.memory[address+j]<<(8*j) for j in range(width)) if produced else None,
        'peer_policy':'held at native-checked returned entry for dependency investigation only',
        'real_chronology_proved':False,'original_execution':False}

def prefix_events(trace):
    """Independent logical event times for a single-CPU prefix, no services."""
    now=-1;events=[];pc=None
    for e in trace:
        if e['kind']=='instruction':now+=1;pc=e['pc']
        elif e['kind'] in ('io_read','io_write'):
            events.append([5 if e['kind']=='io_read' else 6,e['cpu'],e['pc'],e['address'],e['value'],now])
        elif e['kind']=='boundary':
            b=e['event'];kind={1:0,2:1,4:2}.get(b['kind'])
            if kind is not None:
                if pc is None:raise ValueError('boundary before observed instruction')
                events.append([kind,e['cpu'],pc,b['target'],b['registers'][14] if kind==0 else b['depth']+1 if kind==1 else 0,now])
    return events
