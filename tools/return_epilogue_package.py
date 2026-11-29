"""Fixed private C metadata writer; no guest evaluator or state constructor."""
import re
def package_c(p,origin,peer_names):
    if len(peer_names)!=3 or any(type(n) is not str or not re.fullmatch('[A-Za-z_][A-Za-z_0-9]*',n) for n in peer_names) or \
       len(set(peer_names))!=3:raise ValueError('three accepted peer identity functions')
    vector=lambda a:'{'+','.join(str(v)+'u' for v in a)+'}'
    functions=['return_epilogue_arm9_instruction_%08x'%pc for pc in p['pc']]
    lines=['#include "ivalice_native_return_epilogue.h"',
        'extern const IvnPostClassificationPackage ivn_post_classification_package;',
        'unsigned return_epilogue_arm9_static_cpu(void);']
    lines+=['unsigned '+n+'_static_cpu(void);' for n in peer_names]
    lines+=['extern void '+n+'(void);' for n in functions]
    lines+=['static unsigned ep_peer_cpu(void){return ('+'||'.join(n+'_static_cpu()!=1u' for n in peer_names)+')?2u:1u;}']
    lines+=['static const IvnTarget ep_origin[]={'+','.join(vector(v) for v in origin)+'};']
    lines+=['static const IvnReturnEpilogueProfile ep_profile={1,%s,%s,%du,%du,%du,%du,%du,%du,%du,%du,{%s},{return_epilogue_arm9_static_cpu,ep_peer_cpu}};'%
        (vector(p['pc']),vector(p['words']),p['stop'],p['stop_word'],p['result_register'],p['restore_mask'],
         p['call_pc'],p['call_word'],p['prologue_pc'],p['prologue_word'],','.join(functions))]
    m=p['restore_mask'];sites=[
        '{%du,%du,%du,1,0,IVNA_DATA,0,%s,0}'%(p['pc'][0],p['words'][0],1<<p['result_register'],functions[0]),
        '{%du,%du,8192,%du,0,IVNA_RETURN,%du,%s,0}'%(p['pc'][1],p['words'][1],(m&0x7fff)|8192,m,functions[1]),
        '{%du,%du,0,0,0,IVNA_DATA,0,NULL,0}'%(p['stop'],p['stop_word'])]
    lines+=['static const IvnArmSite ep_sites[]={'+','.join(sites)+'};',
        'static const IvnArmEdge ep_edges[]={'+vector(p['pc'])+','+vector([p['pc'][1],p['stop']])+'};']
    lines+=['const IvnReturnEpiloguePackage ivn_return_epilogue_package={&ep_profile,&ivn_post_classification_package,ep_origin,%du,{{0,return_epilogue_arm9_static_cpu,ep_sites,3,ep_edges,2},{1,ep_peer_cpu,NULL,0,NULL,0}}};'%len(origin)]
    return '\n'.join(lines)+'\n'
