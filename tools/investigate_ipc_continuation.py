"""Investigate the ARM9 IPC continuation without inventing device reads.

Control writes are symbolic state transformations for analysis only. CPU state
is not affected by FIFO IRQ latches while the established CPSR mask stays set.
"""
import argparse
import csv
import json
from pathlib import Path
from arm9_memory_probe import private_paths,BASE
from arm9_callback_analysis import function_region,main_ram_address
from arm9_init_reference import evaluate
from probe_arm9_translation import digest
from native_probe_paths import native_init_executable


def investigate(args):
    private_paths(args.private_root,[args.run,args.decoded,args.out]+([args.ime_certificate] if args.ime_certificate else []))
    if args.out.exists():raise RuntimeError('Fresh private output required')
    result=json.loads((args.run/'result.json').read_text())
    if not result['native_verified'] or digest(native_init_executable(args.run))!=result['executable_sha256']:
        raise RuntimeError('Accepted evidence differs')
    image=(args.run/'main-image-private.bin').read_bytes();plan=json.loads((args.run/'post-plan-private.json').read_text())
    case=json.loads((args.run/'loader-reference-private.json').read_text())['cases'][0]
    with args.decoded.open() as stream:rows={int(x['pc']):{k:v if k=='op' else int(v) for k,v in x.items()} for x in csv.DictReader(stream,delimiter='\t')}
    admitted={r['pc']:r for r in plan['rows']};targets=set(plan['call_targets']);regions=[]
    def add(address):
        region=function_region(rows,address,512)
        for r in region['rows']:
            live=bytes(dict(case['write_bytes']).get(r['pc']+i,image[r['pc']+i-BASE] if BASE<=r['pc']+i<BASE+len(image) else 0) for i in range(4))
            if int.from_bytes(live,'little')!=r['raw']:raise ValueError('runtime instruction provenance differs')
            admitted[r['pc']]=r
        regions.append(region);targets.add(address)
    add(plan['stop']);fault={};audit=[];writes=[]
    ime=None
    if args.ime_certificate:
        cert=json.loads(args.ime_certificate.read_text())
        if not cert['verified'] or cert.get('final_ime_values')!=[0] or cert.get('certificate_source_sha256')!=digest(Path(__file__).with_name('certify_arm9_ipc_entry.py')) or cert['run_sha256']!=digest(args.run/'result.json') or cert['prefix_source_sha256']!=digest(Path(__file__).with_name('arm9_loader_state.py')):raise ValueError('IME certificate differs')
        ime=cert['ime']
    from ipc_reference import IpcReference,parameter_seed
    model=IpcReference(parameter_seed(args.parameter_case)) if args.parameter_case is not None else None
    def io_read(a,w):
        if model is not None and a in (0x04000184,0x04000208,0x04000210,0x04000214):return model.access(0,a,w)
        if a==0x04000208 and w in (2,4):return ime
        return None
    def io_write(a,w,v):
        nonlocal ime
        if model is not None and a in (0x04000184,0x04000208,0x04000210,0x04000214):
            if a==0x04000208 and v&1:raise ValueError('interrupt master enable requires delivery contract')
            model.access(0,a,w,v);writes.append({'address':a,'width':w,'value':v});return True
        if a==0x04000208 and w in (2,4) and ime is not None:
            if v&1:raise ValueError('interrupt master enable requires delivery contract')
            ime=0;writes.append({'address':a,'width':w,'value':v});return True
        if a==0x04000184 and w==2:
            if v&~0xc70f:raise ValueError('unsupported FIFO control request')
            writes.append({'address':a,'width':w,'value':v});return True
        return False
    for _ in range(32):
        fault={};audit=[];writes=[]
        if args.parameter_case is not None:model=IpcReference(parameter_seed(args.parameter_case))
        try:
            evaluate(list(admitted.values()),[],plan['stop'],0x0f000000,targets,image,BASE,
                initial_regs={i:v for i,v in enumerate(case['registers'])},initial_psr=case['flags'],
                initial_memory=dict(case['write_bytes']),initial_frames=case['pending_returns'],
                allowed_writes=plan['allowed_write_ranges']+[(BASE,0x400000),(0x027e0000,0x4000),(0x01ff8000,0x8000)],address_mapper=main_ram_address,
                tail_targets=plan['extensions']['tails'],computed_targets=plan['extensions']['computed'],
                masked_psr=True,state_out=fault,audit=audit.append,io_write=io_write,io_read=io_read)
            reason='unexpected completion';break
        except ValueError as e:
            reason=str(e)
            if reason=='unresolved control-flow target':
                if fault['pc'] in rows:add(fault['pc']);continue
            if reason=='unknown call target':
                from arm9_pair_reference import branch_target
                target=branch_target(rows[fault['pc']]['raw'],fault['pc'])
                if target in rows:add(target);continue
            break
    fault['counts']=dict(fault['counts']);fault['writes']=list(fault['writes'].items())
    args.out.mkdir(parents=True)
    record={'accepted_run_sha256':digest(args.run/'result.json'),'entry':plan['stop'],'case':case,'regions':regions,
            'rows':list(admitted.values()),'call_targets':sorted(targets),'fault':fault,'audit':audit,'control_writes':writes,'blocker':reason,
            'scope':'analysis; parameterized state if explicitly selected, not proof of live boot state; no native execution',
            'parameter_case':args.parameter_case,'ipc_trace':model.trace if model else [],'ipc_final':model.s if model else None}
    (args.out/'continuation-private.json').write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({'analysis_only':True,'continuation_counts':fault['counts'],'new_regions':len(regions),'symbolic_control_writes':len(writes),'blocker':reason},indent=2))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','run','decoded','out'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--ime-certificate',type=Path)
    p.add_argument('--parameter-case',type=int,choices=(0,1))
    investigate(p.parse_args())
