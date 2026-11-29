"""Investigate an opaque ARM7 entry copy and downstream dependencies privately.

No source bytes are invented; a proved copy summary preserves unknown data.
Resumption is offline dependency analysis, never native admission/peer service.
"""
import argparse
import csv
import json
from pathlib import Path
import struct
from arm9_memory_probe import private_paths
from arm9_init_reference import evaluate
from entry_copy_contract import word_copy_summary,arm7_main_ram_address
from probe_arm9_translation import digest


def investigate(args):
    private_paths(args.private_root,[args.analysis,args.prefix,args.arm9_run,args.out])
    if args.out.exists():raise RuntimeError('Fresh private evidence required')
    meta=json.loads((args.analysis/'startup-ipc-private.json').read_text());image=(args.analysis/'main-arm7-private.bin').read_bytes()
    if digest(args.analysis/'main-arm7-private.bin')!=meta['image_sha256']:raise ValueError('ARM7 snapshot differs')
    prefix=json.loads((args.prefix/'loader-path-private.json').read_text());initial=prefix['fault']
    with (args.analysis/'arm7-arm-private.tsv').open() as stream:
        indexed={int(r['pc']):{k:v if k=='op' else int(v) for k,v in r.items()} for r in csv.DictReader(stream,delimiter='\t')}
    summary=word_copy_summary(list(indexed.values()),initial['pc'],initial['registers'],set(initial['known_registers']),initial['flags'],arm7_main_ram_address)
    a,n=summary['physical_destination'],summary['size']
    if a<meta['image_base']+len(image) and meta['image_base']<a+n:raise ValueError('opaque output would invalidate loaded-image reads')
    steps=[e['pc'] for e in prefix['audit'] if e['kind']=='instruction'][:-1]
    def literal_origin(register):
        for pc in reversed(steps):
            w=indexed[pc]['raw']
            if w&0x0f7f0000==0x051f0000 and (w>>12)&15==register:
                a=pc+8+((w&4095) if w&(1<<23) else -(w&4095))
                if not meta['image_base']<=a<=meta['image_base']+len(image)-4:raise ValueError('origin literal outside image')
                return {'pc':pc,'raw':w,'literal_address':a,'value':struct.unpack_from('<I',image,a-meta['image_base'])[0]}
            if indexed[pc]['op'] not in ('str','cmp','msr','b') and (w>>12)&15==register:raise ValueError('origin requires nonliteral dataflow proof')
        raise ValueError('origin not established')
    load=indexed[initial['pc']]['raw'];store=indexed[initial['pc']+4]['raw']
    origins={'source':literal_origin((load>>16)&15),'destination':literal_origin((store>>16)&15)}
    if origins['source']['value']!=summary['source'] or origins['destination']['value']!=summary['destination']:raise ValueError('literal origin/value mismatch')
    old=json.loads((args.arm9_run/'loader-reference-private.json').read_text())['cases'][0];arm9_image=(args.arm9_run/'main-image-private.bin').read_bytes();arm9_writes=dict(old['write_bytes'])
    a=summary['physical_source'];n=summary['size']
    supplied={'ARM7_loaded_bytes':sum(meta['image_base']<=a+i<meta['image_base']+len(image) for i in range(n)),
              'ARM9_loaded_bytes':sum(0x02000000<=a+i<0x02000000+len(arm9_image) for i in range(n)),
              'accepted_ARM9_written_bytes':sum(a+i in arm9_writes for i in range(n))}
    audit=[];fault={};targets={c['target'] for r in meta['regions'] for c in r['calls']}
    known=set(summary['known_registers']);registers=summary['registers'];start=summary['exit']
    # The opaque output has no numeric backing. Reads from it still fail, as do
    # consumption of the unknown data register, SWIs and unknown device reads.
    try:
        evaluate(list(indexed.values()),[],start,0x0f000000,targets,image,meta['image_base'],
            initial_sp=registers[13] if 13 in known else None,initial_psr=summary['flags'],
            initial_regs={r:registers[r] if r in known else None for r in range(16)},
            initial_memory=dict(initial['writes']),analysis_banked_modes=True,initial_frames=initial['frames'],
            allowed_writes=[(0x02000000,0x2000000)],address_mapper=arm7_main_ram_address,
            io_read=lambda a,w:0 if a==0x04000208 and w in (2,4) else None,
            io_write=lambda a,w,v:a==0x04000208 and w in (2,4) and not v&1,
            analysis_status_contract=lambda v:v&31 in (0x12,0x13,0x1f) and not v&0x20,
            audit=audit.append,state_out=fault)
        reason='unexpected completion'
    except ValueError as error:reason=str(error)
    additional_copy=None;second_audit=[]
    if reason=='unknown external memory read':
        try:
            additional_copy=word_copy_summary(list(indexed.values()),fault['pc'],fault['registers'],set(fault['known_registers']),fault['flags'],arm7_main_ram_address)
        except ValueError:pass
    if additional_copy is not None:
        a2=additional_copy['physical_source'];n2=additional_copy['size'];dest2=additional_copy['physical_destination']
        if dest2<meta['image_base']+len(image) and meta['image_base']<dest2+n2:raise ValueError('opaque output would invalidate image-backed reads')
        memory=dict(initial['writes']);memory.update(fault['writes'])
        for a in range(summary['physical_destination'],summary['physical_destination']+summary['size']):memory.pop(a,None)
        for a in range(dest2,dest2+n2):memory.pop(a,None)
        additional_copy['source_coverage']={'ARM7_loaded_bytes':sum(meta['image_base']<=a2+i<meta['image_base']+len(image) for i in range(n2)),
            'ARM9_loaded_bytes':sum(0x02000000<=a2+i<0x02000000+len(arm9_image) for i in range(n2)),
            'accepted_ARM9_written_bytes':sum(a2+i in arm9_writes for i in range(n2))}
        previous_frames=list(fault['frames']);post={};known2=set(additional_copy['known_registers']);regs2=additional_copy['registers']
        def record_second(event):
            if event['kind']=='instruction':event=dict(event,flags=post['flags'])
            second_audit.append(event)
        def write_effect(a,w,v):
            if a==0x04000180 and w==2 and not v&~0x6f0f:
                second_audit.append({'kind':'symbolic_sync_write','address':a,'width':w,'value':v,'peer_irq_effect':'conditional on unknown peer enable'});return True
            return a==0x04000208 and w in (2,4) and not v&1
        try:
            evaluate(list(indexed.values()),[],additional_copy['exit'],0x0f000000,targets,image,meta['image_base'],
                initial_sp=regs2[13] if 13 in known2 else None,initial_psr=additional_copy['flags'],
                initial_regs={r:regs2[r] if r in known2 else None for r in range(16)},initial_memory=memory,initial_frames=previous_frames,
                analysis_banked_modes=True,allowed_writes=[(0x02000000,0x2000000)],address_mapper=arm7_main_ram_address,
                io_read=lambda a,w:0 if a==0x04000208 and w in (2,4) else None,io_write=write_effect,
                analysis_status_contract=lambda v:v&31 in (0x12,0x13,0x1f) and not v&0x20,audit=record_second,state_out=post)
            reason2='unexpected completion'
        except ValueError as error:reason2=str(error)
        fault2=post;fault2['counts']=dict(fault2['counts']);fault2['writes']=list(fault2['writes'].items())
    else:fault2=None;reason2=None
    fault['counts']=dict(fault['counts']);fault['writes']=list(fault['writes'].items())
    record={'copy':summary,'literal_origins':origins,'source_coverage':supplied,'post_summary_fault':fault,'audit':audit,'blocker':reason,
            'additional_copy':additional_copy,'second_summary_fault':fault2,'second_audit':second_audit,'second_blocker':reason2,
            'source_image_sha256':meta['image_sha256'],'no_native_execution':True,'unknown_output_values_supplied':False,
            'scope':'opaque-copy address proof plus offline dependency analysis; no actual copied bytes, live state or ordering proved'}
    args.out.mkdir(parents=True);(args.out/'entry-provenance-private.json').write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({'copy_bytes':summary['size'],'copy_values_unknown':True,'source_coverage':supplied,
        'post_summary_counts':fault['counts'],'blocker':reason,'additional_copy_bytes':additional_copy['size'] if additional_copy else None,
        'second_summary_counts':fault2['counts'] if fault2 else None,'second_blocker':reason2,'native_execution':False},indent=2))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','analysis','prefix','arm9-run','out'):p.add_argument('--'+n,type=Path,required=True)
    investigate(p.parse_args())
