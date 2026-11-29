"""Bounded counterfactual IPCSYNC analysis, not peer execution or admission.

Each legal frozen peer nibble is examined, never selected as a successful reply.
All game-derived paths, values and state remain private.
"""
import argparse
from copy import deepcopy
import csv
import json
from pathlib import Path
import struct
from arm9_memory_probe import private_paths,BASE
from arm9_callback_analysis import function_region,main_ram_address
from arm9_init_reference import evaluate,condition
from arm9_pair_reference import branch_target,operand
from ipc_reference import IpcReference
from native_probe_paths import native_init_executable
from probe_arm9_translation import digest
from startup_state_checks import ArchitecturalRecurrence


def investigate(args):
    private_paths(args.private_root,[args.run,args.decoded,args.out])
    if args.out.exists():raise RuntimeError('Fresh private output required')
    result=json.loads((args.run/'result.json').read_text())
    if not result['native_verified'] or digest(native_init_executable(args.run))!=result['executable_sha256']:raise ValueError('saved native evidence differs')
    plan=json.loads((args.run/'post-plan-private.json').read_text());image=(args.run/'main-image-private.bin').read_bytes()
    case=json.loads((args.run/'loader-reference-private.json').read_text())['cases'][0];shadow=dict(case['write_bytes'])
    with args.decoded.open() as stream:indexed={int(r['pc']):{k:v if k=='op' else int(v) for k,v in r.items()} for r in csv.DictReader(stream,delimiter='\t')}
    admitted={r['pc']:r for r in plan['rows']};targets=set(plan['call_targets']);regions=[]
    def add(pc):
        region=function_region(indexed,pc,512)
        for r in region['rows']:
            data=bytes(shadow.get(r['pc']+i,image[r['pc']+i-BASE]) for i in range(4))
            if int.from_bytes(data,'little')!=r['raw']:raise ValueError('runtime bytes differ')
            admitted[r['pc']]=r
        regions.append(region);targets.add(pc)
    add(plan['stop']);cases=[]
    for nibble in range(16):
        for attempt in range(16):
            seed=deepcopy(case['ipc_final']);seed['events']=0;seed['event_limit']=512
            seed['sync'][1]=(seed['sync'][1]&~0xf00)|(nibble<<8);model=IpcReference(seed);fault={};audit=[];recurrence=ArchitecturalRecurrence();comparisons=[];branches=[]
            def record(event):
                audit.append(event)
                if event['kind']=='instruction':
                    word=event['raw'];pc=event['pc'];regs=fault['registers'];flags=fault['flags']
                    if word&0x0df00000==0x01500000 and condition(word>>28,flags):
                        temp=list(regs);temp[15]=pc+8
                        comparisons.append({'pc':pc,'left':temp[(word>>16)&15],'right':operand(word,temp,flags)})
                    if word&0x0f000000==0x0a000000 and word>>28!=14:
                        branches.append({'pc':pc,'target':branch_target(word,pc),'condition':word>>28,'taken':condition(word>>28,flags),
                                         'last_comparison':comparisons[-1] if comparisons else None})
                if event['kind']=='instruction' and recurrence.observe(event['pc'],fault['registers'],fault['flags'],fault['frames'],fault['writes'],model.s):
                    raise ValueError('frozen-peer architectural recurrence')
            def io_read(a,w):
                if a in (0x04000180,0x04000184,0x04000208,0x04000210,0x04000214):return model.access(0,a,w)
                return None
            def io_write(a,w,v):
                if a in (0x04000180,0x04000184,0x04000208,0x04000210,0x04000214):
                    if a==0x04000208 and v:raise ValueError('IRQ delivery outside analysis contract')
                    model.access(0,a,w,v);return True
                return False
            try:
                evaluate(list(admitted.values()),[],plan['stop'],0x0f000000,targets,image,BASE,
                    initial_regs={i:v for i,v in enumerate(case['registers'])},initial_psr=case['flags'],initial_sp=case['registers'][13],
                    initial_memory=shadow,initial_frames=case['pending_returns'],address_mapper=main_ram_address,
                    allowed_writes=plan['allowed_write_ranges']+[(BASE,0x400000),(0x027e0000,0x4000)],
                    masked_psr=True,tail_targets=plan['extensions']['tails'],computed_targets=plan['extensions']['computed'],
                    io_read=io_read,io_write=io_write,state_out=fault,audit=record,step_limit=512)
                reason='unexpected completion'
            except ValueError as error:reason=str(error)
            candidate=fault['pc'] if reason=='unresolved control-flow target' else branch_target(indexed[fault['pc']]['raw'],fault['pc']) if reason=='unknown call target' else None
            if candidate in indexed and candidate not in targets:add(candidate);continue
            fault['counts']=dict(fault['counts']);fault['writes']=list(fault['writes'].items())
            cases.append({'frozen_peer_nibble':nibble,'fault':fault,'audit':audit,'io_events':model.trace,'final_ipc':model.s,'blocker':reason,'recurrence':recurrence.match,
                          'comparisons':comparisons,'conditional_branches':branches});break
        else:raise ValueError('sync discovery budget')
    args.out.mkdir(parents=True)
    (args.out/'sync-counterfactual-private.json').write_text(json.dumps({'cases':cases,'regions':regions,
        'scope':'all 16 frozen legal peer inputs; dependency classification only, no native execution, peer history or admission'},indent=2)+'\n')
    print(json.dumps({'counterfactual_cases':len(cases),'bounded':True,'distinct_stop_kinds':sorted({c['blocker'] for c in cases}),
        'cases_with_local_sync_writes':sum(any(e[0] and e[2]==0x04000180 for e in c['io_events']) for c in cases),
        'native_execution':False,'peer_response_selected':False},indent=2))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','run','decoded','out'):p.add_argument('--'+n,type=Path,required=True)
    investigate(p.parse_args())
