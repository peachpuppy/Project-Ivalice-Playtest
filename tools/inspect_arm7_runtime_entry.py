"""Map and investigate actual copied ARM7 entry bytes, keeping evidence private.

No opaque boot input, IRQ state or peer reply is supplied. Offline only.
"""
import argparse
import hashlib
import json
from pathlib import Path
from arm9_memory_probe import private_paths,decode
from arm9_callback_analysis import function_region
from arm9_init_reference import evaluate
from arm9_pair_reference import branch_target
from entry_copy_contract import arm7_main_ram_address,opaque_push_summary
from copied_word_provenance import copied_word_sources
from probe_arm9_translation import digest
from ipc_reference import IpcReference,parameter_seed


def investigate(args):
    if getattr(args,'device_state',None) and args.device_case is not None:raise ValueError('choose one complete device starting state')
    private_paths(args.private_root,[args.analysis,args.prefix,args.provenance,args.out]+([args.device_state] if getattr(args,'device_state',None) else []))
    if args.out.exists():raise RuntimeError('Fresh private evidence required')
    meta=json.loads((args.analysis/'startup-ipc-private.json').read_text());image=(args.analysis/'main-arm7-private.bin').read_bytes()
    if digest(args.analysis/'main-arm7-private.bin')!=meta['image_sha256']:raise ValueError('main snapshot differs')
    record=json.loads((args.provenance/'entry-provenance-private.json').read_text());state=record['second_summary_fault']
    if record['second_blocker']!='unknown tail target':raise ValueError('ARM7 handoff not established')
    branch=next(e for e in reversed(record['second_audit']) if e['kind']=='instruction')
    if branch['raw']&0x0ffffff0!=0x012fff10:raise ValueError('handoff encoding differs')
    entry=state['registers'][branch['raw']&15]
    if entry&3:raise ValueError('handoff mode requires separate analysis')
    mapping,written=copied_word_sources(record['second_audit'],image,meta['image_base'])
    memory=dict(json.loads((args.prefix/'loader-path-private.json').read_text())['fault']['writes']);memory.update(state['writes'])
    # The two opaque destinations are absent from numeric memory. Never retain
    # a previous initialized byte where an unknown copy would overwrite it.
    for copy in (record['copy'],record['additional_copy']):
        for a in range(copy['physical_destination'],copy['physical_destination']+copy['size']):memory.pop(a,None)
    args.out.mkdir(parents=True);indexed={};targets=set();regions=[];maps=[]
    def add(address):
        if address&3:raise ValueError('Thumb entry not admitted by ARM reference')
        size=0
        while size<2048 and address+size in mapping:size+=1
        size &=~3
        if size<4:raise ValueError('target lacks original-byte copy provenance')
        data=bytes(memory[address+i] for i in range(size))
        for i,b in enumerate(data):
            source=mapping[address+i]['source']
            if image[source-meta['image_base']]!=b:raise ValueError('runtime/source copy bytes differ')
        facts=decode(args.decoder,data,address,output=args.out/('runtime-arm-{}.tsv'.format(len(maps))))
        maps.append({'runtime_address':address,'mode':'arm','size':size,'runtime_sha256':hashlib.sha256(data).hexdigest(),
                     'name':'arm7_copied_region_'+format(address,'08x'),'source_image_sha256':meta['image_sha256'],
                     'byte_sources':[mapping[address+i]['source'] for i in range(size)],'confidence':'copy-dataflow verified; candidate code region'})
        indexed.update({r['pc']:r for r in facts});region=function_region(indexed,address,512);regions.append(region);targets.add(address)
        return region
    region=add(entry);admitted={r['pc']:r for r in region['rows']};initial={i:v if i in state['known_registers'] else None for i,v in enumerate(state['registers'])};initial[15]=entry
    save=None
    first=admitted[entry]['raw']
    if first&0xffff0000==0xe92d0000:
        save=opaque_push_summary(first,entry,state['registers'],set(state['known_registers']),arm7_main_ram_address)
        a,n=save['stack_range']
        if any(a<=r['pc']<a+n for r in admitted.values()):raise ValueError('stack/code overlap')
        if a<meta['image_base']+len(image) and meta['image_base']<a+n:raise ValueError('opaque stack overlaps loaded image')
        for address in range(a,a+n):memory.pop(address,None)
        memory.update(save['known_writes']);initial={i:v if i in save['known_registers'] else None for i,v in enumerate(save['registers'])};entry=save['exit']
    opaque={a+i:'unresolved saved entry register' for a,n in (save['unknown_ranges'] if save else []) for i in range(n)}
    stack_top=state['registers'][13];stack_window=(arm7_main_ram_address(stack_top-4096,4096),4096)
    fault={};audit=[];symbolic_writes=[];tails=set()
    for attempt in range(16):
        fault={};audit=[];symbolic_writes=[]
        model=IpcReference(json.loads(args.device_state.read_text())) if getattr(args,'device_state',None) else IpcReference(parameter_seed(args.device_case)) if args.device_case is not None else None
        def read_effect(a,w):
            if model is not None and a in (0x04000184,0x04000208,0x04000210,0x04000214):return model.access(1,a,w)
            return 0 if a==0x04000208 and w in (2,4) else None
        def write_effect(a,w,v):
            if a==0x04000208 and v&1:raise ValueError('interrupt delivery requires explicit contract')
            if model is not None and a in (0x04000180,0x04000184,0x04000208,0x04000210,0x04000214):model.access(1,a,w,v);return True
            if a in (0x04000180,0x04000184) and w==2:
                mask=0x6f0f if a==0x04000180 else 0xc70f
                if v&~mask:raise ValueError('unsupported symbolic IPC write')
                symbolic_writes.append({'address':a,'width':w,'value':v,'device_state':'effect depends on unknown endpoint state'});return True
            if a==0x04000208 and w in (2,4) and not v&1:return True
            return False
        try:
            evaluate(list(admitted.values()),[],entry,0x0f000000,targets,image,meta['image_base'],initial_regs=initial,
                initial_sp=initial[13],initial_psr=state['flags'],initial_memory=memory,initial_frames=state['frames'],
                analysis_banked_modes=True,analysis_status_contract=lambda v:v&31 in (0x12,0x13,0x1f) and not v&0x20,
                allowed_writes=[(0x02000000,0x2000000)],address_mapper=arm7_main_ram_address,
                io_read=read_effect,io_write=write_effect,state_out=fault,audit=audit.append,step_limit=200000,tail_targets=tails,
                analysis_opaque_stack=stack_window,initial_opaque_stack=opaque)
            reason='unexpected completion'
        except ValueError as error:reason=str(error)
        candidate=branch_target(admitted[fault['pc']]['raw'],fault['pc']) if reason=='unknown call target' else fault['pc'] if reason=='unresolved control-flow target' else fault['registers'][admitted[fault['pc']]['raw']&15] if reason=='unknown tail target' else None
        if candidate is not None and candidate not in targets:
            try:
                region=add(candidate)
                if any(r['pc']+i in fault['writes'] or r['pc']+i in fault['opaque_stack'] for r in region['rows'] for i in range(4)):raise ValueError('target overwritten since verified copy')
                admitted.update({r['pc']:r for r in region['rows']})
                if reason=='unknown tail target':tails.add(candidate)
                continue
            except ValueError as e:reason=str(e)
        elif candidate is not None and reason=='unknown tail target' and candidate not in tails:tails.add(candidate);continue
        break
    fault['counts']=dict(fault['counts']);fault['writes']=list(fault['writes'].items())
    result={'entry':entry,'opaque_stack_save':save,'copy_mappings':maps,'mapping_byte_count':len(mapping),'regions':regions,'fault':fault,'audit':audit,
            'symbolic_ipc_writes':symbolic_writes,'tails':sorted(tails),'device_case':args.device_case,
            'counterfactual_io_events':model.trace if model else None,'blocker':reason,'native_execution':False,
            'device_source_sha256':digest(args.device_state) if getattr(args,'device_state',None) else None,
            'scope':'offline dependency analysis after two opaque copies; initial opaque values still unknown; no live peer state or ordering'}
    (args.out/'runtime-entry-private.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps({'mapped_original_bytes':len(mapping),'entry_regions':len(regions),'runtime_counts':fault['counts'],
                      'symbolic_ipc_writes':len(symbolic_writes),'blocker':reason,'native_execution':False},indent=2))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','analysis','prefix','provenance','out'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--decoder',type=Path,default=Path(__file__).resolve().parents[1]/'build/portable-windows/Release/arm9_decode_stream.exe')
    p.add_argument('--device-case',type=int,choices=(0,1))
    p.add_argument('--device-state',type=Path,help='Explicit shared checkpoint device state; never a fabricated peer reply')
    investigate(p.parse_args())
