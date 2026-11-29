"""Select connected post-loader candidates from private startup evidence."""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
from arm9_memory_probe import private_paths,BASE,SIZE


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for key in ('private-root','route','decoded','out'):parser.add_argument('--'+key,type=Path,required=True)
    args=parser.parse_args();route_path,decoded,out=private_paths(args.private_root,[args.route,args.decoded,args.out])
    if out.exists():raise RuntimeError('Fresh output required')
    route=json.loads(route_path.read_text())
    with decoded.open() as stream:rows=[{k:v if k=='op' else int(v) for k,v in r.items()} for r in csv.DictReader(stream,delimiter='\t')]
    candidates=[]
    for child in route['children']:
        categories=set(child['instruction_categories'])
        if 'stm' not in categories or not categories<=set(('mov','add','sub','cmp','b','stm','bx')):continue
        target=child['start'];start=min(child['visited']);end=max(child['visited'])+4
        for call in route['entry']['calls']:
            if call['target']!=target:continue
            index=(call['site']-BASE)//4
            def barrier(row):return row['op'].lower() in ('msr','mcr','mrc','swi') or (row['call'] and row['target']!=target) or (row['pcwrite'] and row['op'].lower() not in ('b','bl'))
            before=[i for i in range(max(0,index-40),index) if barrier(rows[i])]
            first=max(before)+1 if before else index
            after=[i for i in range(index+1,min(len(rows),index+80)) if barrier(rows[i])]
            if not after:continue
            last=min(after)
            candidates.append({'entry':rows[first]['pc'],'stop':rows[last]['pc'],'root_rows':rows[first:last],
                               'callee':target,'callee_start':start,'callee_end':end,
                               'callee_rows':rows[(start-BASE)//4:(end-BASE)//4],
                               'root_entry_source':'continuation after statically identified hardware/call boundary',
                               'static_header_entry_call':call,'stop_row':rows[last]})
    out.mkdir(parents=True)
    (out/'candidates-private.json').write_text(json.dumps(candidates,indent=2)+'\n')
    summary={'candidate_count':len(candidates),'candidates':[{'root_instructions':len(c['root_rows']),
        'root_categories':dict(Counter(r['op'].lower() for r in c['root_rows'])),
        'callee_instructions':len(c['callee_rows']),'stop_category':c['stop_row']['op'].lower(),
        'call_sites':sum(r['call'] for r in c['root_rows'])} for c in candidates], 'evidence_directory':str(out)}
    (out/'summary.json').write_text(json.dumps(summary,indent=2)+'\n');print(json.dumps(summary,indent=2))


if __name__=='__main__':main()
