"""Read-only main-image IPC evidence; private listings are never printed.

Static call paths and literal references are candidates, not live-state proof.
"""
import argparse
import json
from pathlib import Path
import struct
from arm9_memory_probe import private_paths,decode
from arm9_init_analysis import region
from probe_arm9_translation import digest,ROM_SHA256


def literal_references(image,base,rows):
    result=[]
    for r in rows:
        w=r['raw'];pc=r['pc']
        if w&0x0f7f0000!=0x051f0000:continue
        a=pc+8+((w&4095) if w&(1<<23) else -(w&4095))
        if not base<=a<=base+len(image)-4:continue
        value=struct.unpack_from('<I',image,a-base)[0]
        if value in (0x04000180,0x04000184,0x04000188,0x04100000):
            result.append({'pc':pc,'literal':a,'value':value,'evidence':'literal reference only'})
    return result


def investigate(args):
    private_paths(args.private_root,[args.rom,args.out])
    if args.out.exists():raise RuntimeError('Fresh private evidence required')
    if digest(args.rom)!=ROM_SHA256:raise RuntimeError('ROM identity differs')
    with args.rom.open('rb') as stream:
        header=stream.read(64);offset,entry,base,size=struct.unpack_from('<4I',header,0x30)
        if not size or size>2*1024*1024 or entry%4 or not base<=entry<base+size or offset+size>args.rom.stat().st_size:
            raise RuntimeError('Unsupported main ARM7 layout')
        stream.seek(offset);image=stream.read(size)
    args.out.mkdir(parents=True)
    (args.out/'main-arm7-private.bin').write_bytes(image)
    rows=decode(args.decoder,image,base,output=args.out/'arm7-arm-private.tsv');indexed={r['pc']:r for r in rows}
    pending=[entry];regions={}
    while pending and len(regions)<128:
        target=pending.pop()
        if target in regions or target not in indexed:continue
        record=region(rows,target,256);regions[target]=record
        pending += [c['target'] for c in record['calls'] if c['target'] not in regions and c['target'] in indexed]
    literals=literal_references(image,base,rows)
    candidates=[]
    for x in literals:
        owners=[a for a,r in regions.items() if x['pc'] in r['visited']]
        candidates.append(dict(x,static_candidate_entries=owners))
    record={'image_base':base,'image_size':size,'entry':entry,'image_sha256':__import__('hashlib').sha256(image).hexdigest(),
            'regions':list(regions.values()),'ipc_literal_references':candidates,'remaining_static_targets':pending,
            'caveat':'ARM decode of data can resemble instructions; no function ownership, input state, chronology or execution proved'}
    (args.out/'startup-ipc-private.json').write_text(json.dumps(record,indent=2)+'\n')
    summary={'rom_identity':'PASS','arm7_main_bytes':size,'static_regions_examined':len(regions),
             'ipc_literal_candidates':len(literals),'ipc_literals_on_static_entry_candidates':sum(bool(x['static_candidate_entries']) for x in candidates),
             'execution_attempted':False,'static_budget_exhausted':bool(pending)}
    (args.out/'summary.json').write_text(json.dumps(summary,indent=2)+'\n');print(json.dumps(summary,indent=2))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','rom','out'):p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--decoder',type=Path,default=Path(__file__).resolve().parents[1]/'build/portable-windows/Release/arm9_decode_stream.exe')
    investigate(p.parse_args())
