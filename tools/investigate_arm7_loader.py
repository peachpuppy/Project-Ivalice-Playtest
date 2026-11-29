"""Bounded offline ARM7 loader evidence. Never linked into native execution."""
import argparse
import csv
import json
from pathlib import Path
from arm9_memory_probe import private_paths
from arm9_init_reference import evaluate
from probe_arm9_translation import digest


def investigate(args):
    private_paths(args.private_root,[args.analysis,args.out])
    if args.out.exists():raise RuntimeError('Fresh private output required')
    meta=json.loads((args.analysis/'startup-ipc-private.json').read_text());image=(args.analysis/'main-arm7-private.bin').read_bytes()
    if digest(args.analysis/'main-arm7-private.bin')!=meta['image_sha256']:raise ValueError('ARM7 snapshot differs')
    with (args.analysis/'arm7-arm-private.tsv').open() as stream:
        rows=[{k:v if k=='op' else int(v) for k,v in x.items()} for x in csv.DictReader(stream,delimiter='\t')]
    targets={c['target'] for r in meta['regions'] for c in r['calls']};audit=[];fault={};ime=None
    def io_write(a,w,v):
        nonlocal ime
        if a==0x04000208 and w==4 and not v&1:ime=0;return True
        return False
    def io_read(a,w):return ime if a==0x04000208 and w in (2,4) else None
    try:
        evaluate(rows,[],meta['entry'],0x0f000000,targets,image,meta['image_base'],initial_sp=None,
            analysis_banked_modes=True,allowed_writes=[(0x02000000,0x2000000)],
            audit=audit.append,state_out=fault,io_write=io_write,io_read=io_read,
            analysis_status_contract=lambda v:ime==0 and v&31 in (0x12,0x13,0x1f) and not v&0x20)
        reason='unexpected completion'
    except ValueError as e:reason=str(e)
    fault['counts']=dict(fault['counts']);fault['writes']=list(fault['writes'].items())
    args.out.mkdir(parents=True)
    (args.out/'loader-path-private.json').write_text(json.dumps({'fault':fault,'audit':audit,'reason':reason,
        'scope':'offline analysis from masked System entry and unknown SP; IRQ transitions require local IME=0; supplied no FIQ source; no native execution'},indent=2)+'\n')
    print(json.dumps({'analysis_only':True,'counts':fault['counts'],'blocker':reason},indent=2))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','analysis','out'):p.add_argument('--'+n,type=Path,required=True)
    investigate(p.parse_args())
