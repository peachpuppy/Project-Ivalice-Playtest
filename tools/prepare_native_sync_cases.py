"""Seal private independent cases and native producer/peer build inputs.

No native execution. Main-image snapshots/evidence only. All detailed data stays
private. The producer's actual native output must match, then supply, covered RAM.
"""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import re
import struct
from arm9_memory_probe import private_paths
from arm7_admission_rules import physical_wram,ALL
from audit_arm7_sync_entry import entry_registers
from audit_native_sync_order import sync_exit
from copied_word_provenance import copied_word_sources
from native_arm_admission import metadata
from prepare_native_sync import KINDS
from prepare_arm9_ipc import c_state
from probe_arm9_translation import digest

SIZES=[0x400000,0x4000,0x8000,0x8000,0x10000]
OFFSETS=[sum(SIZES[:i]) for i in range(len(SIZES))]
TOTAL=sum(SIZES)
PHYSICAL=[0x10000000+o for o in OFFSETS]
def vector(values):return '{'+','.join(str(v)+'u' for v in values)+'}'
def key(cpu,a):
    if cpu==0 and 0x027e0000<=a<0x027e4000:return OFFSETS[1]+a-0x027e0000
    if cpu==0 and 0x01ff8000<=a<0x02000000:return OFFSETS[2]+a-0x01ff8000
    kind,off=physical_wram(cpu,a,3)
    return OFFSETS[{'main':0,'shared':3,'arm7-private':4}[kind]]+off
def instruction_count(trace):return sum(e['kind']=='instruction' for e in trace)
def memory_count(trace):return sum(e['kind'] in ('read','write','opaque_stack_write','opaque_stack_restore','io_read','io_write') for e in trace)
def path_hash(trace):
    h=0
    for e in trace:
        if e['kind']=='instruction':h=((h^e['pc'])*16777619)&0xffffffff
    return h
def apply(trace,bytes_,state):
    for e in trace:
        if e['kind'] not in ('write','opaque_stack_write'):continue
        a=key(1,e['address']);n=e['width']
        if e['kind']=='write':bytes_[a:a+n]=e['value'].to_bytes(n,'little');state[a:a+n]=b'\1'*n
        else:state[a:a+n]=b'\2'*n
def frames(trace):
    pending=[]
    for e in trace:
        if e['kind']!='boundary':continue
        b=e['event']
        if b['kind']==1:pending.append([1,b['registers'][14],b['flags']&31,b['registers'][13]])
        elif b['kind']==2:
            if not pending or pending[-1][1]!=b['target']:raise ValueError('independent return order differs')
            pending.pop()
    return pending
def expected(state,trace,pending):
    f='{'+','.join(vector(v) for v in pending)+'}' if pending else '{{0}}'
    known=sum(1<<r for r in state['known_registers'])
    return '{'+','.join([vector(state['registers']),str(known)+'u',str(state['flags'])+'u',str(len(pending))+'u',f,
        str(instruction_count(trace))+'u',str(memory_count(trace))+'u',str(path_hash(trace))+'u'])+'}'
def event_trace(groups):
    now=0;result=[]
    for cpu,trace in groups:
        for e in trace:
            if e['kind']=='instruction':pc=e['pc'];now+=1
            elif e['kind'] in ('io_read','io_write'):
                result.append([5 if e['kind']=='io_read' else 6,cpu,pc,e['address'],e['value'],now-1])
            elif e['kind']=='boundary':
                b=e['event'];kind=b['kind']
                if kind in (1,2,4):result.append([{1:0,2:1,4:2}[kind],cpu,pc,b['target'],
                    b['registers'][14] if kind==1 else b['depth']+1 if kind==2 else 0,now-1])
    return result

def prepare(args):
    root=args.saved_root;out=args.out;banks=args.banks
    names={'peer':'arm7-sync-entry-20261102-04/sync-entry-private.json',
        'order':'native-sync-order-20261102-02/sync-order-private.json',
        'provenance':'arm7-entry-provenance-20261102-03/entry-provenance-private.json',
        'prefix':'arm7-entry-prefix-20261102-01/loader-path-private.json',
        'arm7_meta':'ipc-arm7-analysis-20261102-01/startup-ipc-private.json',
        'arm7':'ipc-arm7-analysis-20261102-01/main-arm7-private.bin',
        'arm9':'ipc-arm9-native-20261102-02/main-image-private.bin',
        'accepted':'ipc-arm9-native-20261102-02/loader-reference-private.json',
        'wait':'startup-sync-analysis-20261102-03/sync-counterfactual-private.json'}
    paths={k:root/v for k,v in names.items()};private_paths(args.private_root,list(paths.values())+[out,banks])
    if out.exists():raise ValueError('fresh private experiment required')
    load=lambda k:json.loads(paths[k].read_text());peer=load('peer');order=load('order');prov=load('provenance');prefix=load('prefix');meta=load('arm7_meta')
    plan=json.loads((banks/'native-sync-plan-private.json').read_text());arm7=paths['arm7'].read_bytes();arm9=paths['arm9'].read_bytes()
    if plan['inputs']['peer']!=digest(paths['peer']) or plan['inputs']['order']!=digest(paths['order']):raise ValueError('bank expectations differ')
    mapping,_=copied_word_sources(prov['second_audit'],arm7,meta['image_base']);out.mkdir(parents=True)
    specs=[];maps=[]
    for i,n in enumerate(SIZES):specs.append('{%du,%du,NULL,NULL,NULL}'%(PHYSICAL[i],n))
    for cpu in (0,1):
        for mirror in range(4):
            a=0x02000000+mirror*0x400000;segments=[(a,0x400000)]
            if cpu==0 and a<=0x027e0000<a+0x400000:segments=[(a,0x027e0000-a),(0x027e4000,a+0x400000-0x027e4000)]
            for guest,n in segments:maps.append([cpu,guest,PHYSICAL[0]+(guest&0x3fffff),n,7])
    maps.extend([[0,0x027e0000,PHYSICAL[1],SIZES[1],7],[0,0x01ff8000,PHYSICAL[2],SIZES[2],7]])
    windows=set()
    for report in peer['reports']:
        for e in report['audit']+prefix['audit']+prov['audit']:
            a=e.get('address',e.get('pc',0))
            if 0x03000000<=a<0x04000000:windows.add(a&~0x7fff)
    for a in sorted(windows):maps.append([1,a,0x10000000+key(1,a),0x8000,7])
    source=['#include "ivalice_native_sync_case.h"']
    source+=['const IvnRegion ivn_sync_region_specs[]={'+','.join(specs)+'};','const unsigned ivn_sync_region_count=5;',
             'const IvnMap ivn_sync_maps[]={'+','.join(vector(m) for m in maps)+'};',
             'const unsigned ivn_sync_map_count=%du;'%len(maps)]
    words={int(c):dict(v) for c,v in plan['words'].items()};extra={0:{},1:{}}
    for cpu in (0,1):
        for pc,w in list(words[cpu].items()):
            if metadata(w)['kind']!='call':continue
            ret=pc+4
            if ret in words[cpu]:continue
            if cpu==0:raw=arm9[ret-0x02000000:ret-0x02000000+4]
            elif meta['image_base']<=ret<meta['image_base']+len(arm7):raw=arm7[ret-meta['image_base']:ret-meta['image_base']+4]
            else:
                if any(ret+j not in mapping for j in range(4)):raise ValueError('pending continuation lacks provenance')
                raw=bytes(arm7[mapping[ret+j]['source']-meta['image_base']] for j in range(4))
            if len(raw)!=4:raise ValueError('continuation outside image')
            extra[cpu][ret]=int.from_bytes(raw,'little')
    target=[]
    for cpu in (0,1):
        records=[]
        for pc,w in sorted(words[cpu].items()):
            group=next(b for b in plan['banks'] if b['cpu']==cpu and ((b['name']=='arm9_wait') if cpu==0 else
                (b['name']=='arm7_main' if meta['image_base']<=pc<meta['image_base']+len(arm7) else b['name'].endswith(format(pc&~0x7fff,'08x')))))
            fn=group['name']+'_instruction_'+format(pc,'08x');source.append('extern void '+fn+'(void);');m=metadata(w)
            records.append('{%du,%du,%du,%du,%du,IVNA_%s,%du,%s}'%(pc,w,m['reads'],m['writes'],m['flags_required'],KINDS[m['kind']],m['register_list'],fn))
            target.append([cpu,pc,0,31])
        for pc,w in sorted(extra[cpu].items()):records.append('{%du,%du,0,0,0,IVNA_DATA,0,NULL}'%(pc,w));target.append([cpu,pc,0,31])
        source.append('static const IvnArmSite cpu%d_sites[]={%s};'%(cpu,','.join(records)))
        source.append('static const IvnArmEdge cpu%d_edges[]={%s};'%(cpu,','.join(vector(e) for e in plan['edges'][str(cpu)])))
    source.append('const IvnTarget ivn_sync_targets[]={'+','.join(vector(t) for t in target)+'};')
    source.append('const unsigned ivn_sync_target_count=%du;'%len(target))
    for b in plan['banks']:source.append('unsigned '+b['name']+'_static_cpu(void);')
    for cpu in (0,1):
        check=' || '.join(b['name']+'_static_cpu()!=%du'%cpu for b in plan['banks'] if b['cpu']==cpu)
        source.append('static unsigned cpu%d_identity(void){return (%s)?2u:%du;}'%(cpu,check,cpu))
    source.append('void ivn_sync_banks(IvnArmBridge* b){'+''.join('b->bank[%d]=(IvnArmBank){%d,cpu%d_identity,cpu%d_sites,sizeof(cpu%d_sites)/sizeof(cpu%d_sites[0]),cpu%d_edges,sizeof(cpu%d_edges)/sizeof(cpu%d_edges[0])};'%(c,c,c,c,c,c,c,c,c) for c in (0,1))+'}')
    cases=[]
    for ci,accepted in enumerate(load('accepted')['cases']):
        r=peer['reports'][ci];trace=r['audit'];handoff=next(e['event']['target'] for e in trace if e['kind']=='boundary' and e['event']['kind']==4)
        split=next(i for i,e in enumerate(trace) if e['kind']=='instruction' and e['pc']==handoff)
        pre=trace[:split];buf=bytearray([0xa5])*TOTAL;state=bytearray(TOTAL)
        def put(cpu,a,data):
            off=key(cpu,a);buf[off:off+len(data)]=data;state[off:off+len(data)]=b'\1'*len(data)
        put(0,0x02000000,arm9);put(1,meta['image_base'],arm7)
        arm9_written={}
        for a,v in accepted['write_bytes']:put(0,a,bytes([v]));arm9_written[key(0,a)]=v
        for a,v in list(prefix['fault']['writes'])+list(prov['post_summary_fault']['writes']):
            if key(1,a) in arm9_written and arm9_written[key(1,a)]!=v:raise ValueError('joint entry write conflict')
            put(1,a,bytes([v]))
        for c in (prov['copy'],prov['additional_copy']):
            for a in range(c['physical_destination'],c['physical_destination']+c['size']):state[key(1,a)]=2
        files=[]
        for phase,events in [('seed',[]),('handoff',pre),('final',trace[split:])]:
            apply(events,buf,state)
            for kind,data in [('bytes',buf),('state',state)]:
                p=out/('case%d-%s-%s.bin'%(ci,phase,kind));p.write_bytes(data);files.append(json.dumps(p.as_posix()))
        initial=entry_registers(prov['additional_copy']);regs=[initial[i] or 0 for i in range(16)];regs[15]=prov['additional_copy']['exit']
        mask=sum(1<<i for i in range(16) if initial[i] is not None)
        entry='{.id=1,.r='+vector(regs)+',.known=%du,.cpsr=%du,.flags_known=%du,.banks={{%du,0,1,0,0,%du,%du},{0,0,0,0,0,0,4},{0,0,0,0,0,0,4}},.frame_limit=8,.step_limit=300000,.memory_limit=100000,.delay_limit=1}'%(mask,prov['additional_copy']['flags'],ALL,regs[13],regs[13]-4096,regs[13])
        hs=deepcopy(prov['second_summary_fault']);hs['registers'][15]=handoff;hs['known_registers']=sorted(set(hs['known_registers'])|{15})
        hcpu=expected(hs,pre,frames(pre));pcpu=expected(r['state'],trace,frames(trace))
        host=[];ipcs=[];evnames=[];evcounts=[]
        for oi in (0,1):
            o=next(v for v in order['reports'] if v['case']==ci and v['order']==('baseline-before-peer' if oi==0 else 'peer-before-baseline'))
            host.append(expected(o['state'],o['audit'],[[0,t,31,0] for t in accepted['pending_returns']]))
            # Frame SPs are supplied by the actual producer, not guessed from
            # the retained numeric return-only record. Driver compares continuity.
            ipcs.append(c_state(o['ipc_final']))
            if not oi:
                at=next(j for j,e in enumerate(o['audit']) if j and e['kind']=='instruction')
                groups=[(0,o['audit'][:at]),(1,trace),(0,o['audit'][at:])]
            else:groups=[(1,trace),(0,o['audit'])]
            events=event_trace(groups);name='events_%d_%d'%(ci,oi)
            source.append('static const IvnEvent '+name+'[]={'+','.join(vector(e) for e in events)+'};')
            evnames.append(name);evcounts.append(len(events))
        cases.append('{'+','.join([entry,str(handoff)+'u',str(r['state']['pc'])+'u',str(sync_exit(load('wait')['regions'][0]['rows']))+'u']+files+
            [hcpu,pcpu,'{'+','.join(host)+'}','{'+','.join(ipcs)+'}','{'+','.join(evnames)+'}',vector(evcounts)])+'}')
    source+=['const IvnSyncCase ivn_sync_cases[]={'+','.join(cases)+'};','const unsigned ivn_sync_case_count=%du;'%len(cases)]
    (out/'native_sync_cases.c').write_text('\n'.join(source)+'\n')
    repo=Path(__file__).resolve().parents[1];harness=(repo/'tests/arm9_init_harness.c').read_text();abi=(paths['arm9'].parent/'abi_globals.inc').read_text()
    symbols=set(re.findall(r'^(?:void|bool|int|uint32_t|uint16_t|uint8_t)\s+(\w+)\(',harness,re.M))
    symbols.update(re.findall(r'(\w+)\s*(?:\[[^]]*\])?\s*=\s*\{0\};',abi));symbols.add('g_dispatch_native_arm9_init');symbols.add('g_dispatch_native_arm9_init_len')
    (out/'bootstrap_namespace.h').write_text('\n'.join('#define '+s+' bootstrap_'+s for s in sorted(symbols) if s!='main')+'\n#define main ivalice_bootstrap_main\n')
    tracked=[repo/'tools'/n for n in ('prepare_native_sync_cases.py','native_arm_admission.py')]+[repo/'runtime'/n for n in ('ivalice_native_context.c','ivalice_native_context.h','ivalice_native_arm_bridge.c','ivalice_native_arm_bridge.h','ivalice_native_sync_case.h','ivalice_native_handoff.h')]+[repo/'tests'/n for n in ('native_sync_harness.c','arm9_init_harness.c')]
    manifest={'schema':1,'bootstrap':str(paths['arm9'].parent),'banks':str(banks),'bank_specs':plan['banks'],
        'inputs':{k:digest(p) for k,p in paths.items()},'public_sources':{str(p.relative_to(repo)):digest(p) for p in tracked},
        'bank_files':{p.name:digest(p) for p in banks.iterdir() if p.is_file()},
        'files':{p.name:digest(p) for p in out.iterdir() if p.is_file()},'native_execution':False,
        'supplied_wram_mode':3,'pending_continuation_words':extra}
    (out/'native-sync-experiment-private.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print(json.dumps({'prepared':True,'cases':len(cases),'orders_per_case':2,'native_execution':False},indent=2))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','saved-root','out','banks'):p.add_argument('--'+n,type=Path,required=True)
    prepare(p.parse_args())
