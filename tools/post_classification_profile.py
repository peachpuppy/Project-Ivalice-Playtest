"""Fixed record-update/mask-restoration source grammar; no guest interpreter."""
from native_arm_admission import metadata
from result_classification_profile import instruction_section, replace_instruction_addresses
import re

SCOPE={'schedules':48,'old_checkpoint':221,'path_steps':[2,10,11,13,14],
    'max_additional_steps':14,'max_additional_data':1,'max_additional_events':2,
    'local':[64,32,8],'origin':4096,'journal':512,'batch':256,'process_seconds':40,
    'peer_retirements':0,'new_io':0,'idle':0,'indirect_callback_executed':False,
    'common_stop_executed':False,'portable_world_serialization':False}


def u32(value):
    if type(value) is not int or not 0<=value<=0xffffffff:raise ValueError('uint32 source field required')
    return value


def branch(pc,target,condition=14,link=False):
    u32(pc);u32(target)
    delta=target-(pc+8)
    if (pc|target)&3 or delta%4 or not -0x2000000<=delta<=0x1fffffc:
        raise ValueError('aligned nonwrapping source branch required')
    return condition<<28|0x0a000000|(int(link)<<24)|((delta//4)&0xffffff)


def helper_words(status,temp,mask):
    return [0xe10f0000|(status<<12),0xe3c00000|(status<<16)|(temp<<12)|mask,
        0xe1800000|(temp<<16)|(temp<<12),0xe121f000|temp,
        0xe2000000|(status<<16)|mask,0xe12fff1e]


def derive(record,producer):
    facts={u32(v['pc']):u32(v['word']) for v in record['facts']}
    if len(facts)!=25 or len(record['facts'])!=25 or record['static_facts_cumulative']!=25 or record['fact_cap']!=32:
        raise ValueError('exact retained25/32 source ledger required')
    A,B=record['entry']
    if [A,B]!=producer['stop'] or B!=A+16 or (A|B)&3 or B>0xffffffdf:
        raise ValueError('two exact producer exits and bounded contiguous caller sites required')
    regs=record['tested_register']+[record['restore_input_register'],
        record['store']['base_register'],record['store']['value_register'],producer['destination']]
    if len(regs)!=6 or any(type(v) is not int or not 4<=v<=11 for v in regs) or len(set(regs))!=6:
        raise ValueError('six distinct source-bound callee registers required')
    testA,testB,restore,base,value,destination=regs
    callees=record['direct_callee']
    if len(callees)!=2 or [v['restore_mask'] for v in callees]!=[0xc0,0x80]:
        raise ValueError('two source-bound interrupt restoration masks required')
    status=(callees[0]['words'][0]>>12)&15;temp=(callees[0]['words'][1]>>12)&15
    if status not in (1,2,3) or temp not in (1,2,3) or status==temp:
        raise ValueError('separate volatile status/temporary registers required')
    targets=[u32(v['entry']) for v in callees]
    for c,mask in zip(callees,(0xc0,0x80)):
        if c['entry']&3 or c['entry']>0xffffffe7 or c['pc']!=[c['entry']+4*i for i in range(6)] or c['words']!=helper_words(status,temp,mask):
            raise ValueError('complete fixed six-operation helper source required')
    pcs=[A,A+4,A+12,B,B+4,B+8,B+12,B+16,B+20]+[
        target+4*i for target in targets for i in range(6)]
    words=([0xe3500000|(testA<<16),branch(A+4,A+12,0),
        0xe1c000b0|(base<<16)|(value<<12)|4,
        0xe3500000|(testB<<16),0xe1a00000|restore,branch(B+8,B+20,0),
        branch(B+12,targets[0],link=True),branch(B+16,B+24),branch(B+20,targets[1],link=True)]+
        helper_words(status,temp,0xc0)+helper_words(status,temp,0x80))
    stops=[A+8,B+24];stop_words=[0xe12fff30|testA,0xe1a00000|destination]
    expected=dict(zip(producer['pc'],producer['words']))
    expected.update(zip(pcs,words));expected.update(zip(stops,stop_words))
    if len(set(producer['pc']+pcs+stops))!=25 or facts!=expected:
        raise ValueError('exact source/stop set or fixed operation bytes differ')
    if any(u32(pc)&3 for pc in pcs+stops):raise ValueError('ARM alignment required')
    if record['store']['pc']!=pcs[2] or record['store']['word']!=words[2] or record['store']['offset']!=4 or record['store']['width']!=2:
        raise ValueError('source-bound aligned halfword immediate/no-writeback shape required')
    edges=[[pcs[0],pcs[1]],[pcs[1],stops[0]],[pcs[1],pcs[2]],[pcs[2],pcs[3]],
        [pcs[3],pcs[4]],[pcs[4],pcs[5]],[pcs[5],pcs[6]],[pcs[5],pcs[8]],
        [pcs[6],pcs[9]],[pcs[8],pcs[15]],[pcs[7],stops[1]]]
    for start,ret in ((9,pcs[7]),(15,stops[1])):
        edges.extend([pcs[start+i],pcs[start+i+1]] for i in range(5))
        edges.append([pcs[start+5],ret])
    return {'version':1,'pc':pcs,'words':words,'stop':stops,'stop_word':stop_words,
        'entry':[A,B],'tested_register':[testA,testB],'restore_register':restore,
        'store_base_register':base,'store_value_register':value,'status_register':status,
        'temporary_register':temp,'restore_mask':[0xc0,0x80],'metadata':[metadata(w) for w in words],
        'edges':edges,'producer_destination':destination,'static_facts':25,'fact_cap':32,
        'input_from':'fresh verified actual221 plus CURRENT classification bridge only'}


def path_indices(entry_kind,testA,testB):
    if type(entry_kind) is not int or entry_kind not in (0,1):raise ValueError('one of two live entry kinds required')
    u32(testA);u32(testB)
    if entry_kind==0 and testA:return [0,1]
    path=([0,1,2] if entry_kind==0 else [])+[3,4,5]
    return path+([8]+list(range(15,21)) if testB==0 else [6]+list(range(9,15))+[7])


def authored():
    A,B=0x1008,0x1018;status,temp=2,3
    producer={'entry':0x1000,'pc':[0x1000,0x1004],'words':[0xe1b06000,branch(0x1004,B,1)],
              'stop':[A,B],'destination':6}
    regs=[9,8];restore,base,value=10,7,11
    pcs=[A,A+4,A+8,A+12,B,B+4,B+8,B+12,B+16,B+20,B+24]
    words=[0xe3590000,branch(A+4,A+12,0),0xe12fff39,0xe1c7b0b4,
        0xe3580000,0xe1a0000a,branch(B+8,B+20,0),branch(B+12,0x1100,link=True),
        branch(B+16,B+24),branch(B+20,0x1140,link=True),0xe1a00006]
    facts=dict(zip(producer['pc'],producer['words']));facts.update(zip(pcs,words));callees=[]
    for target,mask,ret in ((0x1100,0xc0,B+16),(0x1140,0x80,B+24)):
        hw=helper_words(status,temp,mask);cp=[target+4*i for i in range(6)];facts.update(zip(cp,hw))
        callees.append({'entry':target,'pc':cp,'words':hw,'restore_mask':mask,'return':ret})
    record={'facts':[{'pc':pc,'word':w} for pc,w in sorted(facts.items())],
        'static_facts_cumulative':25,'fact_cap':32,'entry':[A,B], 'tested_register':regs,
        'restore_input_register':restore,'store':{'pc':A+12,'word':facts[A+12],
            'base_register':base,'value_register':value,'offset':4,'width':2},'direct_callee':callees}
    return record,producer,derive(record,producer)


def check_private_emission(body,reference,private):
    _,_,public=authored()
    pairs=dict(zip(public['pc']+public['stop'],private['pc']+private['stop']))
    for a,b in zip(public['pc'],private['pc']):
        if a+4 in pairs and pairs[a+4]!=b+4:raise ValueError('inconsistent source continuation substitution')
        pairs[a+4]=b+4  # Includes unreachable generated return fallthrough, not a decoded word.
    register={a:b for a,b in zip(public['tested_register']+[public['restore_register'],public['store_base_register'],
        public['store_value_register'],public['status_register'],public['temporary_register']],
        private['tested_register']+[private['restore_register'],private['store_base_register'],
        private['store_value_register'],private['status_register'],private['temporary_register']])}
    for pc,ref in zip(private['pc'],public['pc']):
        expected=instruction_section(reference,ref)
        expected=replace_instruction_addresses(expected,pairs)
        expected=re.sub(r'g_cpu\.R\[(\d+)\]',lambda m:'g_cpu.R[%d]'%register.get(int(m.group(1)),int(m.group(1))),expected)
        if instruction_section(body,pc)!=expected:raise ValueError('complete semantic/hook/timing emission differs')


def package_c(p,origin,peer_names):
    def vector(a):return '{'+','.join(str(v)+'u' for v in a)+'}'
    functions=['post_classification_arm9_instruction_%08x'%pc for pc in p['pc']]
    lines=['#include "ivalice_native_post_classification.h"',
        'extern const IvnResultClassificationPackage ivn_result_classification_package;',
        'unsigned post_classification_arm9_static_cpu(void);']
    lines+=['unsigned '+n+'_static_cpu(void);' for n in peer_names]
    lines+=['extern void '+n+'(void);' for n in functions]
    lines+=['static unsigned post_peer_cpu(void){return ('+'||'.join(n+'_static_cpu()!=1u' for n in peer_names)+')?2u:1u;}']
    lines+=['static const IvnTarget post_origin[]={'+','.join(vector(v) for v in origin)+'};']
    lines+=['static const IvnPostClassificationProfile post_profile={1,%s,%s,%s,%s,%s,%du,%du,%du,%du,%du,{%s},{post_classification_arm9_static_cpu,post_peer_cpu}};'%
        (vector(p['pc']),vector(p['words']),vector(p['stop']),vector(p['stop_word']),vector(p['tested_register']),
         p['restore_register'],p['store_base_register'],p['store_value_register'],p['status_register'],p['temporary_register'],','.join(functions))]
    sites=['{%du,%du,%du,%du,%du,IVNA_%s,0,%s,0}'%(pc,w,m['reads'],m['writes'],m['flags_required'],m['kind'].upper(),fn)
        for pc,w,m,fn in zip(p['pc'],p['words'],p['metadata'],functions)]
    sites+=['{%du,%du,0,0,0,IVNA_DATA,0,NULL,0}'%v for v in zip(p['stop'],p['stop_word'])]
    lines+=['static const IvnArmSite post_sites[]={'+','.join(sites)+'};',
        'static const IvnArmEdge post_edges[]={'+','.join(vector(v) for v in p['edges'])+'};']
    lines+=['const IvnPostClassificationPackage ivn_post_classification_package={&post_profile,&ivn_result_classification_package,post_origin,%du,{{0,post_classification_arm9_static_cpu,post_sites,23,post_edges,23},{1,post_peer_cpu,NULL,0,NULL,0}}};'%len(origin)]
    return '\n'.join(lines)+'\n'
