"""Prepare initialization expectations. Defaults are authored, never game data.

Original callers must validate private paths before passing their inputs here.
The offline raw-word reference produces data, never a runtime fallback.
"""
import argparse
import json
from pathlib import Path
import struct
from arm9_init_reference import evaluate
from arm9_pair_reference import branch_target
from prepare_authored_pair import vector
from probe_arm9_function import abi_globals

ENTRY=0x02010000
STOP=ENTRY+32
DEST=0x02180000
WORDS=[0xE59F0038,0xE59F1038,0xE3A02000,0xEA000000,
       0x34802004,0xE1500001,0x3AFFFFFC,0xE3A03007]


def authored():
    image=bytearray(72)
    struct.pack_into('<8I',image,0,*WORDS)
    struct.pack_into('<2I',image,64,DEST,DEST+256)
    return [{'pc':ENTRY+4*i,'raw':w} for i,w in enumerate(WORDS)],image


def blocks(rows,entry,stop):
    """Admit explicit ARM basic blocks, branches only; no guessed functions."""
    indexed={r['pc']:r['raw'] for r in rows}
    if len(indexed)!=len(rows) or not 1<=len(rows)<=256 or entry not in indexed or stop in indexed:
        raise ValueError('invalid region/checkpoint')
    leaders={entry};edges=[]
    for pc,w in indexed.items():
        if pc%4 or w>>28==15:raise ValueError('unaligned/extension code')
        if w&0x0e000000==0x0a000000:
            if w&(1<<24):raise ValueError('calls require a separate admission contract')
            target=branch_target(w,pc)
            leaders.add(target)
            if w>>28!=14:leaders.add(pc+4)
        elif w&0x0c000000==0x04000000:
            rn=(w>>16)&15;rd=(w>>12)&15
            if w&(1<<25) or w&(1<<22) or rd>=13 or rn in (13,14):raise ValueError('unadmitted memory form')
            if rn==15 and (not w&(1<<20) or not w&(1<<24) or w&(1<<21)):raise ValueError('mutable PC memory base')
        elif w&0x0c000000==0 and w&0x90!=0x90:
            op=(w>>21)&15;rd=(w>>12)&15;rn=(w>>16)&15
            if op not in (10,13,14) or (op==10)!=bool(w&(1<<20)):raise ValueError('unadmitted data/flags form')
            if op!=10 and rd>=13:raise ValueError('unadmitted CPU state write')
            if op!=13 and rn>=13:raise ValueError('unadmitted CPU source')
            if not w&(1<<25) and (w&(1<<4) or (w&15)>=13):raise ValueError('unadmitted shifted source')
        else:raise ValueError('unadmitted instruction/service')
    if any(p!=stop and p not in indexed for p in leaders):raise ValueError('branch outside admitted graph')
    result={};owned=set()
    for start in sorted(leaders-{stop}):
        pc=start;body=[]
        while pc in indexed:
            if pc in owned:raise ValueError('overlapping basic blocks')
            w=indexed[pc];owned.add(pc);body.append(w)
            if w&0x0e000000==0x0a000000:
                edges.append((start,branch_target(w,pc)))
                if w>>28!=14:edges.append((start,pc+4))
                break
            pc+=4
            if pc in leaders or pc==stop:
                edges.append((start,pc));break
        else:raise ValueError('missing fallthrough instruction')
        result[start]=body
    if owned!=set(indexed):raise ValueError('unowned instructions')
    return result,sorted(set(edges))


def prepare(folder,header,rows,image,base,entry,stop,authored_cases=False):
    folder.mkdir(parents=True,exist_ok=True)
    bodies,edges=blocks(rows,entry,stop)
    all_cases=[];lines=[];literals=None;ranges=None
    variants=[(0xDF,0xA5,False),(0xF00000DF,0x3C,False)]
    if authored_cases:variants.append((0x200000DF,0x96,True))
    for index,(psr,poison,empty) in enumerate(variants):
        data=bytearray(image)
        if empty:struct.pack_into('<I',data,68,DEST)
        trace=folder/('reference-steps-{}.bin'.format(index))
        with trace.open('wb') as stream:
            result=evaluate(rows,[],entry,stop,0,data,base,pattern=poison,initial_psr=psr,trace=stream)
        if not result['all_written_bytes_zero']:raise ValueError('experiment requires closed-form zero effect')
        cells={r['address']:r['value'] for r in result['reads']}
        if any(r['width']!=4 for r in result['reads']):raise ValueError('word-only experiment')
        if literals is None:literals=cells;ranges=result['write_ranges']
        if set(cells)!=set(literals):raise ValueError('varying literal footprint')
        if not empty and result['write_ranges']!=ranges:raise ValueError('varying write footprint')
        # Every load is immutable input; reject aliasing with output/code.
        for a in cells:
            if a%4 or any(b<=a+3 and a<b+n for b,n in ranges):raise ValueError('literal/output overlap')
            if any(r['pc']<=a+3 and a<r['pc']+4 for r in rows):raise ValueError('literal/code overlap')
        fields=[str(psr)+'u',str(poison)+'u',str(int(not empty))+'u',vector(result['registers']),
                str(result['flags'])+'u',str(result['counts']['instructions'])+'u',
                str(result['counts'].get('memory_reads',0))+'u',str(result['counts'].get('memory_writes',0))+'u',
                json.dumps(trace.resolve().as_posix()),vector([cells[a] for a in sorted(cells)])]
        lines.append('{'+','.join(fields)+'},')
        all_cases.append(result)
    if not ranges or len(ranges)>4 or sum(n for _,n in ranges)>1024*1024:raise ValueError('invalid output footprint')
    if any(b%4 or n%4 or not 0x02000000<=b<b+n<=0x02400000 for b,n in ranges):raise ValueError('requires main RAM word ranges')
    definitions={'INIT_ENTRY':entry,'INIT_STOP':stop,'INIT_SP':all_cases[0]['initial_sp'],
                 'INIT_MAX_STEPS':max(c['counts']['instructions'] for c in all_cases)+32,
                 'INIT_LITERAL_COUNT':len(literals),'INIT_REGION_COUNT':len(ranges)}
    if not 0<len(literals)<=16:raise ValueError('literal budget')
    config='#pragma once\nextern const NdsDispatchEntry g_dispatch_native_arm9_init[];\nextern const unsigned g_dispatch_native_arm9_init_len;\n'
    config+=''.join('#define {} {}u\n'.format(k,v) for k,v in definitions.items())
    config+='static const uint32_t literal_addresses[]={'+','.join(str(a)+'u' for a in sorted(literals))+'};\n'
    config+='static const uint32_t region_specs[][2]={'+','.join(vector([a,n]) for a,n in ranges)+'};\n'
    config+='static const uint32_t admitted_edges[][2]={'+','.join(vector(e) for e in edges)+'};\n'
    (folder/'probe_config.h').write_text(config)
    (folder/'init_cases.inc').write_text('\n'.join(lines)+'\n')
    (folder/'reference-cases-private.json').write_text(json.dumps(all_cases,indent=2)+'\n')
    (folder/'abi_globals.inc').write_text(abi_globals(header.read_text(encoding='utf-8')))
    return bodies,all_cases


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out',type=Path,required=True)
    parser.add_argument('--runtime-header',type=Path,required=True)
    args=parser.parse_args();rows,image=authored()
    prepare(args.out,args.runtime_header,rows,image,ENTRY,ENTRY,STOP,True)
