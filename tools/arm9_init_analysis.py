"""Private static initialization-route evidence, not a game boot or interpreter."""
import argparse
from collections import Counter,deque
import csv
import json
from pathlib import Path
import struct
from arm9_memory_probe import private_paths,BASE,SIZE
from probe_arm9_translation import ROM_SHA256,digest

ENTRY=0x02000800


def region(rows,start,maximum=192):
    indexed={r['pc']:r for r in rows};pending=[start];seen=set();calls=[];exits=[];memory=[]
    while pending and len(seen)<maximum:
        pc=pending.pop()
        if pc in seen:continue
        if pc not in indexed:
            exits.append({'kind':'outside_main','target':pc});continue
        seen.add(pc);r=indexed[pc];op=r['op'].lower();conditional=r['cond']!=14
        if op in ('ldr','str','ldrh','strh','ldrb','strb','ldm','stm'):memory.append(r)
        if r['undefined']:
            exits.append({'kind':'undefined','site':pc});continue
        if r['call'] and not r['indirect']:
            calls.append({'site':pc,'target':r['target'],'conditional':conditional});pending.append(pc+4)
        elif r['ret']:
            exits.append({'kind':'return_shape','site':pc})
            if conditional:pending.append(pc+4)
        elif op=='b':
            pending.append(r['target'])
            if conditional:pending.append(pc+4)
        elif r['pcwrite']:
            exits.append({'kind':'indirect_pc_write','site':pc,'op':op})
            if conditional:pending.append(pc+4)
        else:pending.append(pc+4)
    return {'start':start,'visited':sorted(seen),'calls':calls,'exits':exits,'memory':memory,
            'instruction_categories':dict(Counter(indexed[p]['op'].lower() for p in seen)),
            'budget_exhausted':bool(pending),'ownership':'static path candidate, not proved runtime reachability'}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for key in ('private-root','rom','decoded','out'):parser.add_argument('--'+key,type=Path,required=True)
    args=parser.parse_args();rom,saved,out=private_paths(args.private_root,[args.rom,args.decoded,args.out])
    if out.exists():raise RuntimeError('Fresh private output required')
    if rom.stat().st_size!=134217728 or digest(rom)!=ROM_SHA256:raise RuntimeError('ROM identity mismatch')
    with rom.open('rb') as stream:
        header=stream.read(64)
        if struct.unpack_from('<4I',header,0x20)!=(0x4000,ENTRY,BASE,SIZE):raise RuntimeError('ARM9 layout mismatch')
        stream.seek(0x4000);image=stream.read(SIZE)
    with saved.open() as stream:
        rows=[{k:v if k=='op' else int(v) for k,v in row.items()} for row in csv.DictReader(stream,delimiter='\t')]
    if len(rows)*4!=SIZE or any(r['pc']!=BASE+i*4 or r['raw']!=struct.unpack_from('<I',image,i*4)[0] for i,r in enumerate(rows)):
        raise RuntimeError('Decoder provenance mismatch')
    entry=region(rows,ENTRY)
    targets=sorted({c['target'] for c in entry['calls'] if BASE<=c['target']<BASE+SIZE})
    children=[region(rows,target) for target in targets]
    out.mkdir(parents=True)
    (out/'startup-path-private.json').write_text(json.dumps({'entry':entry,'children':children},indent=2)+'\n')
    summaries=[]
    for child in children:
        categories=child['instruction_categories']
        summaries.append({'instructions_seen':len(child['visited']),'direct_call_sites':len(child['calls']),
                          'categories':categories,'exit_categories':sorted({e['kind'] for e in child['exits']}),
                          'budget_exhausted':child['budget_exhausted']})
    summary={'rom_identity':'PASS','entry_instructions_seen':len(entry['visited']),
             'entry_categories':entry['instruction_categories'],'entry_direct_calls':len(entry['calls']),
             'entry_exit_categories':sorted({e['kind'] for e in entry['exits']}),
             'in_image_direct_children':summaries,'execution_attempted':False,'evidence_directory':str(out)}
    (out/'summary.json').write_text(json.dumps(summary,indent=2)+'\n')
    print(json.dumps(summary,indent=2))


if __name__=='__main__':main()
