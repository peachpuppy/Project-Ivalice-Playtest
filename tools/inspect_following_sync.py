"""Bounded OFFLINE following-sync and delay-obligation investigation.

Never generates/builds/runs original code. No ROM, BIOS/firmware or overlays.
All recovered instructions, state and detailed reports remain private.
"""
import argparse
from copy import deepcopy
import hashlib
import json
from pathlib import Path

from arm9_memory_probe import private_paths,decode
from arm9_init_reference import evaluate,condition
from arm9_pair_reference import branch_target
from arm7_admission_rules import FlagValidity,ALL
from copied_word_provenance import copied_word_sources
from entry_copy_contract import arm7_main_ram_address
from ipc_reference import IpcReference
from native_probe_paths import native_init_executable
from prepare_native_sync_cases import key,OFFSETS,SIZES,frames
from probe_arm9_translation import digest
from sync_delay_contract import typed_boundary,effect_ranges,range_observations,protected_overlaps,stack_gap,conservative_outputs,wrapper_return,state_checkpoint

BASE=0x10000000

def bank_evidence(meta,image,prefix,out):
    rows={e['pc']:{'pc':e['pc'],'raw':e['raw']} for e in prefix['audit'] if e['kind']=='instruction'}
    state={};banks={};history=[];ime=None
    def record(e):
        if e['kind']!='instruction':return
        mode=state['flags']&31;regs=state['registers'];known=set(state['known_registers'])
        current={'mode':mode,'sp_known':13 in known,'lr_known':14 in known,
            'sp':regs[13] if 13 in known else None,'lr':regs[14] if 14 in known else None}
        if banks.get(mode)!=current:history.append(dict(current,pc=e['pc']));banks[mode]=current
    def write(a,w,v):
        nonlocal ime
        if a==0x04000208 and w==4 and not v&1:ime=0;return True
        return False
    evaluate(list(rows.values()),[],meta['entry'],prefix['fault']['pc'],[],image,meta['image_base'],
        initial_sp=None,initial_regs={i:meta['entry'] if i==15 else None for i in range(16)},
        initial_psr=0xdf,analysis_banked_modes=True,state_out=state,audit=record,
        allowed_writes=[(0x02000000,0x02000000)],io_write=write,
        io_read=lambda a,w:ime if a==0x04000208 else None,
        analysis_status_contract=lambda v:ime==0 and v&31 in (18,19,31) and not v&32)
    if set(banks)!={18,19,31} or any(not b['sp_known'] for b in banks.values()):
        raise ValueError('original initialized bank pointers not established')
    return {'banks':banks,'history':history,'ROM_entry_mode_supplied':True,'initial_LR_unknown':True,
        'native_execution':False,'prefix_instructions':state['counts']['instructions']}

def arm9_frames(events):
    pending=[]
    for e in events:
        if e['kind'] in (1,2,4):pending=typed_boundary(pending,e,0)
    return pending

class Investigation:
    def __init__(self,args,case,peer,host,accepted,prov,meta,arm7,arm9,banks):
        self.args=args;self.prov=prov;self.meta=meta;self.arm7=arm7;self.arm9=arm9;self.banks=banks
        self.mapping=args.copy_mapping
        d=args.checkpoint;data=(d/('case%d-final-bytes.bin'%case)).read_bytes();state=(d/('case%d-final-state.bin'%case)).read_bytes()
        if len(data)!=sum(SIZES) or len(state)!=len(data):raise ValueError('accepted physical snapshot length differs')
        self.memory={BASE+i:v for i,v in enumerate(data) if state[i]==1};self.mask=bytearray(state)
        self.model=IpcReference(host['ipc_final']);self.cpu=[];self.trace=[];self.decoded=args.decode_cache;self.sealed=set();self.opaque=[{},{}];self.last_unavailable=None
        for c,report,pending in ((0,host,arm9_frames(accepted['events'])),(1,peer,frames(peer['audit']))):
            s=report['state'];p={'registers':list(s['registers']),'known_registers':list(s['known_registers']),
                'flags':s['flags'],'flags_known':ALL,'pc':s['pc'],'pending':pending,'steps':0,'stopped':None}
            if [f[1] for f in pending]!=s['frames']:raise ValueError('checkpoint pending order differs')
            self.cpu.append(p)
            for e in report['audit']:
                if e['kind']=='instruction':self.sealed.update(BASE+key(c,e['pc']+j) for j in range(4))
            for a,label in s.get('opaque_stack',{}).items():self.opaque[c][BASE+key(c,int(a))]=label
        self.stack_windows=[(BASE+OFFSETS[1],SIZES[1]),(BASE+OFFSETS[4],SIZES[4])]
    def word(self,c,pc,n):
        if pc&(n-1):raise ValueError('unaligned candidate PC')
        a=BASE+key(c,pc)
        if any(a+j not in self.memory or self.mask[a+j-BASE]!=1 for j in range(n)):
            self.last_unavailable={'cpu':c,'pc':pc,'width':n,'known_bytes':[a+j in self.memory for j in range(n)],
                'states':[self.mask[a+j-BASE] for j in range(n)]}
            raise ValueError('candidate bytes unavailable')
        actual=bytes(self.memory[a+j] for j in range(n))
        if c==0:
            if not 0x02000000<=pc<=0x02000000+len(self.arm9)-n:raise ValueError('new ARM9 copied target needs separate provenance')
            expected=self.arm9[pc-0x02000000:pc-0x02000000+n]
        elif self.meta['image_base']<=pc<=self.meta['image_base']+len(self.arm7)-n:
            expected=self.arm7[pc-self.meta['image_base']:pc-self.meta['image_base']+n]
        else:
            if any(pc+j not in self.mapping for j in range(n)):raise ValueError('copied candidate lacks source mapping')
            expected=bytes(self.arm7[self.mapping[pc+j]['source']-self.meta['image_base']] for j in range(n))
        if actual!=expected:raise ValueError('candidate modified since established image/copy')
        return int.from_bytes(actual,'little')
    def fact(self,c,pc,n):
        raw=self.word(c,pc,n);tag=(c,pc,n)
        if tag not in self.decoded:
            path=self.args.out/('decode-%d-%08x-%d.tsv'%(c,pc,n))
            # One row is enough; no whole-image rescan or callee listing.
            self.decoded[tag]=decode(self.args.decoder,raw.to_bytes(n,'little'),pc,
                mode='arm' if n==4 else 'thumb',output=path)[0]
        return self.decoded[tag]
    def step(self,c):
        p=self.cpu[c]
        if p['stopped']:return p['stopped']
        pc=p['pc'];n=2 if p['flags']&32 else 4
        try:r=self.fact(c,pc,n)
        except ValueError as e:p['stopped']=str(e);return p['stopped']
        if n==2:
            p['stopped']='delay request boundary' if c==1 and r['raw']==0xdf03 else 'unsupported Thumb operation'
            self.trace.append({'kind':'boundary_stop','cpu':c,'pc':pc,'reason':p['stopped'],'raw':r['raw']})
            return p['stopped']
        valid=FlagValidity(p['flags_known'])
        try:valid.before(r['raw'])
        except ValueError as e:p['stopped']=str(e);return p['stopped']
        taken=condition(r['raw']>>28,p['flags']);raw=r['raw'];pending=deepcopy(p['pending'])
        if taken and raw&0x0ffffff0==0x012fff10 and raw&15!=14:
            rn=raw&15
            if rn not in p['known_registers']:p['stopped']='unknown tail input';return p['stopped']
            tag=p['registers'][rn]
            if tag&1:
                try:fact=self.fact(c,tag&~1,2)
                except ValueError as e:p['stopped']=str(e);return p['stopped']
                if c!=1 or fact['raw']!=0xdf03:p['stopped']='unadmitted Thumb handoff';return p['stopped']
                self.trace.extend([{'kind':'instruction','cpu':c,'pc':pc,'raw':raw,'mode':'arm'},
                    {'kind':'boundary','cpu':c,'event':{'kind':4,'target':tag,'registers':list(p['registers']),'flags':p['flags'],'depth':len(pending)}}])
                p['registers'][15]=tag&~1;p['pc']=tag&~1;p['flags']|=32;p['steps']+=1;return 'progress'
        calls=set();tails=set()
        if taken and raw&0x0f000000==0x0b000000:
            target=branch_target(raw,pc)
            try:self.word(c,target,4)
            except ValueError as e:p['stopped']=str(e);return p['stopped']
            calls.add(target)
        if taken and raw&0x0ffffff0==0x012fff10 and raw&15!=14:
            tag=p['registers'][raw&15]
            try:self.word(c,tag,4)
            except ValueError as e:p['stopped']=str(e);return p['stopped']
            tails.add(tag)
        trial=IpcReference(self.model.s);state={};events=[]
        def read(a,w):
            if a in (0x04000180,0x04000184,0x04000208,0x04000210,0x04000214,0x04100000):return trial.access(c,a,w)
            return None
        def write(a,w,v):
            if a==0x04000208 and v&1:raise ValueError('interrupt delivery not supported')
            if a in (0x04000180,0x04000184,0x04000208,0x04000210,0x04000214,0x04000188):trial.access(c,a,w,v);return True
            return False
        def record(e):
            nonlocal pending
            e=dict(e,cpu=c,mode='arm')
            if e['kind'] in ('read','write','opaque_stack_write','opaque_stack_restore'):e['physical_address']=e['address']
            if e['kind'] in ('write','opaque_stack_write') and any(e['address']+j in self.sealed for j in range(e['width'])):
                raise ValueError('write overlaps previously executed physical code')
            if e['kind']=='boundary':pending=typed_boundary(pending,e['event'],c)
            events.append(e)
        known=set(p['known_registers']);reason='unexpected completion'
        try:
            evaluate([r],[],pc,0xffffffff,calls,b'',0,initial_regs={i:v if i in known else None for i,v in enumerate(p['registers'])},
                initial_sp=p['registers'][13] if 13 in known else None,initial_psr=p['flags'],
                initial_frames=[f[1] for f in p['pending']],initial_memory=self.memory,
                address_mapper=lambda a,w:BASE+key(c,a),allowed_writes=[(BASE,sum(SIZES))],
                analysis_banked_modes=True,analysis_status_contract=lambda v:v&31==31 and not v&32,
                analysis_opaque_stack=self.stack_windows[c],initial_opaque_stack=self.opaque[c],
                io_read=read,io_write=write,state_out=state,audit=record,step_limit=1,tail_targets=tails,allow_suspended=True)
        except ValueError as e:reason=str(e)
        if reason not in ('unresolved control-flow target','reference instruction budget') or state.get('counts',{}).get('instructions')!=1:
            p['stopped']=reason;self.trace.append({'kind':'failed_instruction','cpu':c,'pc':pc,'raw':raw,'reason':reason,'partial_events':events});return reason
        if state['flags']&31!=p['flags']&31:p['stopped']='new bank/mode requires separate admission';return p['stopped']
        self.model=trial;self.memory.update(state['writes'])
        for a in state['writes']:self.mask[a-BASE]=1
        for a in state['opaque_stack']:self.memory.pop(a,None);self.mask[a-BASE]=2
        self.opaque[c]=state['opaque_stack'];self.sealed.update(BASE+key(c,pc+j) for j in range(4))
        valid.after(raw,taken);p.update(registers=list(state['registers']),known_registers=state['known_registers'],
            flags=state['flags'],flags_known=valid.known,pc=state['pc'],pending=pending,steps=p['steps']+1)
        self.trace.extend(events)
        why='sync-output-committed' if any(e['kind']=='io_write' for e in events) else 'call-or-return-committed' if any(e['kind']=='boundary' for e in events) else 'poll-back-edge-exit' if raw&0x0f000000==0x0a000000 and raw>>28!=14 and branch_target(raw,pc)<pc and not taken else None
        if why:self.trace.append({'kind':'checkpoint','cpu':c,'state':state_checkpoint(p,why)})
        return 'progress'
    def abstract_completion(self,ranges):
        p=self.cpu[1];site=p['pc'];fact=self.fact(1,site,2)
        if fact['raw']!=0xdf03 or self.word(1,site+2,2)!=0x4770:raise ValueError('exact service wrapper not established')
        protected=[(a,1) for a in self.sealed]+[(BASE+key(1,site),4)]
        if protected_overlaps(ranges,protected):raise ValueError('candidate scratch overlaps executable/continuation bytes')
        d=conservative_outputs(p['registers'],set(p['known_registers']),p['flags'],p['pending'],site)
        self.trace.append({'kind':'hypothetical_api_completion','cpu':1,'pc':site,'no_service_executed':True,
            'BIOS_equivalence_not_proved':True,'ranges':ranges,'duration_input':p['registers'][0],
            'completion_order_supplied_not_timed':True})
        for a,n in ranges:
            for j in range(n):self.memory.pop(a+j,None);self.mask[a+j-BASE]=3
            for c in (0,1):self.opaque[c]={k:v for k,v in self.opaque[c].items() if not a<=k<a+n}
        p.update(registers=d['registers'],known_registers=d['known_registers'],flags=d['flags'],flags_known=0,pc=site+2,stopped=None)
        p['steps']+=1 # Hypothetical SVC retirement only; no handler executed.
        self.trace.append({'kind':'checkpoint','cpu':1,'state':state_checkpoint(p,'delay-api-output-unavailable')})
        after=wrapper_return(p['registers'],set(p['known_registers']),p['flags'],p['pending'],site,self.word(1,site+2,2))
        p.update(registers=after['registers'],known_registers=after['known_registers'],flags=after['flags'],pc=after['registers'][15],pending=after['pending'])
        p['steps']+=1 # Authored structural BX expectation, not native execution.
        self.trace.append({'kind':'hypothetical_wrapper_bx','cpu':1,'pc':site+2,'target':p['pc'],'no_native_execution':True})
        self.trace.append({'kind':'checkpoint','cpu':1,'state':state_checkpoint(p,'wrapper-return-committed')})

def investigate(args):
    root=args.saved_root;out=args.out;repo=Path(__file__).resolve().parents[1]
    names={'meta':'ipc-arm7-analysis-20261102-01/startup-ipc-private.json',
        'arm7':'ipc-arm7-analysis-20261102-01/main-arm7-private.bin','arm9':'ipc-arm9-native-20261102-02/main-image-private.bin',
        'prefix':'arm7-entry-prefix-20261102-01/loader-path-private.json','prov':'arm7-entry-provenance-20261102-03/entry-provenance-private.json',
        'peer':'arm7-sync-entry-20261102-04/sync-entry-private.json','order':'native-sync-order-20261102-02/sync-order-private.json',
        'accepted':'ipc-arm9-native-20261102-02/loader-reference-private.json'}
    paths={k:root/v for k,v in names.items()};private_paths(args.private_root,list(paths.values())+[out,args.checkpoint])
    if out.exists():raise ValueError('fresh private output required')
    tracked=[Path(__file__).resolve()]+[repo/'tools'/n for n in ('sync_delay_contract.py','arm9_init_reference.py','arm9_pair_reference.py',
        'arm7_admission_rules.py','prepare_native_sync_cases.py','arm9_memory_probe.py','copied_word_provenance.py',
        'entry_copy_contract.py','ipc_reference.py','native_probe_paths.py','probe_arm9_translation.py')]
    source_hashes={str(p.relative_to(repo)):digest(p) for p in tracked};input_hashes={k:digest(p) for k,p in paths.items()};decoder_hash=digest(args.decoder)
    load=lambda k:json.loads(paths[k].read_text());result=json.loads((args.checkpoint/'execution-result-private.json').read_text())
    if not result['native_verified']:raise ValueError('accepted result absent')
    executable=args.checkpoint/'cmake-build/Release/native_sync_test.exe'
    if digest(executable)!=result['executable_sha256']:raise ValueError('accepted binary changed')
    manifest=json.loads((args.checkpoint/'native-sync-experiment-private.json').read_text())
    for name,sha in manifest['files'].items():
        path=args.checkpoint/name;private_paths(args.private_root,[path])
        if digest(path)!=sha:raise ValueError('accepted case input changed')
    out.mkdir(parents=True);meta=load('meta');arm7=paths['arm7'].read_bytes();arm9=paths['arm9'].read_bytes()
    if digest(paths['arm7'])!=meta['image_sha256']:raise ValueError('saved ARM7 identity differs')
    banks=bank_evidence(meta,arm7,load('prefix'),out)
    (out/'bank-evidence-private.json').write_text(json.dumps(banks,indent=2)+'\n')
    peer=load('peer');order=load('order');accepted=load('accepted');prov=load('prov');reports=[]
    args.copy_mapping,_=copied_word_sources(prov['second_audit'],arm7,meta['image_base']);args.decode_cache={}
    for case in range(2):
        host=next(r for r in order['reports'] if r['case']==case and r['order']=='baseline-before-peer')
        for schedule in ('arm9-first','arm7-first','alternating'):
            engine=Investigation(args,case,peer['reports'][case],host,accepted['cases'][case],prov,meta,arm7,arm9,banks)
            if schedule!='alternating':
                first=0 if schedule=='arm9-first' else 1
                for _ in range(128):
                    if engine.step(first)!='progress':break
            for _ in range(256):
                for c in (1,0):
                    if engine.cpu[c]['steps']<256 and not engine.cpu[c]['stopped']:engine.step(c)
                if all(p['stopped'] or p['steps']>=256 for p in engine.cpu):break
            for p in engine.cpu:
                if not p['stopped']:p['stopped']='bounded continuation limit'
            report={'case':case,'schedule':schedule,'cpu':deepcopy(engine.cpu),'trace':deepcopy(engine.trace),
                'ipc':deepcopy(engine.model.s),'native_execution':False,'original_service_executed':False}
            p=engine.cpu[1]
            if p['stopped']=='delay request boundary':
                policy=effect_ranges(p['registers'][13],banks['banks'][18]['sp'],banks['banks'][19]['sp'],lambda c,a:BASE+key(c,a))
                accesses=[e for e in engine.trace if e['kind'] in ('read','instruction','opaque_stack_restore')]
                observations=range_observations(policy['ranges'],accesses,[f for c in engine.cpu for f in c['pending']],lambda c,a:BASE+key(c,a))
                protected=[(a,1) for a in engine.sealed]+[(BASE+key(1,p['pc']),4)]
                conflicts=protected_overlaps(policy['ranges'],protected)
                report['scratch_policy']=dict(policy,observations_before_request=observations,
                    executable_conflicts=conflicts,admission='REJECTED: code/continuation overlap' if conflicts else 'CONFINEMENT UNPROVED')
                # Separate dependency-only hypothesis: a project-owned host delay
                # does not access guest RAM. This does NOT prove BIOS scratch
                # effects, and cannot admit an original run without approval.
                start=len(engine.trace);engine.abstract_completion([])
                for _ in range(128):
                    if engine.step(1)!='progress':break
                post=engine.trace[start:]
                report['hypothetical_post_delay']={'cpu':deepcopy(engine.cpu[1]),'trace':post,'no_service_executed':True,
                    'unavailable_candidate':engine.last_unavailable,
                    'assumption':'hypothetical host-side API with no guest RAM effects; not BIOS confinement/equivalence',
                    'observations':range_observations(policy['ranges'],[e for e in post if e['kind'] in ('read','instruction','opaque_stack_restore')],
                        [f for c in engine.cpu for f in c['pending']],lambda c,a:BASE+key(c,a))}
                later=[e for e in post if e['kind'] in ('read','instruction','opaque_stack_restore')]
                observed=[]
                for e in later:
                    a=e.get('physical_address',BASE+key(e['cpu'],e.get('guest_address',e.get('pc'))));observed.append((a,e.get('width',4)))
                report['scratch_policy']['maximum_system_gap']=stack_gap(BASE+OFFSETS[4],BASE+key(1,report['cpu'][1]['registers'][13]),protected+observed)
                rounds=[]
                for round_index in range(4):
                    first=len(engine.trace)
                    if engine.cpu[0]['stopped']=='bounded continuation limit':engine.cpu[0]['stopped']=None
                    for _ in range(128):
                        if engine.step(0)!='progress':break
                    if not engine.cpu[0]['stopped']:engine.cpu[0]['stopped']='bounded continuation limit'
                    rounds.append({'round':round_index,'cpu':deepcopy(engine.cpu),'trace':deepcopy(engine.trace[first:]),
                        'no_original_service_executed':True,'completion_order_supplied_not_timed':True})
                    if round_index==3 or engine.cpu[1]['stopped']!='delay request boundary' or engine.cpu[0]['stopped']!='bounded continuation limit':break
                    engine.abstract_completion([])
                    for _ in range(128):
                        if engine.step(1)!='progress':break
                report['hypothetical_following_rounds']=rounds
                report['hypothetical_full_trace']=deepcopy(engine.trace[start:])
            reports.append(report)
    if any(digest(repo/name)!=sha for name,sha in source_hashes.items()) or any(digest(paths[name])!=sha for name,sha in input_hashes.items()) or digest(args.decoder)!=decoder_hash:
        raise ValueError('offline analysis inputs/sources changed during audit')
    record={'offline_only':True,'original_execution':False,'approval_required_for_next_original_run':True,
        'inputs':input_hashes,'checkpoint_result_sha256':digest(args.checkpoint/'execution-result-private.json'),
        'sources':source_hashes,'decoder_artifact_sha256':decoder_hash,'inputs_sources_stable':True,'banks':banks,'reports':reports}
    (out/'following-sync-private.json').write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({'offline_only':True,'reports':[{'case':r['case'],'schedule':r['schedule'],
        'steps':[p['steps'] for p in r['cpu']],'stops':[p['stopped'] for p in r['cpu']],
        'hypothetical_stop':r.get('hypothetical_post_delay',{}).get('cpu',{}).get('stopped')} for r in reports]},indent=2))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','saved-root','checkpoint','out','decoder'):p.add_argument('--'+n,type=Path,required=True)
    investigate(p.parse_args())
