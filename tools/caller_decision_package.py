"""Fixed caller C metadata, initialized before any parent dispatch; no world input."""
import re


def package_c(profile,origin,peer_names):
    if len(peer_names)!=3 or len(set(peer_names))!=3 or any(type(n) is not str or not re.fullmatch('[A-Za-z_][A-Za-z_0-9]*',n) for n in peer_names):
        raise ValueError('three admitted peer identity names required')
    vector=lambda items:'{'+','.join(str(v)+'u' for v in items)+'}'
    functions=['caller_decision_arm9_instruction_%08x'%pc for pc in profile['pc']]
    mask=profile['restore_mask']
    lines=['#include "ivalice_native_caller_decision.h"','#include "ivalice_native_status_return.h"',
           'extern const IvnReturnEpiloguePackage ivn_return_epilogue_package;',
           'extern const IvnStatusReturnPackage ivn_status_return_package;',
           'unsigned caller_decision_arm9_static_cpu(void);']
    lines+=['unsigned '+name+'_static_cpu(void);' for name in peer_names]
    lines+=['extern void '+name+'(void);' for name in functions]
    lines+=['static unsigned cd_peer_cpu(void){return ('+'||'.join(n+'_static_cpu()!=1u' for n in peer_names)+')?2u:1u;}']
    lines+=['static const IvnTarget cd_origin[]={'+','.join(vector(v) for v in origin)+'};']
    lines+=['static const IvnCallerDecisionProfile cd_profile={1,%s,%s,%s,%s,%du,{%s},{caller_decision_arm9_static_cpu,cd_peer_cpu}};'%
            (vector(profile['pc']),vector(profile['words']),vector(profile['stop']),vector(profile['stop_word']),mask,','.join(functions))]
    sites=[
        '{%du,%du,1,0,0,IVNA_DATA,0,%s,0}'%(profile['pc'][0],profile['words'][0],functions[0]),
        '{%du,%du,8192,%du,3489660928u,IVNA_RETURN,%du,%s,0}'%(profile['pc'][1],profile['words'][1],(mask&0x7fff)|8192,mask,functions[1])]
    sites+=['{%du,%du,0,0,0,IVNA_DATA,0,NULL,0}'%pair for pair in zip(profile['stop'],profile['stop_word'])]
    lines+=['static const IvnArmSite cd_sites[]={'+','.join(sites)+'};',
            'static const IvnArmEdge cd_edges[]={'+','.join(vector(v) for v in profile['edges'])+'};',
            'static IvnCallerDecisionPackage cd_package={&cd_profile,&ivn_return_epilogue_package,NULL,cd_origin,%du,{{0,caller_decision_arm9_static_cpu,cd_sites,4,cd_edges,3},{1,cd_peer_cpu,NULL,0,NULL,0}}};'%len(origin),
            '/* Bind the ACTUAL old package profile once, before bootstrap/owners.',
            ' * The C object is thereafter read-only for every scoped lifetime.',
            ' * This metadata setup does not create actual236 or execution authority. */',
            'const IvnCallerDecisionPackage *ivn_caller_decision_package(void){',
            '    if(!cd_package.lineage)cd_package.lineage=ivn_status_return_package.profile;',
            '    return cd_package.lineage==ivn_status_return_package.profile?&cd_package:NULL;',
            '}']
    return '\n'.join(lines)+'\n'
