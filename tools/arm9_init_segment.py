"""Admit a post-loader memory-initialization segment; hardware boundaries stay opaque."""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
from arm9_init_reference import evaluate
from arm9_memory_probe import private_paths,BASE,SIZE


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for key in ('private-root','route','decoded','image','out'):parser.add_argument('--'+key,type=Path,required=True)
    args=parser.parse_args();route_path,saved,image_path,out=private_paths(args.private_root,[args.route,args.decoded,args.image,args.out])
    if out.exists():raise RuntimeError('Fresh private output required')
    route=json.loads(route_path.read_text());image=image_path.read_bytes()
    with saved.open() as stream:rows=[{k:v if k=='op' else int(v) for k,v in r.items()} for r in csv.DictReader(stream,delimiter='\t')]
    visited=sorted(route['entry']['visited']);indexed={r['pc']:r for r in rows}
    segments=[];current=[];previous=None
    barriers={'bl','msr','mcr','mrc','swi','bx'}
    for pc in visited:
        r=indexed[pc]
        if previous is not None and pc!=previous+4:current=[]
        if r['op'].lower() in barriers or (r['pcwrite'] and r['op'].lower()!='b'):
            if current:segments.append((current,r))
            current=[]
        else:current.append(r)
        previous=pc
    found=[];failures=Counter();trials=[]
    for body,boundary in segments:
        if not any(r['op'].lower() in ('str','stm') for r in body):continue
        try:
            reference=evaluate(body,[],body[0]['pc'],boundary['pc'],0,image,BASE)
            if not reference['write_ranges']:raise ValueError('no write footprint')
            if not reference['all_written_bytes_zero']:raise ValueError('not closed-form zero initialization')
            if reference['counts']['instructions']<20:raise ValueError('insufficient connected work')
            found.append({'entry':body[0]['pc'],'stop':boundary['pc'],'rows':body,'stop_row':boundary,
                          'reference':reference,'entry_condition':'explicit post-loader ARM System state with IRQ/FIQ masked; image preloaded; no undefined input registers'})
        except ValueError as e:
            failures[str(e)]+=1;trials.append({'entry':body[0]['pc'],'stop':boundary['pc'],'blocker':str(e)})
    out.mkdir(parents=True)
    (out/'segments-private.json').write_text(json.dumps({'candidates':found,'rejected':trials},indent=2)+'\n')
    summary={'admitted_segments':len(found),'rejected_categories':dict(failures),'admitted':[{
        'static_instructions':len(c['rows']),'dynamic_instructions':c['reference']['counts']['instructions'],
        'writes':c['reference']['counts'].get('memory_writes',0),'back_edges':c['reference']['counts'].get('back_edges',0),
        'zeroed_range_sizes':[n for _,n in c['reference']['write_ranges']],
        'stop_category':c['stop_row']['op'].lower(),'input_register_dependencies':'none beyond explicit PC/LR/SP state'} for c in found],
        'evidence_directory':str(out),'execution_attempted':False}
    (out/'summary.json').write_text(json.dumps(summary,indent=2)+'\n');print(json.dumps(summary,indent=2))


if __name__=='__main__':main()
