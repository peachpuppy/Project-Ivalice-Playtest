"""Independent conditional ordering oracle using saved original evidence only.

No translation, native execution, BIOS service or timing claim. Game evidence
and results may only be stored in the explicit private directory.
"""
import argparse
from copy import deepcopy
import json
from pathlib import Path
from arm9_memory_probe import private_paths
from arm9_init_reference import evaluate
from arm9_pair_reference import branch_target
from ipc_reference import IpcReference
from probe_arm9_translation import digest


def sync_exit(rows):
    edges=[r for r in rows if r['raw']>>28==0 and r['raw']&0x0f000000==0x0a000000
           and branch_target(r['raw'],r['pc'])<r['pc']]
    if len(edges)!=1:raise ValueError('poll exit requires one independently reviewed equality back edge')
    return edges[0]['pc']+4


def audit(args):
    root=args.saved_root;out=args.out
    paths={k:root/v for k,v in {
        'peer':'arm7-sync-entry-20261102-04/sync-entry-private.json',
        'wait':'startup-sync-analysis-20261102-03/sync-counterfactual-private.json',
        'image':'ipc-arm9-native-20261102-02/main-image-private.bin',
        'cases':'ipc-arm9-native-20261102-02/loader-reference-private.json'}.items()}
    private_paths(args.private_root,list(paths.values())+[out])
    if out.exists():raise ValueError('fresh private ordering report required')
    load=lambda k:json.loads(paths[k].read_text());inputs={k:digest(p) for k,p in paths.items()}
    peer=load('peer');wait=load('wait');rows=wait['regions'][0]['rows'];stop=sync_exit(rows)
    image=paths['image'].read_bytes();reports=[]
    for i,case in enumerate(load('cases')['cases']):
        arm7=peer['reports'][i]
        if arm7['stop_reason']!='first synchronization store completed':raise ValueError('peer entry not established')
        for order in ('baseline-before-peer','peer-before-baseline'):
            model=IpcReference(case['ipc_final']);state={};trace=[]
            memory=dict(case['write_bytes']);initial={i:v for i,v in enumerate(case['registers'])}
            def run(begin,end,regs,flags,frames,limit):
                nonlocal state
                state={}
                return evaluate(rows,[],begin,end,[],image,0x02000000,initial_regs=regs,initial_sp=regs[13],
                    initial_psr=flags,initial_memory=memory,initial_frames=frames,state_out=state,
                    audit=trace.append,allow_suspended=True,step_limit=limit,
                    io_read=lambda a,w:model.access(0,a,w) if a==0x04000180 else None,
                    io_write=lambda a,w,v:write(a,w,v))
            def write(a,w,v):
                if a!=0x04000180:return False
                model.access(0,a,w,v);return True
            before=initial[15]
            if order=='baseline-before-peer':
                run(before,before+4,initial,case['flags'],case['pending_returns'],1)
                initial=dict(enumerate(state['registers']));before=state['pc'];flags=state['flags'];frames=list(state['frames'])
            else:flags=case['flags'];frames=case['pending_returns']
            # Replay actual saved peer effects, not a fabricated acknowledgement.
            # This ordering has no ARM9 store before the peer event. Sync reads
            # have no side effect beyond the shared bounded event counter.
            for e in arm7['ipc_events']:
                if e['kind']=='io_write':model.access(1,e['address'],e['width'],e['value'])
                elif model.access(1,e['address'],e['width'])!=e['value']:raise ValueError('peer observed different device state')
            # The wait itself only reads IPC. Main-memory effects from the peer
            # cannot be silently supplied as an ARM9 memory reset.
            reason='poll exit reached'
            try:run(before,stop,initial,flags,frames,512)
            except ValueError as error:reason=str(error)
            expected='poll exit reached' if order=='baseline-before-peer' else 'reference instruction budget'
            if reason!=expected:raise ValueError('independent ordering expectation disagrees')
            state['writes']=list(state['writes'].items());state['counts']=dict(state['counts'])
            reports.append({'case':i,'order':order,'reason':reason,'state':state,'audit':trace,
                'ipc_trace':model.trace,'ipc_final':model.s,'supplied_wram_mode':3,
                'native_execution':False,'actual_boot_order_proved':False})
    out.mkdir(parents=True)
    (out/'sync-order-private.json').write_text(json.dumps({'inputs':inputs,'reports':reports,
        'tool_sha256':digest(Path(__file__)),'native_execution':False},indent=2)+'\n')
    print(json.dumps({'offline_only':True,'outcomes':[{'case':r['case'],'order':r['order'],'reason':r['reason']} for r in reports]},indent=2))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','saved-root','out'):p.add_argument('--'+n,type=Path,required=True)
    audit(p.parse_args())
