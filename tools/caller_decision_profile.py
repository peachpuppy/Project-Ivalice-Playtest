"""Fixed CMP0/conditional outer-return source shape; no guest evaluation."""
from native_arm_admission import metadata
from result_classification_profile import instruction_section,replace_instruction_addresses
from status_return_profile import derive as status_derive
from record_clear_profile import same
import re

SCOPE={'schedules':48,'old_checkpoint':236,'additional_steps':2,'max_data':6,
       'max_events':1,'modeled_cycles_taken':8,'modeled_cycles_skipped':2,
       'local':[64,32,8],'origin':4096,'journal':512,'batch':256,
       'process_seconds':40,'peer_retirements':0,'new_io':0,'idle':0,
       'successor_bodies_executed':False}


def derive(record,parent,lineage,origin):
    checked=status_derive([{'pc':pc,'raw':word} for pc,word in zip(lineage['pc'],lineage['words'])],
        [{'address':pc,'source_word':word} for pc,word in zip(lineage['literal_pc'],lineage['literal_value'])],
        dict(zip(lineage['stop'],lineage['stop_word'])),lineage['peer_pc'])
    if not same(checked,lineage):raise ValueError('complete retained25-word outer/nested lineage required')
    rows=record.get('facts')
    if type(rows) is not list or len(rows)!=29 or record.get('static_facts_cumulative')!=29 or record.get('fact_cap')!=32:
        raise ValueError('exact cumulative29/32 source facts required')
    if any(type(r) is not dict or type(r.get('pc')) is not int or type(r.get('word')) is not int or
           r['pc']&3 or not 0<=r['pc']<=0xfffffffc or not 0<=r['word']<=0xffffffff for r in rows):
        raise ValueError('aligned uint32 source facts required')
    facts={r['pc']:r['word'] for r in rows}
    if len(facts)!=29:raise ValueError('unique source facts required')
    pc=[parent['stop'],parent['stop']+4]
    mask=(lineage['outer_save']&~0x4000)|0x8000
    if lineage['outer_save']&~0x4ff0 or not lineage['outer_save']&0x4000 or bin(mask).count('1')!=6 or mask&~0x8ff0:
        raise ValueError('five saved callee registers plus PC; no R0/SP/LR required')
    if lineage['stop'][1]!=parent['stop'] or lineage['pc'][12]!=parent['call_pc'] or \
       lineage['pc'][13]!=parent['prologue_pc'] or lineage['words'][12]!=parent['call_word'] or \
       lineage['words'][13]!=parent['prologue_word'] or lineage['nested_save']!=((parent['restore_mask']&0x7fff)|0x4000):
        raise ValueError('same nested call/prologue and completed parent return association required')
    words=[0xe3500000,0xd8bd0000|mask]
    stop=[pc[0]+8,lineage['stop'][0]]
    if pc[0]>0xfffffff7 or stop[1]!=lineage['pc'][3]+4 or len(set(pc+stop))!=4:
        raise ValueError('distinct bounded compare/return and two stops required')
    if parent['stop_word']!=words[0] or any(facts.get(at)!=w for at,w in zip(pc,words)) or pc[0]+8 not in facts:
        raise ValueError('exact AL CMP R0,#0 then LE six-word IA SP! return and fallthrough word required')
    if any([0,at,0,31] not in origin for at in (pc[0],stop[1],lineage['pc'][3],lineage['pc'][7])):
        raise ValueError('retained outer call/prologue/entry/return stop origin required')
    return {'version':1,'pc':pc,'words':words,'stop':stop,
            'stop_word':[facts[stop[0]],lineage['stop_word'][0]],'restore_mask':mask,
            'metadata':[metadata(w) for w in words],
            'edges':[[pc[0],pc[1]],[pc[1],stop[0]],[pc[1],stop[1]]],
            'static_facts':29,'fact_cap':32,'cycle_delta':{'taken':[1,7],'skipped':[1,1]},
            'input_from':'fresh fully verified return_run DONE actual236 and still-live owned parent only',
            'lineage_call_pc':lineage['pc'][3],'lineage_prologue_pc':lineage['pc'][7]}


def authored():
    """Invented complete source lineage and two-operation fixture, no game data."""
    from return_epilogue_profile import authored as old_authored,derive as return_derive
    from status_return_profile import branch
    data=old_authored();data['caller']['saved_registers']=0x43f8
    data['caller']['prologue_word']=0xe92d43f8;data['caller']['stop_word']=0xe3500000
    next(r for r in data['record']['facts'] if r['pc']==0x1004)['word']=0xe8bd83f8
    parent=return_derive(data['record'],data['post'],data['caller'],data['current_origin'])
    pc=[0x12f0,0x12f4,0x12f8,0x12fc,0x1340,0x1344,0x1348,0x10e8,0x10ec,0x10f0,0x10f4,0x10f8,0x10fc,
        0xf00,0xf04,0xf08,0xf0c,0xf10,0xf14,0xf18,0x1500,0x1504,0x1508,0x150c,0x1510]
    words=[0xe59f1010,0xe3a00000,0xe3a02000,branch(pc[3],pc[4],link=True),0xe59fc004,0xe3a03000,0xe12fff1c,
        0xe92d41f0,0xe1a04000,0xe1a05001,0xe1a06002,0xe1a07003,branch(pc[12],pc[13],link=True),
        0xe92d43f8,0xe1a04000,0xe1a05001,0xe1a06002,0xe1b09003,branch(pc[18],pc[19],condition=0),
        branch(pc[19],pc[20],link=True),0xe10f0000,0xe3801080,0xe121f001,0xe2000080,0xe12fff1e]
    lineage=status_derive([{'pc':a,'raw':w} for a,w in zip(pc,words)],
        [{'address':0x1308,'source_word':0x4000},{'address':0x134c,'source_word':0x10e8}],
        {0x1300:0xe1a01001,0x1100:0xe3500000,0xf1c:0xe1a05000},0x6000)
    record={'facts':data['record']['facts']+[
        {'pc':0x1100,'word':0xe3500000},{'pc':0x1104,'word':0xd8bd81f0},{'pc':0x1108,'word':0xe1a02002}],
        'static_facts_cumulative':29,'fact_cap':32}
    origin=list(data['current_origin'])
    for address in (0x1004,0x12fc,0x10e8,0x1300):
        if [0,address,0,31] not in origin:origin.append([0,address,0,31])
    return {'record':record,'parent':parent,'lineage':lineage,'origin':origin,
            'profile':derive(record,parent,lineage,origin)}


def check_private_emission(body,reference,profile,authored_profile):
    """Compare complete two instruction bodies, including conditional wrapper.

    The caller separately binds exact markers and full files. Address and the
    fixed five-register allocation are the only permitted substitutions.
    """
    if profile['words'][0]!=0xe3500000 or profile['words'][1]!=(0xd8bd0000|profile['restore_mask']):
        raise ValueError('fixed CMP0/LE-return emission required')
    pairs=dict(zip(authored_profile['pc'],profile['pc']))
    pairs[authored_profile['pc'][1]+4]=profile['pc'][1]+4
    public_regs=[r for r in range(15) if authored_profile['restore_mask']&(1<<r)]
    private_regs=[r for r in range(15) if profile['restore_mask']&(1<<r)]
    if len(public_regs)!=5 or len(private_regs)!=5:raise ValueError('fixed five general restores required')
    for i in range(2):
        expected=replace_instruction_addresses(instruction_section(reference,authored_profile['pc'][i]),pairs)
        if i:
            regs=dict(zip(public_regs,private_regs))
            expected=re.sub(r'g_cpu\.R\[([0-9]+)\]',lambda m:'g_cpu.R[%d]'%regs.get(int(m[1]),int(m[1])),expected)
        if instruction_section(body,profile['pc'][i])!=expected:
            raise ValueError('complete CMP0/conditional six-word return body differs')
