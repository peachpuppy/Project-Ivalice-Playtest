"""Six fixed source encodings/topology; metadata only, never guest evaluation."""
import re
from native_arm_admission import metadata

COUNT=6
SCOPE={'schedules':48,'old_checkpoint':213,'additional_steps':6,'additional_data':2,
       'additional_events':2,'local':[64,32,8],'origin':4096,'journal':512,'batch':256,
       'process_seconds':40,'peer_retirements':0,'new_io':0,'idle':0,
       'caller_instruction_after_return':False}


def branch(pc,target):
    delta=target-pc-8
    if delta%4 or not -33554432<=delta<=33554428:
        raise ValueError('aligned bounded ARM BL required')
    return 0xeb000000|((delta//4)&0xffffff)


def derive(rows,stop,peer_pc):
    if type(rows) is not list or len(rows)!=COUNT or type(stop) is not dict:
        raise ValueError('six source facts and one unexecuted stop required')
    pc=[r['pc'] for r in rows];words=[r['raw'] for r in rows]
    if any(type(x) is not int or x&3 or not 0<=x<=0xfffffff7 for x in pc):
        raise ValueError('aligned bounded source PCs required')
    if len(set(pc))!=COUNT or pc[1:4]!=[pc[0]+4*i for i in range(1,4)] or pc[5]!=pc[4]+4:
        raise ValueError('distinct contiguous caller4/helper2 groups required')
    if type(stop.get('pc')) is not int or stop['pc']!=pc[3]+4 or stop['pc'] in pc:
        raise ValueError('stop must be unexecuted caller return tag')
    if type(stop.get('raw')) is not int or not 0<=stop['raw']<=0xffffffff:
        raise ValueError('exact source-bound unexecuted stop word required')
    expected=[0xe1a05000,0xe1a00009,0xe1a01008,branch(pc[3],pc[4]),0xe1010090,0xe12fff1e]
    if any(type(word) is not int or word!=wanted for word,wanted in zip(words,expected)):
        raise ValueError('exact AL non-S MOV/MOV/MOV/BL/word-SWP/BXLR shape required')
    if type(peer_pc) is not int or peer_pc&1 or not 0<=peer_pc<=0xfffffffb:
        raise ValueError('bound pending peer Thumb code required')
    record=[metadata(word) for word in words]
    if record[4]['kind']!='exchange' or record[4]['memory_width']!=4:
        raise ValueError('word exchange admission class required')
    return {'version':1,'pc':pc,'words':words,'stop':stop['pc'],'stop_word':stop['raw'],
            'peer_pc':peer_pc,'metadata':record,'next':pc[1:]+[stop['pc']],
            'data_per_step':[0,0,0,0,2,0],'events_per_step':[0,0,0,1,0,1],
            'consumed_known_mask':0xa301,'written_known_mask':0xc023,
            'address_from':'H.cpu0.R8','replacement_from':'H.cpu0.R9',
            'saved_irq_from':'H.cpu0.R0','old_word_from':'validated PRE-effect H RAM word',
            'flags':'CPSR and flags_known unchanged','peak_depth_delta':1,'final_depth_delta':0}


def package_c(p, origin_targets, prefix, cpu0, cpu1, symbol):
    """Immutable source bindings; A,V,W can only come from actual H."""
    def vector(values): return '{'+','.join(str(x)+'u' for x in values)+'}'
    functions = [prefix+'_instruction_%08x'%pc for pc in p['pc']]
    lines = ['#include "ivalice_native_caller_exchange.h"',
             'unsigned '+cpu0+'(void);', 'unsigned '+cpu1+'(void);']
    lines += ['extern void '+fn+'(void);' for fn in functions]
    lines.append('static const IvnTarget exchange_origin[]={'+
                 ','.join(vector(t) for t in origin_targets)+'};')
    lines.append('static const Ixg6ProfileProposal exchange_profile={1,'+vector(p['pc'])+
                 ',%du,%du,{'%(p['stop_word'],p['peer_pc'])+','.join(functions)+'},{'+cpu0+','+cpu1+'}};')
    records=[]
    for pc,word,m,fn in zip(p['pc'],p['words'],p['metadata'],functions):
        records.append('{%du,%du,%du,%du,%du,IVNA_%s,%du,%s,0}'%
                       (pc,word,m['reads'],m['writes'],m['flags_required'],m['kind'].upper(),m['register_list'],fn))
    records.append('{%du,%du,0,0,0,IVNA_DATA,0,NULL,0}'%(p['stop'],p['stop_word']))
    lines.append('static const IvnArmSite exchange_sites[]={'+','.join(records)+'};')
    lines.append('static const IvnArmEdge exchange_edges[]={'+
                 ','.join(vector(pair) for pair in zip(p['pc'],p['next']))+'};')
    lines.append('const IvnCallerExchangePackage '+symbol+'={&exchange_profile,{exchange_origin,%du},'%len(origin_targets)+
                 '{{0,'+cpu0+',exchange_sites,7,exchange_edges,6},{1,'+cpu1+',NULL,0,NULL,0}}};')
    return '\n'.join(lines)+'\n'


def check_exchange_emission(body, pc):
    """Check pinned emitter's same-register read/write ordering, no execution."""
    plain=re.sub(r'/\*.*?\*/','',body,flags=re.S)
    if 'g_busf_' in plain or 'runtime_unimplemented_op(' in plain:
        raise ValueError('unexpected fast-window mutation or unsupported emission')
    suffix='%08X'%pc
    required=['uint32_t _a_'+suffix+' = g_cpu.R[1];',
              'uint32_t _o_'+suffix+' = bus_read_u32(_a_'+suffix+' & ~3u);',
              'bus_write_u32(_a_'+suffix+' & ~3u, g_cpu.R[0]);',
              'g_cpu.R[0] = _o_'+suffix+';']
    positions=[]
    for item in required:
        if plain.count(item)!=1:raise ValueError('exact word-SWP read-before-write emission required')
        positions.append(plain.index(item))
    if positions!=sorted(positions):raise ValueError('SWP must preserve Rm until after its store')
