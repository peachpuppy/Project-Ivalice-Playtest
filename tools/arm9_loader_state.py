"""Private loader-state investigation. No native execution or interpreter linkage.

All detailed addresses/values/output bytes are private. Cache evaluation here is
an explicit single-thread coherent-memory contract, not a DS cache simulation.
"""
import argparse
from collections import Counter
import csv
import itertools
import json
from pathlib import Path
import struct
from arm9_init_reference import evaluate,condition
from arm9_memory_probe import BASE,SIZE,private_paths
from probe_arm9_translation import digest,ROM_SHA256
from arm9_symbol_names import naming_record
from arm9_pair_reference import operand,MASK,branch_target
from arm9_certificate_inputs import validate_arm_rows

TCM_RANGES=[(0x01ff8000,0x8000),(0x027e0000,0x4000)]
CACHE_OPERATIONS={(7,10,4),(7,5,1),(7,14,1)}


def cp15_selector(word,writing):
    """Credit only supported CP15/opcode1=0 MCR/MRC encodings."""
    expected=0x0e000f10 if writing else 0x0e100f10
    if word&0x0ff00f10!=expected:raise ValueError('unsupported CP15 encoding')
    selector=((word>>16)&15,word&15,(word>>5)&7)
    writes={(1,0,0),(2,0,0),(2,0,1),(3,0,0),(9,1,0),(9,1,1),
            (7,5,0),(7,6,0),(7,7,0),*CACHE_OPERATIONS}
    writes|={(5,0,n) for n in range(4)}|{(6,n,0) for n in range(8)}
    if selector not in (writes if writing else {(1,0,0)}):raise ValueError('unsupported CP15 register selector')
    return (15,0,*selector)


def constant_states(image,indexed,visited,start,stop,proof_audit=None,call_sp_preserved=None):
    """Conservative CFG constant propagation; disagreement becomes unknown.

    Calls clobber GPRs, including SP unless source-proved unchanged. Hardware
    loads stay unknown. No general ABI or linear
    last-definition assumption across branches is used for store addresses.
    """
    allowed=set(visited)|{stop};states={start:(None,)*17};pending=[start];dependencies=set()
    def merge(a,b):return tuple(x if x==y else None for x,y in zip(a,b))
    def publish(pc,state):
        if pc not in allowed:raise ValueError('prefix control flow leaves certificate graph')
        joined=merge(states[pc],state) if pc in states else state
        if states.get(pc)!=joined:states[pc]=joined;pending.append(pc)
    while pending:
        pc=pending.pop()
        if pc==stop:continue
        state=states[pc];out=list(state);r=indexed[pc];w=r['raw'];op=r['op'].lower();cond=w>>28
        get=lambda n:pc+8 if n==15 else state[n]
        take=condition(cond,state[16]) if state[16] is not None else (True if cond==14 else None)
        if take is False:publish(pc+4,state);continue
        if op=='b':
            publish(branch_target(w,pc),state)
            if take is None:publish(pc+4,state)
            continue
        if op=='bl':
            out[:13]=[None]*13;out[14]=None;out[16]=None
            if not (call_sp_preserved or {}).get(pc,False):out[13]=None
        elif op in ('ldr','ldrh'):
            rn=(w>>16)&15;rd=(w>>12)&15;base=get(rn);address=None
            immediate=not bool(w&(1<<25)) if op=='ldr' else bool(w&(1<<22))
            off=w&4095 if op=='ldr' else ((w>>4)&0xf0)|(w&15)
            if base is not None and immediate:address=(base+((off if w&(1<<23) else -off) if w&(1<<24) else 0))&MASK
            width=4 if op=='ldr' else 2
            if address is not None and BASE<=address<=BASE+len(image)-width:
                dependencies.add((address,width));out[rd]=int.from_bytes(image[address-BASE:address-BASE+width],'little')
            else:out[rd]=None
            if w&(1<<21) or not w&(1<<24):out[rn]=(base+(off if w&(1<<23) else -off))&MASK if base is not None and immediate else None
        elif op=='msr':
            # Control writes can switch SP/LR banks; flag writes invalidate
            # tracked NZCV rather than preserving a stale condition/carry.
            fields=(w>>16)&15
            if fields&1:out[13]=out[14]=None
            if fields&8:out[16]=None
        elif op in ('mov','mvn','add','sub','and','orr','bic','cmp','tst'):
            opcode=(w>>21)&15;rd=(w>>12)&15;a=0 if op in ('mov','mvn') else get((w>>16)&15)
            temp=[v if v is not None else 0 for v in state[:16]];temp[15]=pc+8
            b=None
            carry_dependent=not w&(1<<25) and not w&(1<<4) and (w>>5)&3==3 and (w>>7)&31==0
            if carry_dependent and state[16] is None:
                if proof_audit is not None:proof_audit.append({'pc':pc,'dependency':'unknown carry in RRX'})
            elif w&(1<<25) or (get(w&15) is not None and (not w&(1<<4) or get((w>>8)&15) is not None)):
                # The zero placeholder is used only for carry-independent forms.
                b=operand(w,temp,state[16] if state[16] is not None else 0)
            operations={'mov':lambda:b,'mvn':lambda:~b,'add':lambda:a+b,'sub':lambda:a-b,
                        'and':lambda:a&b,'orr':lambda:a|b,'bic':lambda:a&~b,'cmp':lambda:a-b,'tst':lambda:a&b}
            value=operations[op]()&MASK if a is not None and b is not None else None
            if op not in ('cmp','tst'):out[rd]=value
            if op=='cmp' and value is not None:
                out[16]=(value&0x80000000)|(0x40000000 if value==0 else 0)|(0x20000000 if a>=b else 0)|(0x10000000 if (a^b)&(a^value)&0x80000000 else 0)
            elif w&(1<<20):out[16]=None
        elif op=='mcr':cp15_selector(w,True)
        elif op!='str':raise ValueError('unsupported prefix constant propagation')
        result=tuple(out)
        publish(pc+4,merge(state,result) if take is None else result)
    return states,dependencies


def helper_sp_preserved(indexed,child):
    """Whole closed CFG with no SP/bank write; never an ABI presumption.

    Unsupported transfers, nested calls and ambiguous operations give no credit.
    Termination and memory effects remain separate numerical certificate checks.
    """
    visited=set(child['visited']);returned=False
    if child['start'] not in visited:return False
    for pc in visited:
        w=indexed[pc]['raw'];op=indexed[pc]['op'].lower()
        if w>>28==15:return False
        if op=='bx':
            if w&0x0fffffff!=0x012fff1e:return False
            returned=True
            if w>>28!=14 and pc+4 not in visited:return False
            continue
        if op=='b':
            if w&0x0f000000!=0x0a000000 or branch_target(w,pc) not in visited:return False
            if w>>28!=14 and pc+4 not in visited:return False
            continue
        if pc+4 not in visited:return False
        if op in ('mov','mvn','add','sub','and','orr','bic','cmp','tst'):
            opcode={'and':0,'sub':2,'add':4,'tst':8,'cmp':10,'orr':12,'mov':13,'bic':14,'mvn':15}[op]
            if w&0x0c000000 or (w>>21)&15!=opcode or (not w&(1<<25) and w&0x90==0x90) or (op not in ('cmp','tst') and (w>>12)&15 in (13,15)):return False
        elif op in ('ldr','ldrh','str','strh'):
            if (op in ('ldr','str') and (w&0x0c400000!=0x04000000 or bool(w&(1<<20))!=(op=='ldr'))) or (op in ('ldrh','strh') and (w&0x0e0000f0!=0x000000b0 or bool(w&(1<<20))!=(op=='ldrh'))):return False
            if op.startswith('ldr') and (w>>12)&15 in (13,15):return False
            if (w&(1<<21) or not w&(1<<24)) and (w>>16)&15==13:return False
        elif op in ('mrc','mcr'):
            cp15_selector(w,op=='mcr')
            if op=='mrc' and (w>>12)&15 in (13,15):return False
        elif op in ('stm','ldm'):
            if w&0x0e000000!=0x08000000 or bool(w&(1<<20))!=(op=='ldm') or w&(1<<22) or not w&0xffff:return False
            if w&(1<<21) and (w>>16)&15==13:return False
            if op=='ldm' and w&0xa000:return False # SP/PC loads or implicit return need a different proof.
        else:return False
    return returned

def call_sp_evidence(indexed,route):
    children={c['start']:c for c in route['children']};result={};records=[]
    for c in route['entry']['calls']:
        pc=c['site'];target=c['target']
        if pc not in indexed or indexed[pc]['raw']&0x0f000000!=0x0b000000 or branch_target(indexed[pc]['raw'],pc)!=target:
            raise ValueError('prefix call metadata differs from instruction')
        proved=target in children and helper_sp_preserved(indexed,children[target])
        result[pc]=proved;records.append({'site':pc,'target':target,'sp_preserved':proved,
            'proof':'closed helper CFG without SP/bank writes' if proved else 'SP unknown after call'})
    return result,records

def prior_state_certificate(image,indexed,route,entry,critical):
    """Conservative constant addresses and masked CP15 bits, not device execution."""
    root=sorted(pc for pc in route['entry']['visited'] if pc<entry)
    used=set(root)|{p for c in route['children'] for p in c['visited']}
    validate_arm_rows(image,indexed,used)
    sp_effects,sp_records=call_sp_evidence(indexed,route)
    flow,loaded=constant_states(image,indexed,root,route['entry']['start'],entry,call_sp_preserved=sp_effects)
    dependencies={a for a,n in loaded}
    def propagated(register,before):
        return before+8 if register==15 else flow.get(before,(None,)*17)[register]
    writes=[]
    for pc in root:
        r=indexed[pc];w=r['raw']
        if r['op'].lower()=='str':
            if w&(1<<21) or not w&(1<<24):raise ValueError('earlier store writeback needs explicit proof')
            base=propagated((w>>16)&15,pc)
            if base is None or w&(1<<25):raise ValueError('unresolved earlier store address')
            off=w&4095;address=base+(off if w&(1<<23) else -off) if w&(1<<24) else base
            writes.append([address,1 if w&(1<<22) else 4])
        elif r['op'].lower()=='stm':raise ValueError('earlier block store needs analysis')
    calls=sorted(route['entry']['calls'],key=lambda c:c['site']);helper_flag_cases=[]
    for call in calls[1:4]:
        child=next(c for c in route['children'] if c['start']==call['target'])
        inputs={r:v for r in range(15) if (v:=propagated(r,call['site'])) is not None}
        incoming=flow.get(call['site'],(None,)*17)[16]
        flags=[incoming] if incoming is not None else [(n<<28)|0xdf for n in range(16)]
        ranges=set()
        for psr in flags:
            analysis=evaluate([indexed[p] for p in child['visited']],[],child['start'],call['site']+4,0,image,BASE,
                              initial_regs=inputs,initial_sp=propagated(13,call['site']),initial_psr=(psr&0xf0000000)|0xdf,
                              root_return=True,allowed_writes=[(0,0x100000000)])
            if analysis['reads']:raise ValueError('device read in earlier clear-helper address proof')
            ranges.update(tuple(r) for r in analysis['write_ranges'])
        writes+=[list(r) for r in sorted(ranges)];helper_flag_cases.append(len(flags))
    # CP15 initializer is straight-line. MRC values remain unknown; require the
    # address-map bits to be established by subsequent mask/set operations.
    first=next(c for c in route['children'] if c['start']==calls[0]['target'])
    registers=[(0,0)]*16;cp_writes=[]
    for pc in sorted(first['visited']):
        w=indexed[pc]['raw'];op=indexed[pc]['op'].lower();rd=(w>>12)&15
        if w>>28!=14:raise ValueError('conditional CP15 setup requires path proof')
        if op=='mrc':cp15_selector(w,False);registers[rd]=(0,0)
        elif op=='mcr':cp_writes.append({'key':list(cp15_selector(w,True)),'mask':registers[rd][0],'value':registers[rd][1]})
        elif op=='ldr':
            if (w>>16)&15!=15 or w&(1<<25):raise ValueError('nonliteral CP15 setup input')
            address=pc+8+((w&4095) if w&(1<<23) else -(w&4095));dependencies.add(address)
            registers[rd]=(MASK,struct.unpack_from('<I',image,address-BASE)[0])
        elif op in ('mov','orr','bic'):
            if w&(1<<25):right=(MASK,operand(w,[0]*16,0))
            else:
                if w&0xff0:raise ValueError('shifted CP15 setup expression')
                right=registers[w&15]
            if op=='mov':registers[rd]=right;continue
            if right[0]!=MASK:raise ValueError('unknown CP15 mask operand')
            m,v=registers[(w>>16)&15];b=right[1]
            registers[rd]=((m|b)&MASK,(v|b)&MASK) if op=='orr' else ((m|b)&MASK,v&~b&MASK)
        elif op!='bx':raise ValueError('unsupported CP15 setup shape')
    final={tuple(r['key'][2:]):r for r in cp_writes}
    control=final[(1,0,0)];required=(1<<16)|(1<<18)
    if control['mask']&required!=required or control['value']&required!=required:raise ValueError('TCM enables not proved')
    dtcm=final[(9,1,0)];itcm=final[(9,1,1)]
    if dtcm['mask']!=MASK or itcm['mask']!=MASK:raise ValueError('TCM windows not constant')
    dtcm_base=dtcm['value']&0xfffff000;dtcm_size=512<<((dtcm['value']>>1)&31);itcm_size=512<<((itcm['value']>>1)&31)
    if dtcm_base!=TCM_RANGES[1][0] or dtcm_size!=TCM_RANGES[1][1] or itcm_size!=0x02000000:raise ValueError('TCM mapping differs from admitted policy')
    critical=critical+[[a,4] for a in dependencies]
    classes=Counter()
    for a,n in writes:
        if a<0x02000000:classes['ITCM_alias']+=1
        elif dtcm_base<=a<a+n<=dtcm_base+dtcm_size:classes['DTCM']+=1
        elif BASE<=a<a+n<=0x03000000:raise ValueError('earlier main RAM alias requires explicit overlap analysis')
        elif 0x04000000<=a<a+n<=0x08000000:classes['hardware_space']+=1
        else:raise ValueError('earlier store in unresolved address class')
    if any(a<b+n and b<a+w for a,w in writes for b,n in critical):raise ValueError('earlier write overlaps loader inputs')
    return {'direct_store_ranges':writes,'constant_input_cells':sorted(dependencies),'cp15_writes':cp_writes,'helper_flag_cases':helper_flag_cases,
            'call_sp_evidence':sp_records,
            'dtcm_base':dtcm_base,'dtcm_size':dtcm_size,'itcm_virtual_size':itcm_size,'itcm_physical_size':32768,
            'earlier_store_classes':dict(classes),'inherited_precondition':'TCM load-mode bits clear; quiescent devices; no BIOS/firmware state reconstructed',
            'critical_input_overlap':False,'scope':'CPU store addresses and CP15 mask evidence only; no device side-effect/boot execution claim'}


def coherent_cache_contract(word,value):
    key=((word>>16)&15,word&15,(word>>5)&7)
    if word&0x0f100f10!=0x0e000f10 or ((word>>21)&7)!=0 or key not in CACHE_OPERATIONS:
        raise ValueError('unsupported processor operation')
    # All stores are synchronous into one private CPU-visible backing. TCM is
    # uncached. Drain orders those stores; line operations publish/invalidate
    # visibility metadata in the native contract, never emulate a device.


def infer_table(image,base,helper_rows,result):
    pointers=[]
    for r in helper_rows:
        w=r['raw']
        if w&0x0e5f0000==0x041f0000 and w&(1<<24):
            offset=w&4095;literal=r['pc']+8+(offset if w&(1<<23) else -offset)
            if base<=literal<=base+len(image)-4:pointers.append(struct.unpack_from('<I',image,literal-base)[0])
    expected=dict(result['write_bytes']);matches=[]
    # Module-parameter indirection is permitted: candidate pointers must be
    # actual early loads, then the whole table/effect must match uniquely.
    pointers=sorted(set(pointers+[r['value'] for r in result['reads'][:20]
                                 if base<=r['value']<=base+len(image)]))
    for begin,end,source in itertools.permutations(pointers,3):
        if not base<=begin<end<=base+len(image) or (end-begin)%12 or end-begin>120:continue
        entries=[];actual={};cursor=source;valid=True
        for pos in range(begin,end,12):
            destination,copy_size,zero_size=struct.unpack_from('<3I',image,pos-base)
            total=copy_size+zero_size
            if destination%4 or total%4 or copy_size%4 or total>0x8000 or not any(a<=destination and destination+total<=a+n for a,n in TCM_RANGES):valid=False;break
            if not base<=cursor<=cursor+copy_size<=base+len(image):valid=False;break
            data=image[cursor-base:cursor-base+copy_size]+bytes(zero_size)
            for i,b in enumerate(data):
                if destination+i in actual:valid=False;break
                actual[destination+i]=b
            entries.append({'table_address':pos,'destination':destination,'source':cursor,'copy_size':copy_size,'zero_size':zero_size})
            cursor+=copy_size
        if valid and actual==expected:
            matches.append({'table_begin':begin,'table_end':end,'source_begin':source,'source_end':cursor,'entries':entries})
    unique={json.dumps(m,sort_keys=True):m for m in matches}
    if len(unique)!=1:raise ValueError('no unique independently matching copy/zero table')
    return next(iter(unique.values()))


def investigate(image,rows,route,segment):
    indexed={r['pc']:r for r in rows};calls=sorted(route['entry']['calls'],key=lambda c:c['site'])
    if len(calls)!=9:raise ValueError('route changed; review required')
    children={c['start']:c for c in route['children']};guard=children[calls[4]['target']];helper=children[calls[5]['target']]
    prelude=None
    for length in range(1,9):
        start=calls[4]['site']-4*length
        if start<=calls[3]['site']:break
        try:
            result=evaluate([indexed[pc] for pc in range(start,calls[4]['site'],4)],[],start,calls[4]['site'],0,image,BASE,initial_sp=None)
            # A zero value must actually be defined, not an arbitrary input tag.
            if result['registers'][0]!=0:continue
            prelude={'entry':start,'rows':[indexed[pc] for pc in range(start,calls[4]['site'],4)],'result':result};break
        except ValueError:continue
    if prelude is None:raise ValueError('conditional helper input not established')
    guard_events=[]
    guard_result=evaluate([indexed[pc] for pc in guard['visited']],[],guard['start'],calls[4]['site']+4,0,image,BASE,
                          initial_regs={0:0},initial_sp=None,root_return=True,audit=guard_events.append)
    if guard_result['write_bytes'] or guard_result['counts']['instructions']>8:raise ValueError('earlier transformation is not an empty path')
    helper_rows=[indexed[pc] for pc in helper['visited']];events=[]
    helper_result=evaluate(helper_rows,[],helper['start'],calls[5]['site']+4,0,image,BASE,initial_sp=None,root_return=True,
                           allowed_writes=TCM_RANGES,cp15_contract=coherent_cache_contract,audit=events.append)
    table=infer_table(image,BASE,helper_rows,helper_result)
    root_rows=[indexed[pc] for pc in range(prelude['entry'],segment['stop'],4)]
    guard_rows=[indexed[pc] for pc in sorted({e['pc'] for e in guard_events if e['kind']=='instruction'})]
    admitted=root_rows+guard_rows+helper_rows
    if len({r['pc'] for r in admitted})!=len(admitted):raise ValueError('overlapping ownership')
    critical=[[r['pc'],4] for r in admitted]+[[r['address'],r['width']] for r in helper_result['reads']+prelude['result']['reads']+guard_result['reads']+segment['reference']['reads']]
    certificate=prior_state_certificate(image,indexed,route,prelude['entry'],critical)
    # The table stage writes only TCM, so the main-image code/literals are
    # unchanged by this stage; the earlier guarded path writes nothing.
    all_events=[]
    connected=evaluate(root_rows,guard_rows+helper_rows,prelude['entry'],segment['stop'],[guard['start'],helper['start']],image,BASE,
                       audit=all_events.append,allowed_writes=TCM_RANGES+segment['reference']['write_ranges'],cp15_contract=coherent_cache_contract)
    if any(e['kind']=='write' and BASE<=e['address']<BASE+SIZE for e in all_events
           if e['pc'] not in {r['pc'] for r in segment['rows']}):raise ValueError('unexpected main image mutation before clearing')
    names=[]
    for body,name,confidence in [(root_rows,'arm9_copy_zero_then_clear','observed_behavior'),
                                 (guard_rows,'arm9_optional_transform_guard','candidate'),
                                 (helper_rows,'arm9_table_copy_zero','observed_behavior')]:
        start=min(r['pc'] for r in body);end=max(r['pc'] for r in body)+4
        words=[indexed[pc]['raw'] for pc in range(start,end,4)]
        names.append(naming_record(start,words,name,confidence,['independent raw control flow','table byte oracle' if name.endswith('copy_zero') else 'connected checkpoint']))
    return {'prelude':prelude,'guard':{'rows':guard_rows,'result':guard_result},'helper':{'rows':helper_rows,'result':helper_result},
            'table':table,'root_rows':root_rows,'rows':admitted,'entry':prelude['entry'],'stop':segment['stop'],
            'call_targets':[guard['start'],helper['start']],'connected':connected,
            'memory_service_audit':[e for e in all_events if e['kind']!='instruction'],
            'observed_instruction_addresses':sorted({e['pc'] for e in all_events if e['kind']=='instruction'}),'names':names,
            'prior_initialization_proof':certificate}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','rom','decoded','route','segment','out'):parser.add_argument('--'+name,type=Path,required=True)
    args=parser.parse_args();private_paths(args.private_root,[args.rom,args.decoded,args.route,args.segment,args.out])
    if args.out.exists():raise RuntimeError('Fresh private output required')
    if args.rom.stat().st_size!=134217728 or digest(args.rom)!=ROM_SHA256:raise RuntimeError('ROM identity mismatch')
    with args.rom.open('rb') as stream:
        header=stream.read(64)
        if struct.unpack_from('<4I',header,0x20)!=(0x4000,0x02000800,BASE,SIZE):raise RuntimeError('Main layout mismatch')
        stream.seek(0x4000);image=stream.read(SIZE)
    with args.decoded.open() as stream:rows=[{k:v if k=='op' else int(v) for k,v in r.items()} for r in csv.DictReader(stream,delimiter='\t')]
    if len(rows)*4!=SIZE or any(r['pc']!=BASE+4*i or r['raw']!=struct.unpack_from('<I',image,4*i)[0] for i,r in enumerate(rows)):
        raise RuntimeError('Saved decode provenance mismatch')
    result=investigate(image,rows,json.loads(args.route.read_text()),json.loads(args.segment.read_text())['candidates'][0])
    args.out.mkdir(parents=True)
    (args.out/'loader-state-private.json').write_text(json.dumps(result,indent=2)+'\n')
    (args.out/'symbol-names-private.json').write_text(json.dumps(result['names'],indent=2)+'\n')
    summary={'analysis_only':True,'guard_writes':len(result['guard']['result']['write_bytes']),
             'table_entries':len(result['table']['entries']),
             'table_copy_sizes':[e['copy_size'] for e in result['table']['entries']],
             'table_zero_sizes':[e['zero_size'] for e in result['table']['entries']],
             'connected_counts':result['connected']['counts'],'prior_cpu_write_overlap':result['prior_initialization_proof']['critical_input_overlap'],
             'TCM_mapping_bits_proved':True,
             'evidence_directory':str(args.out)}
    (args.out/'summary.json').write_text(json.dumps(summary,indent=2)+'\n');print(json.dumps(summary,indent=2))


if __name__=='__main__':main()
