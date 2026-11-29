"""Extend admitted post-loader plans with bounded IPC startup operations."""
import struct
from prepare_arm9_post_init import authored as post_authored,add_block_names,merge_ranges
from ipc_reference import parameter_seed


def extend(plan,candidate):
    stop=candidate['fault']['pc'];old_stop=plan['stop']
    pcs={e['pc'] for e in candidate['audit'] if e['kind']=='instruction'}-{stop}
    index={r['pc']:r for r in candidate['rows']};combined={r['pc']:r for r in plan['rows']}
    combined.update({p:index[p] for p in pcs})
    plan=dict(plan,rows=list(combined.values()),stop=stop,
              call_targets=sorted(set(plan['call_targets'])|set(candidate['call_targets'])))
    plan['extensions']=dict(plan['extensions'],ipc={'previous_stop':old_stop,'seeds':[parameter_seed(0),parameter_seed(1)]})
    plan['allowed_write_ranges']=merge_ranges(plan['allowed_write_ranges']+[[a,1] for a,v in candidate['fault']['writes']])
    # Candidate exploration includes targets not executed before this boundary.
    plan['call_targets']=[t for t in plan['call_targets'] if t in combined]
    return add_block_names(plan)


def authored():
    image,base,plan=post_authored();old_stop=plan['stop'];pc=old_stop;rows=[];literals=[]
    def emit(w):
        nonlocal pc
        rows.append({'pc':pc,'raw':w});struct.pack_into('<I',image,pc-base,w);pc+=4
    def literal(rd,value):
        a=base+0x900+4*len(literals);literals.append(value);emit(0xe59f0000|(rd<<12)|(a-pc-8))
    literal(0,0x04000184);literal(1,0xc408);emit(0xe1c010b0)
    literal(0,0x04000208);emit(0xe1d020b0);emit(0xe3a01000);emit(0xe1c010b0)
    literal(0,0x04000214);emit(0xe5903000);literal(1,0x40000);emit(0xe5801000)
    literal(0,0x04000210);emit(0xe5904000);emit(0xe3844701);emit(0xe5804000)
    # Explicit direct edge to suspension, before any peer-dependent read.
    emit(0xe3e02000);emit(0xe0263492);literal(1,0x023ff100);emit(0xe881000c);emit(0xeaffffff);stop=pc
    for i,v in enumerate(literals):struct.pack_into('<I',image,0x900+4*i,v)
    plan=dict(plan,rows=plan['rows']+rows,stop=stop)
    plan['allowed_write_ranges']=merge_ranges(plan['allowed_write_ranges']+[[0x023ff100,8]])
    plan['extensions']=dict(plan['extensions'],ipc={'previous_stop':old_stop,'seeds':[parameter_seed(0),parameter_seed(1)]})
    return image,base,add_block_names(plan)


def c_state(s):
    from prepare_authored_pair import vector
    return '{'+','.join([str(s['known'])+'u','{'+','.join(vector(q) for q in s['queue'])+'}']+
        [vector(s[n]) for n in ('count','head','last_received','control','sync','interrupt_flags','interrupt_enable','master_enable')]+
        [str(s['events'])+'u',str(s['event_limit'])+'u'])+'}'


if __name__=='__main__':
    import argparse
    from pathlib import Path
    from prepare_arm9_loader import prepare
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--out',type=Path,required=True);p.add_argument('--runtime-header',type=Path,required=True)
    args=p.parse_args();image,base,plan=authored();prepare(args.out,args.runtime_header,image,base,plan)
