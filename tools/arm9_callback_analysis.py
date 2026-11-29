"""Investigate post-loader callbacks from saved, verified runtime bytes.

No native execution here. Detailed words, targets, tables and faults stay private.
"""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import struct
from arm9_memory_probe import private_paths,BASE,SIZE,decode
from arm9_init_reference import evaluate
from arm9_pair_reference import branch_target
from arm9_loader_state import coherent_cache_contract,TCM_RANGES
from probe_arm9_translation import digest
from native_probe_paths import native_init_executable


def main_ram_address(address,width):
    if any(a<=address and address+width<=a+n for a,n in TCM_RANGES):return address
    if BASE<=address<0x03000000:
        mapped=BASE+((address-BASE)&0x3fffff)
        if mapped+width>BASE+0x400000:raise ValueError('access crosses main RAM mirror boundary')
        return mapped
    return address


def live_bytes(image,shadow,address,size):
    result=[]
    for a in range(address,address+size):
        if a in shadow:result.append(shadow[a])
        elif BASE<=a<BASE+len(image):result.append(image[a-BASE])
        else:raise ValueError('runtime bytes are not initialized')
    return bytes(result)


def function_region(indexed,start,maximum=256,*,boundary=None):
    pending=[start];seen=set();calls=[];exits=[]
    while pending:
        pc=pending.pop()
        if pc in seen:continue
        if boundary is not None and boundary(pc):
            exits.append({'kind':'boundary','pc':pc});continue
        if len(seen)>=maximum:raise ValueError('function exploration budget')
        if pc not in indexed:raise ValueError('function bytes outside decoded span')
        r=indexed[pc];seen.add(pc);op=r['op'].lower()
        if r['undefined']:exits.append({'kind':'undefined','pc':pc});continue
        if r['call']:
            calls.append({'pc':pc,'target':r['target'],'indirect':r['indirect']});pending.append(pc+4)
        elif r['ret'] or (op=='ldm' and r['regs']&0x8000):
            exits.append({'kind':'return_shape','pc':pc})
            if r['cond']!=14:pending.append(pc+4)
        elif op=='b':
            pending.append(r['target'])
            if r['cond']!=14:pending.append(pc+4)
        elif r['pcwrite']:
            exits.append({'kind':'unresolved_transfer','pc':pc})
            if r['cond']!=14:pending.append(pc+4)
        else:pending.append(pc+4)
    return {'entry':start,'rows':[indexed[p] for p in sorted(seen)],'calls':calls,'exits':exits}


def investigate(args):
    private_paths(args.private_root,[args.run,args.route,args.decoded,args.out])
    if args.out.exists():raise RuntimeError('Fresh private evidence required')
    result=json.loads((args.run/'result.json').read_text())
    if not result['native_verified']:raise ValueError('saved loader not verified')
    exe=native_init_executable(args.run)
    if digest(exe)!=result['executable_sha256']:raise ValueError('saved executable fingerprint differs')
    image=(args.run/'main-image-private.bin').read_bytes()
    case=json.loads((args.run/'loader-reference-private.json').read_text())['cases'][0]
    shadow=dict(case['write_bytes']);entry=case['registers'][15]
    mappings=json.loads((args.run/'copied-range-mappings-private.json').read_text())
    import hashlib
    for m in mappings:
        if hashlib.sha256(live_bytes(image,shadow,m['runtime_address'],m['size'])).hexdigest()!=m['sha256']:
            raise ValueError('copied runtime bytes differ')
    with args.decoded.open() as stream:
        indexed={int(r['pc']):{k:v if k=='op' else int(v) for k,v in r.items()} for r in csv.DictReader(stream,delimiter='\t')}
    route=json.loads(args.route.read_text());remaining=[c for c in route['entry']['calls'] if c['site']>entry]
    functions={};admitted={};targets=set();tails=set();computed=set();events=[];fault={};attempts=[]
    args.out.mkdir(parents=True)
    def add_function(address):
        if address in functions:return
        if address&3:raise ValueError('target mode/alignment requires separate admission')
        if not BASE<=address<BASE+SIZE:
            mapping=next((m for m in mappings if m['runtime_address']<=address<m['runtime_address']+m['size']),None)
            if not mapping:raise ValueError('target outside approved main-image provenance')
            size=min(1024,mapping['runtime_address']+mapping['size']-address)&~3
            facts=decode(args.decoder,live_bytes(image,shadow,address,size),address,output=args.out/('runtime-decode-{}.tsv'.format(len(functions))))
            indexed.update({r['pc']:r for r in facts})
        region=function_region(indexed,address)
        for r in region['rows']:
            if struct.unpack('<I',live_bytes(image,shadow,r['pc'],4))[0]!=r['raw']:
                raise ValueError('decoded word differs from post-loader runtime memory')
            admitted[r['pc']]=r
        functions[address]=region;targets.add(address)
    # Static main entry continuation is supporting evidence, not all bytes/code.
    continuation=[p for p in route['entry']['visited'] if p>=entry]
    for p in continuation:
        r=indexed[p]
        if struct.unpack('<I',live_bytes(image,shadow,p,4))[0]!=r['raw']:raise ValueError('continuation was changed by loader')
        admitted[p]=r
    for c in remaining:add_function(c['target'])
    blocker=None
    for _ in range(64):
        events=[];fault={}
        try:
            reference=evaluate(list(admitted.values()),[],entry,0x0f000000,targets,image,BASE,
                initial_regs={i:v for i,v in enumerate(case['registers'])},initial_psr=case['flags'],initial_memory=shadow,
                allowed_writes=TCM_RANGES+[(BASE,0x400000),(case['initial_sp']-256,256)],audit=events.append,
                cp15_contract=coherent_cache_contract,state_out=fault,address_mapper=main_ram_address,tail_targets=tails,computed_targets=computed,masked_psr=True)
            blocker='unexpected host checkpoint';break
        except ValueError as error:
            reason=str(error);pc=fault.get('pc');row=admitted.get(pc)
            candidate=None
            if row and reason=='unknown call target':candidate=branch_target(row['raw'],pc)
            elif row and reason=='unknown indirect call target':candidate=fault['registers'][row['raw']&15]
            elif row and reason=='unknown tail target':
                candidate=fault['registers'][row['raw']&15];tails.add(candidate)
            elif reason=='unresolved control-flow target':candidate=pc
            elif reason=='computed PC write not admitted':candidate=fault['computed_target'];computed.add(candidate)
            attempts.append({'reason':reason,'pc':pc,'candidate':candidate})
            if candidate is not None and candidate not in functions:
                try:add_function(candidate);continue
                except ValueError as dependency:reason=str(dependency)
            blocker=reason;break
    else:blocker='callback discovery budget'
    fault['counts']=dict(fault.get('counts',{}));fault['writes']=[[a,v] for a,v in sorted(fault.get('writes',{}).items())]
    record={'entry':entry,'functions':list(functions.values()),'rows':list(admitted.values()),'targets':sorted(targets),
            'initial_state':case,'copied_mappings':mappings,'attempts':attempts,'fault':fault,'blocker':blocker,'tail_targets':sorted(tails),'computed_targets':sorted(computed),
            'audit':events,'last_return_events':'see private state/audit; not yet execution admission'}
    (args.out/'callback-analysis-private.json').write_text(json.dumps(record,indent=2)+'\n')
    summary={'analysis_only':True,'subsequent_startup_calls':len(remaining),'candidate_entries_examined':len(functions),
             'distinct_executed_instructions':len({e['pc'] for e in events if e['kind']=='instruction'}),
             'blocker':blocker,'offline_counts':fault['counts'],'evidence_directory':str(args.out)}
    (args.out/'summary.json').write_text(json.dumps(summary,indent=2)+'\n');print(json.dumps(summary,indent=2))


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for key in ('private-root','run','route','decoded','out'):parser.add_argument('--'+key,type=Path,required=True)
    parser.add_argument('--decoder',type=Path,default=Path(__file__).resolve().parents[1]/'build/portable-windows/Release/arm9_decode_stream.exe')
    investigate(parser.parse_args())
