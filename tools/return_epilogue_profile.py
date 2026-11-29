"""Fixed source/provenance shape and authored layout; no instruction evaluator."""
from native_arm_admission import metadata
from post_classification_profile import branch,helper_words,derive as post_derive
from result_classification_profile import instruction_section,replace_instruction_addresses
import re

SCOPE={'schedules':48,'old_checkpoint':234,'additional_steps':2,'additional_data':8,
    'additional_events':1,'modeled_cycles':10,'local':[64,32,8],'origin':4096,
    'journal':512,'batch':256,'process_seconds':40,'peer_retirements':0,
    'new_io':0,'idle':0,'returned_to_body_executed':False}

def derive(record,post,caller,origin):
    if type(record.get('facts')) is not list or any(type(row.get('pc')) is not int or type(row.get('word')) is not int or
        row['pc']&3 or not 0<=row['pc']<=0xfffffffc or not 0<=row['word']<=0xffffffff for row in record['facts']):
        raise ValueError('aligned uint32 source facts required')
    facts={row['pc']:row['word'] for row in record['facts']}
    if len(facts)!=26 or len(record['facts'])!=26 or record['static_facts_cumulative']!=26 or record['fact_cap']!=32:
        raise ValueError('exact cumulative26/32 source ledger required')
    first=post['stop'][1];pc=[first,first+4];result=post['producer_destination']
    mask=(caller['saved_registers']&~0x4000)|0x8000
    if not 4<=result<=11 or mask&~0x9ffe or not mask&(1<<result) or bin(mask).count('1')!=8:
        raise ValueError('seven saved general registers plus PC; copied source restored required')
    words=[0xe1a00000|result,0xe8bd0000|mask]
    if any(facts.get(at)!=word for at,word in zip(pc,words)):
        raise ValueError('exact AL non-S copy then SP increment-after writeback return required')
    for at,word in zip(post['pc']+post['stop'],post['words']+post['stop_word']):
        if facts.get(at)!=word:raise ValueError('same prior post source facts required')
    producer_entry=post['entry'][0]-8
    if facts.get(producer_entry)!=(0xe1b00000|(result<<12)) or \
       facts.get(producer_entry+4)!=branch(producer_entry+4,post['entry'][1],1):
        raise ValueError('same two classification producer facts required')
    if caller['prologue_word']!=(0xe92d0000|caller['saved_registers']) or caller['saved_registers']!=((mask&0x7fff)|0x4000) or \
       caller['call_word']!=branch(caller['call_pc'],caller['prologue_pc'],link=True) or caller['stop']!=caller['call_pc']+4:
        raise ValueError('existing authenticated call/prologue/declared return stop required')
    sites=pc+[caller['stop'],caller['call_pc'],caller['prologue_pc']]
    if len(set(sites))!=5 or any(type(at) is not int or at&3 or not 0<=at<=0xfffffffc for at in sites):
        raise ValueError('distinct bounded ARM copy/return/stop/call/prologue required')
    if any([0,at,0,31] not in origin for at in (caller['stop'],caller['call_pc'],caller['prologue_pc'])):
        raise ValueError('prior caller/prologue/stop must already belong to current origin')
    return {'version':1,'pc':pc,'words':words,'stop':caller['stop'],'stop_word':caller['stop_word'],
        'result_register':result,'restore_mask':mask,'call_pc':caller['call_pc'],'call_word':caller['call_word'],
        'prologue_pc':caller['prologue_pc'],'prologue_word':caller['prologue_word'],'metadata':[metadata(w) for w in words],
        'static_facts':26,'fact_cap':32,'cycle_delta':[1,9],'input_from':'fresh full actually verified234/current post bridge only'}

def authored(lower=False):
    # Independently invented public allocation used by the reviewed R9 oracle.
    A,B=0xfd8,0xfe8;producer={'entry':0xfd0,'pc':[0xfd0,0xfd4],'words':[0xe1b09000,branch(0xfd4,B,1)],
        'stop':[A,B],'destination':9}
    pcs=[A,A+4,A+8,A+12,B,B+4,B+8,B+12,B+16,B+20,B+24]
    words=[0xe3540000,branch(A+4,A+12,0),0xe12fff34,0xe1c780b4,
        0xe3550000,0xe1a00006,branch(B+8,B+20,0),branch(B+12,0x1200,link=True),
        branch(B+16,B+24),branch(B+20,0x1240,link=True),0xe1a00009]
    facts=dict(zip(producer['pc'],producer['words']));facts.update(zip(pcs,words));callees=[]
    for target,mask,ret in ((0x1200,0xc0,B+16),(0x1240,0x80,B+24)):
        hw=helper_words(2,3,mask);hp=[target+4*i for i in range(6)];facts.update(zip(hp,hw))
        callees.append({'entry':target,'pc':hp,'words':hw,'restore_mask':mask,'return':ret})
    old_record={'facts':[{'pc':at,'word':word} for at,word in sorted(facts.items())],
        'static_facts_cumulative':25,'fact_cap':32,'entry':[A,B],'tested_register':[4,5],
        'restore_input_register':6,'store':{'pc':A+12,'word':words[3],'base_register':7,'value_register':8,'offset':4,'width':2},
        'direct_callee':callees}
    post=post_derive(old_record,producer)
    save=0x52ae if lower else 0x4fb0
    caller={'call_pc':0x10fc,'call_word':branch(0x10fc,0xf00,link=True),'prologue_pc':0xf00,
        'prologue_word':0xe92d0000|save,'saved_registers':save,'stop':0x1100,'stop_word':0xe3520000}
    origin=([[0,at,0,31] for at in producer['pc']+producer['stop']]+[[1,0x6000,1,31],[1,0x6002,1,31]]+
        [[0,caller[key],0,31] for key in ('call_pc','prologue_pc','stop')])
    current=list(origin)
    for at in post['pc']+post['stop']:
        if [0,at,0,31] not in current:current.append([0,at,0,31])
    facts[0x1004]=0xe8bd0000|(save&~0x4000)|0x8000
    record={'facts':[{'pc':at,'word':word} for at,word in sorted(facts.items())],
        'static_facts_cumulative':26,'fact_cap':32}
    return {'record':record,'producer':producer,'post':post,'caller':caller,'origin':origin,
        'current_origin':current,'profile':derive(record,post,caller,current)}

def check_private_emission(body,reference,p):
    public=authored()['profile'];pairs={public['pc'][0]:p['pc'][0],public['pc'][1]:p['pc'][1],
        public['pc'][1]+4:p['pc'][1]+4}
    public_regs=[r for r in range(15) if public['restore_mask']&(1<<r)]
    private_regs=[r for r in range(15) if p['restore_mask']&(1<<r)]
    for i in range(2):
        expected=replace_instruction_addresses(instruction_section(reference,public['pc'][i]),pairs)
        regs={9:p['result_register']} if i==0 else dict(zip(public_regs,private_regs))
        expected=re.sub(r'g_cpu\.R\[([0-9]+)\]',lambda m:'g_cpu.R[%d]'%regs.get(int(m[1]),int(m[1])),expected)
        if instruction_section(body,p['pc'][i])!=expected:
            raise ValueError('complete copy/stack-return rendered body differs from fixed checked authored form')
