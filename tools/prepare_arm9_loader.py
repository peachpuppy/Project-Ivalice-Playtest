"""Prepare bounded copy/zero loader contracts; default fixture is authored only."""
import argparse
from collections import Counter
import json
from pathlib import Path
import struct
from arm9_init_reference import evaluate
from arm9_pair_reference import branch_target
from arm9_loader_state import coherent_cache_contract,infer_table,TCM_RANGES
from arm9_symbol_names import naming_record,block_name
from prepare_authored_pair import vector
from probe_arm9_function import abi_globals


def mix(value,word):return ((value^word)*16777619)&0xffffffff


def initialized_region(image,base,address,size):
    """Seed only loaded bytes; bytes beyond the image remain undefined."""
    data=bytearray(size);mask=bytearray(size)
    begin=max(address,base);end=min(address+size,base+len(image))
    if begin>=end:return None,None
    data[begin-address:end-address]=image[begin-base:end-base]
    mask[begin-address:end-address]=bytes([1])*(end-begin)
    return bytes(data),bytes(mask)


def partition(rows,entry,stop,targets,extensions=None):
    indexed={r['pc']:r['raw'] for r in rows};leaders={entry,*targets};calls=[];edges=[];post=extensions is not None
    transfers=extensions.get('transfers',{}) if post else {}
    if post:leaders|={t for ts in transfers.values() for t in ts if t in indexed}
    if len(indexed)!=len(rows) or not 1<=len(rows)<=(512 if post else 256) or stop in indexed:raise ValueError('invalid ownership')
    for pc,w in indexed.items():
        if pc%4 or w>>28==15:raise ValueError('unsupported code mode')
        if w&0x0e000000==0x0a000000:
            target=branch_target(w,pc)
            if target in indexed:leaders.add(target)
            if pc+4 in indexed:leaders.add(pc+4)
            if w&(1<<24):
                if target not in targets:raise ValueError('unadmitted call target')
                calls.append((pc,target,pc+4))
        elif post and w&0x0ffffff0==0x012fff30:
            dynamic=extensions.get('indirect_calls',{}).get(pc,[])
            calls.extend((pc,t,pc+4) for t in dynamic)
            if pc+4 in indexed:leaders.add(pc+4)
        elif w&0x0ffffff0==0x012fff10:
            if w&15!=14 and (not post or pc not in transfers):raise ValueError('non-LR indirect return')
            if pc+4 in indexed:leaders.add(pc+4)
        elif post and w&0x0fff0fff==0x010f0000:
            if (w>>12)&15>=13:raise ValueError('unsupported status destination')
        elif post and w&0x0ff0fff0==0x0120f000:
            if (w>>16)&15!=1:raise ValueError('unsupported status mask')
        elif post and w&0x0e000000==0x08000000:
            rn=(w>>16)&15;regs=w&0xffff
            if (rn!=13 and not (extensions.get('ipc') and rn<13)) or not regs or regs&(1<<13) or w&(1<<22) or (regs&0x8000 and not w&(1<<20)) or (w&(1<<21) and regs&(1<<rn)):
                raise ValueError('unsupported checked stack block')
            if regs&0x8000 and pc+4 in indexed:leaders.add(pc+4)
        elif post and w&0x0e0000f0==0x000000b0:
            if (w>>12)&15>=13:raise ValueError('unsupported halfword register')
        elif w&0x0f100f10==0x0e000f10:coherent_cache_contract(w,0)
        elif w&0x0c000000==0x04000000:
            rn=(w>>16)&15;rd=(w>>12)&15
            if (w&(1<<25) and (not post or w&0x70)) or w&(1<<22) or (rd>=13 and not(post and rd==14 and w&(1<<20))) or (rn in (13,14) and not post):raise ValueError('unsupported memory form')
            if rn==15 and (not w&(1<<20) or not w&(1<<24) or w&(1<<21)):raise ValueError('mutable code-relative input')
        elif post and w&0x0fc000f0==0x00000090:
            if w&(1<<20) or any(r>=13 for r in ((w>>16)&15,(w>>12)&15,(w>>8)&15,w&15)):raise ValueError('unsupported multiply form')
        elif w&0x0c000000==0 and (w&(1<<25) or w&0x90!=0x90):
            op=(w>>21)&15;rd=(w>>12)&15
            flag_ops=(8,10) if post else (10,)
            if op not in ((0,1,2,3,4,8,10,12,13,14,15) if post else (2,4,10,13,14)) or (w&(1<<20) and op not in flag_ops) or (op in flag_ops and not w&(1<<20)):
                raise ValueError('unsupported data/flag operation')
            if op not in flag_ops and rd in (13,15) and not (post and (rd==13 and op in (2,4,13) or rd==15 and pc in transfers)):raise ValueError('unsupported PC/SP change')
            if not w&(1<<25) and w&(1<<4):raise ValueError('register-shift form unsupported')
            if post and rd==15 and pc+4 in indexed:leaders.add(pc+4)
        else:raise ValueError('unsupported instruction/service')
    # Discontiguous explicitly observed guard paths are separate exact seeds.
    leaders|={p for p in indexed if p-4 not in indexed}
    bodies={};owned=set()
    for start in sorted(leaders):
        if start not in indexed:raise ValueError('missing block entry')
        pc=start;body=[]
        while pc in indexed:
            if pc in owned:raise ValueError('overlapping block')
            w=indexed[pc];owned.add(pc);body.append(w)
            branch=w&0x0e000000==0x0a000000;ret=w&0x0ffffff0==0x012fff10 or (post and w&0x0e100000==0x08100000 and w&0x8000)
            indirect=post and w&0x0ffffff0==0x012fff30
            computed=post and pc in transfers
            if branch or ret or indirect or computed:
                if computed:edges.extend((pc,t) for t in transfers[pc])
                if branch and not w&(1<<24) and (branch_target(w,pc) in indexed or branch_target(w,pc)==stop):edges.append((pc,branch_target(w,pc)))
                if (w>>28!=14 or indirect or (branch and w&(1<<24))) and (pc+4 in indexed or pc+4==stop):edges.append((pc,pc+4))
                break
            pc+=4
            if pc in leaders or pc==stop:
                edges.append((pc-4,pc));break
        else:raise ValueError('unbounded fallthrough')
        bodies[start]=body
    if owned!=set(indexed):raise ValueError('unowned code')
    return bodies,sorted(set(edges)),calls


def authored():
    base=0x02010000;guard=base+0x80;helper=base+0x100;stop=base+44
    image=bytearray(0x500);rows=[]
    def emit(start,words):
        struct.pack_into('<{}I'.format(len(words)),image,start-base,*words)
        rows.extend({'pc':start+4*i,'raw':w} for i,w in enumerate(words))
    def branch(pc,target,condition=14,link=False):return (condition<<28)|0x0a000000|(int(link)<<24)|(((target-pc-8)//4)&0xffffff)
    # Root calls a guard then a nested-call helper, then clears ordinary RAM.
    root=[0xE3A00000,branch(base+4,guard,link=True),branch(base+8,helper,link=True),
          0xE59F002C,0xE59F102C,0xE3A02000,branch(base+24,base+32),
          0x34802004,0xE1500001,branch(base+36,base+28,3),0xE3A03007]
    emit(base,root);emit(guard,[0xE3500000,0x012FFF1E,branch(guard+8,guard+0x40)])
    # Authored nested call preserves LR in r9; no guest stack is used.
    words=[0xE1A0900E,0xE3A00000,branch(helper+8,guard,link=True),0xE1A0E009,
           0xE59F0098,0xE59F1098,0xE59F2098, # literals helper+0xb0..b8
           0xE1500001,0x212FFF1E,0xE4903004,0xE4904004,0xE4905004,0xE1A06003,
           0xE3540000,0x14927004,0x14837004,0x12444004,0,
           0xE3A07000,0xE3550000,0x14837004,0x12455004,0,0xE1A08006,
           0xEE078F9A,0xEE078F35,0xEE078F3E,0xE2888020,0xE1580003,0,0]
    words[17]=branch(helper+17*4,helper+13*4,1)
    words[22]=branch(helper+22*4,helper+19*4,1)
    words[29]=branch(helper+29*4,helper+24*4,3)
    words[30]=branch(helper+30*4,helper+7*4)
    emit(helper,words)
    struct.pack_into('<2I',image,64,0x02180000,0x02180100)
    table=base+0x300;source=base+0x400
    struct.pack_into('<3I',image,helper-base+0xb0,table,table+24,source)
    struct.pack_into('<6I',image,table-base,0x01ff8000,32,0,0x027e0000,4,28)
    image[source-base:source-base+36]=bytes((i*37+11)&255 for i in range(36))
    root_rows=[r for r in rows if base<=r['pc']<stop];guard_rows=[r for r in rows if guard<=r['pc']<guard+12];helper_rows=[r for r in rows if helper<=r['pc']<helper+len(words)*4]
    names=[naming_record(start,body,name,'observed_behavior',['authored fixture']) for start,body,name in
           [(base,root,'authored_copy_then_clear'),(guard,[r['raw'] for r in guard_rows],'authored_zero_guard'),(helper,words,'authored_table_copy_zero')]]
    return image,base,{'entry':base,'stop':stop,'rows':rows,'root_rows':root_rows,'call_targets':[guard,helper],
                      'helper':{'rows':helper_rows},'names':names,'clearing_ranges':[[0x02180000,256]]}


def prepare(folder,header,image,base,plan):
    folder.mkdir(parents=True,exist_ok=True)
    rows=plan['rows'];entry=plan['entry'];stop=plan['stop'];targets=plan['call_targets']
    post=plan.get('extensions')
    bodies,edges,calls=partition(rows,entry,stop,targets,post)
    # Determine helper's table semantics independently of translator output.
    helper=plan['helper']['rows'];helper_entry=min(r['pc'] for r in helper)
    # Authored helper also calls the guard; analyze the complete connected path.
    expectations=[];audits=[]
    for index,flags in enumerate((0xDF,0xF00000DF)):
        audit=[]
        options={}
        if post:
            from arm9_callback_analysis import main_ram_address
            options=dict(address_mapper=main_ram_address,tail_targets=post['tails'],computed_targets=post['computed'],
                masked_psr=True,allow_suspended=True,state_checkpoints=[post['publish_pc']],
                initial_regs={i:((0x13570000^((0,0xA5)[index]<<16))+i) for i in range(13)})
            if post.get('ipc'):
                from ipc_reference import IpcReference
                model=IpcReference(post['ipc']['seeds'][index])
                def io_read(a,w):
                    if a in (0x04000184,0x04000208,0x04000210,0x04000214):return model.access(0,a,w)
                    return None
                def io_write(a,w,v):
                    if a in (0x04000184,0x04000208,0x04000210,0x04000214):
                        if a==0x04000208 and v&1:raise ValueError('unsupported IRQ delivery')
                        model.access(0,a,w,v);return True
                    return False
                options.update(io_read=io_read,io_write=io_write,state_checkpoints=[post['publish_pc'],post['ipc']['previous_stop']])
        result=evaluate(plan['root_rows'],[r for r in rows if r not in plan['root_rows']],entry,stop,targets,image,base,
                        initial_psr=flags,audit=audit.append,allowed_writes=plan.get('allowed_write_ranges',TCM_RANGES+plan['clearing_ranges']),cp15_contract=coherent_cache_contract,**options)
        expectations.append(result);audits.append(audit)
        if post and post.get('ipc'):
            result['ipc_trace']=model.trace;result['ipc_final']=model.s
            if post['ipc'].get('prior_cases'):
                previous=post['ipc']['prior_cases'][index];shadow={};matched=False
                for e in audit:
                    if e['kind']=='write':shadow.update({e['address']+i:(e['value']>>(8*i))&255 for i in range(e['width'])})
                    if e['kind']=='boundary' and e['event']['kind']==6 and e['event']['target']==post['ipc']['previous_stop']:
                        ev=e['event']
                        if ev['registers']!=previous['registers'] or ev['flags']!=previous['flags'] or shadow!=dict(previous['write_bytes']) or ev['depth']!=len(previous['pending_returns']) or ev['pending_returns']!=previous['pending_returns']:raise ValueError('accepted checkpoint continuity mismatch')
                        matched=True;break
                if not matched:raise ValueError('accepted checkpoint absent')
    result=expectations[0];ranges=result['write_ranges']
    clear_entry=plan.get('clearing_entry',plan['root_rows'][3]['pc'])
    phase_writes={}
    for event in audits[0]:
        if event['kind']=='write':
            for i in range(event['width']):phase_writes[event['address']+i]=(event['value']>>(8*i))&255
        if event['kind']=='boundary' and event['event']['kind']==2 and event['event']['target']==clear_entry:break
    subset={'write_bytes':[[a,v] for a,v in (phase_writes.items() if post else result['write_bytes']) if any(b<=a<b+n for b,n in TCM_RANGES)],
            'reads':result['reads']}
    table=infer_table(image,base,helper,subset)
    expected_bytes={}
    for e in table['entries']:
        blob=image[e['source']-base:e['source']-base+e['copy_size']]+bytes(e['zero_size'])
        expected_bytes.update({e['destination']+i:b for i,b in enumerate(blob)})
    for a,n in plan['clearing_ranges']:expected_bytes.update({a+i:0 for i in range(n)})
    if post:
        published={}
        for event in audits[0]:
            if event['kind']=='write':
                for i in range(event['width']):published[event['address']+i]=(event['value']>>(8*i))&255
            if event['kind']=='boundary' and event['event']['kind']==6:break
        if published!=expected_bytes:raise ValueError('independent publication-phase byte oracle mismatch')
        expected_bytes=dict(result['write_bytes'])
        if any(r['write_ranges']!=ranges for r in expectations):raise ValueError('varying write footprint')
    elif expected_bytes!=dict(result['write_bytes']):raise ValueError('independent table/zero oracle mismatch')
    if len(ranges)>(32 if post else 4) or sum(n for a,n in ranges)>1024*1024:raise ValueError('memory footprint cap')
    for a,n in ranges:
        if a%4 or n%4 or any(a<r['pc']+4 and r['pc']<a+n for r in rows):raise ValueError('code/output overlap or alignment')
    cells={r['address']&~3:struct.unpack_from('<I',image,(r['address']&~3)-base)[0] for r in result['reads'] if base<=r['address']<=base+len(image)-4}
    # Keep writable source aliases out of the readonly bus map; seed them below.
    cells={a:v for a,v in cells.items() if not any(b<=a<b+n for b,n in ranges)}
    addresses=sorted(cells);config='#pragma once\n#define INIT_LOADER_SUPPORT 1\n'
    definitions={'INIT_ENTRY':entry,'INIT_STOP':stop,'INIT_SP':result['initial_sp'],'INIT_MAX_STEPS':result['counts']['instructions']+32,
                 'INIT_LITERAL_COUNT':len(cells),'INIT_REGION_COUNT':len(ranges),'LOADER_EVENT_COUNT':len(result['events'])}
    config+=''.join('#define {} {}u\n'.format(k,v) for k,v in definitions.items())
    config+='extern const NdsDispatchEntry g_dispatch_native_arm9_init[];\nextern const unsigned g_dispatch_native_arm9_init_len;\n'
    config+='static const uint32_t literal_addresses[]='+vector(addresses)+';\n'
    config+='static const uint32_t region_specs[][2]={'+','.join(vector(r) for r in ranges)+'};\n'
    config+='static const uint32_t admitted_edges[][2]={'+','.join(vector(e) for e in edges)+'};\n'
    config+='static const uint32_t admitted_calls[][3]={'+','.join(vector(c) for c in calls)+'};\n'
    config+='static const uint32_t admitted_words[][2]={'+','.join(vector([r['pc'],r['raw']]) for r in rows)+'};\n'
    config+='#define LOADER_CLEAR_ENTRY {}u\n'.format(clear_entry)
    if post:
        config+='#define INIT_POST_SUPPORT 1\n#define POST_PUBLISH_PC {}u\n'.format(post['publish_pc'])
        config+='static const uint32_t post_transfers[][2]={'+','.join(vector([pc,t]) for pc,ts in post['transfers'].items() for t in ts)+'};\n'
        config+='static const uint32_t post_return_sites[]='+vector([r['pc'] for r in rows if r['raw']&0x0fffffff==0x012fff1e or (r['raw']&0x0e100000==0x08100000 and r['raw']&0x8000)])+';\n'
        phase_specs=[[e['destination'],e['copy_size']+e['zero_size']] for e in table['entries']]+plan['clearing_ranges']
        config+='static const uint32_t post_phase_specs[][2]={'+','.join(vector(s) for s in phase_specs)+'};\n'
        if post.get('ipc'):config+='#define INIT_IPC_SUPPORT 1\n#define IPC_PREVIOUS_STOP {}u\n'.format(post['ipc']['previous_stop'])
    payload=[];initial=[];masks=[];expected=[]
    for index,(a,n) in enumerate(ranges):
        name='loader_expected_'+str(index);blob=bytes(expected_bytes[a+i] for i in range(n))
        payload.append('static const uint8_t {}[]={{{}}};'.format(name,','.join(str(v) for v in blob)));expected.append(name)
        blob,mask=initialized_region(image,base,a,n)
        if blob is not None:
            name='loader_initial_'+str(index)
            payload.append('static const uint8_t {}[]={{{}}};'.format(name,','.join(str(v) for v in blob)));initial.append(name)
            name='loader_initial_mask_'+str(index)
            payload.append('static const uint8_t {}[]={{{}}};'.format(name,','.join(str(v) for v in mask)));masks.append(name)
        else:initial.append('NULL');masks.append('NULL')
    payload.append('static const uint8_t* const loader_initial[]={'+','.join(initial)+'};')
    payload.append('static const uint8_t* const loader_initial_masks[]={'+','.join(masks)+'};')
    payload.append('static const uint8_t* const loader_expected[]={'+','.join(expected)+'};')
    if post:
        names=[]
        for i,(a,n) in enumerate(phase_specs):
            if i<len(table['entries']):
                e=table['entries'][i];data=image[e['source']-base:e['source']-base+e['copy_size']]+bytes(e['zero_size'])
            else:data=bytes(n)
            name='post_phase_'+str(i);names.append(name)
            payload.append('static const uint8_t {}[]={{{}}};'.format(name,','.join(str(v) for v in data)))
        payload.append('static const uint8_t* const post_phase_expected[]={'+','.join(names)+'};')
        payload.append('static const uint32_t post_pending_returns[][8]={'+','.join(vector(r['pending_returns']) for r in expectations)+'};')
        payload.append('static const uint32_t post_pending_depths[]='+vector([len(r['pending_returns']) for r in expectations])+';')
        payload.append('static const uint32_t post_control_counts[][3]={'+','.join(vector([r['counts'].get('status_reads',0),r['counts'].get('status_writes',0),r['counts'].get('tail_transfers',0)+r['counts'].get('computed_transfers',0)]) for r in expectations)+'};')
    case_lines=[];event_lines=[];summaries=[]
    for i,(expect,audit) in enumerate(zip(expectations,audits)):
        event_lines.append('{'+','.join(vector([e['kind'],e['target'],e['depth'],*e['registers'],e['flags']]) for e in expect['events'])+'}')
        ih=ch=2166136261;cpcount=0
        for e in audit:
            if e['kind']=='instruction':ih=mix(ih,e['pc'])
            elif e['kind']=='cp15':
                cpcount+=1
                for v in (((e['raw']>>16)&15),e['raw']&15,(e['raw']>>5)&7,e['operand']):ch=mix(ch,v)
        summaries.append(vector([ih,ch,cpcount]))
        case_lines.append('{'+','.join([str((0xDF,0xF00000DF)[i])+'u',str((0,0xA5)[i])+'u','1u',vector(expect['registers']),
            str(expect['flags'])+'u',str(expect['counts']['instructions'])+'u',str(expect['counts']['memory_reads'])+'u',
            str(expect['counts']['memory_writes'])+'u','""',vector([cells[a] for a in addresses])])+'},')
    payload.append('static const uint32_t loader_events[][LOADER_EVENT_COUNT][20]={'+','.join(event_lines)+'};')
    payload.append('static const uint32_t loader_summaries[][3]={'+','.join(summaries)+'};')
    if post and post.get('ipc'):
        from prepare_arm9_ipc import c_state
        ipc_payload=['static const IvaliceIpcState ipc_initial[]={'+','.join(c_state(s) for s in post['ipc']['seeds'])+'};',
            'static const IvaliceIpcState ipc_expected[]={'+','.join(c_state(r['ipc_final']) for r in expectations)+'};',
            'static const uint32_t ipc_trace_lengths[]='+vector([len(r['ipc_trace']) for r in expectations])+';',
            'static const uint32_t ipc_traces[][256][5]={'+','.join('{'+','.join(vector(e) for e in r['ipc_trace'])+'}' for r in expectations)+'};']
        pointers=[]
        for case_index,r in enumerate(expectations):
            values=dict(r['write_bytes']);names=[]
            for region_index,(a,n) in enumerate(ranges):
                name='ipc_memory_{}_{}'.format(case_index,region_index);names.append(name)
                ipc_payload.append('static const uint8_t '+name+'[]={'+','.join(str(values[a+i]) for i in range(n))+'};')
            pointers.append('{'+','.join(names)+'}')
        ipc_payload.append('static const uint8_t* const ipc_memory_expected[][INIT_REGION_COUNT]={'+','.join(pointers)+'};')
        (folder/'ipc_expected.inc').write_text('\n'.join(ipc_payload)+'\n')
    (folder/'probe_config.h').write_text(config);(folder/'loader_expected.inc').write_text('\n'.join(payload)+'\n')
    (folder/'init_cases.inc').write_text('\n'.join(case_lines)+'\n')
    (folder/'abi_globals.inc').write_text(abi_globals(header.read_text()))
    (folder/'loader-reference-private.json').write_text(json.dumps({'table':table,'cases':expectations},indent=2)+'\n')
    return bodies,expectations


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out',type=Path,required=True);parser.add_argument('--runtime-header',type=Path,required=True)
    args=parser.parse_args();image,base,plan=authored();prepare(args.out,args.runtime_header,image,base,plan)
