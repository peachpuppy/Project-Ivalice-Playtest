"""Certify the ARM9-local IME bit at the accepted post-loader checkpoint.

This does not establish peer queues, IF latches, firmware state or boot order.
"""
import argparse
import csv
import json
import struct
from pathlib import Path
from arm9_memory_probe import private_paths
from arm9_loader_state import constant_states,prior_state_certificate,call_sp_evidence
from arm9_certificate_inputs import load_arm_rows,validate_arm_rows
from arm9_init_reference import condition
from arm9_pair_reference import branch_target
from probe_arm9_translation import digest
from native_probe_paths import native_init_executable
from arm9_init_reference import evaluate


def dominators(edges,start,stop):
    reachable={start};pending=[start]
    while pending:
        for target in edges.get(pending.pop(),[]):
            if target not in reachable:reachable.add(target);pending.append(target)
    if stop not in reachable:raise ValueError('checkpoint not reachable in certificate graph')
    dom={p:({start} if p==start else set(reachable)) for p in reachable}
    while True:
        changed=False
        for p in reachable-{start}:
            previous=[q for q in reachable if p in edges.get(q,[])]
            value={p}|set.intersection(*(dom[q] for q in previous))
            if value!=dom[p]:dom[p]=value;changed=True
        if not changed:return dom[stop]


def final_ime_values(edges,start,stop,effects):
    """All-path last-write analysis; None denotes an unknown initial/write bit."""
    incoming={start:{None}};pending=[start]
    while pending:
        pc=pending.pop()
        if pc==stop:continue
        result=set(incoming[pc])
        if pc in effects:
            value,conditional=effects[pc];result=({value}|result) if conditional else {value}
        for target in edges.get(pc,[]):
            joined=incoming.get(target,set())|result
            if joined!=incoming.get(target):incoming[target]=joined;pending.append(target)
    return incoming.get(stop,set())


def certify(args):
    private_paths(args.private_root,[args.run,args.analysis,args.route,args.decoded,args.out]+([args.candidate] if args.candidate else []))
    if args.out.exists():raise RuntimeError('Fresh certificate required')
    run=json.loads((args.run/'result.json').read_text());plan=json.loads(args.analysis.read_text());route=json.loads(args.route.read_text())
    if not run['native_verified'] or digest(native_init_executable(args.run))!=run['executable_sha256']:raise ValueError('accepted evidence differs')
    image=(args.run/'main-image-private.bin').read_bytes()
    rows=load_arm_rows(args.decoded)
    visited=[p for p in route['entry']['visited'] if p<plan['entry']];start=route['entry']['start'];stop=plan['entry']
    used=set(visited)|{q for c in route['children'] for q in c['visited']}
    validate_arm_rows(image,rows,used)
    records=plan.get('rows',[])
    if len({r['pc'] for r in records})!=len(records):raise ValueError('duplicate planned decoder address')
    validate_arm_rows(image,{r['pc']:r for r in records},[r['pc'] for r in records])
    processor_target=min(route['entry']['calls'],key=lambda c:c['site'])['target']
    sp_effects,_=call_sp_evidence(rows,route)
    flow,_=constant_states(image,rows,visited,start,stop,call_sp_preserved=sp_effects);edges={};proofs=[];effects={};helpers=[]
    for pc in visited:
        w=rows[pc]['raw'];state=flow.get(pc)
        if state is None:continue
        take=True if w>>28==14 else condition(w>>28,state[16]) if state[16] is not None else None
        if rows[pc]['op']=='b':edges[pc]=([branch_target(w,pc)] if take is not False else [])+([pc+4] if take is not True else [])
        else:edges[pc]=[pc+4]
        if rows[pc]['op']=='str' and take is not False and not w&(1<<25):
            base=state[(w>>16)&15];value=state[(w>>12)&15]
            if base is None or not w&(1<<24) or w&(1<<21):raise ValueError('unresolved prefix store address')
            address=base+((w&4095) if w&(1<<23) else -(w&4095));width=1 if w&(1<<22) else 4
            if address<=0x04000208<address+width:
                bit=(value>>(8*(0x04000208-address)))&1 if value is not None else None
                effects[pc]=(bit,take is None);proofs.append({'pc':pc,'raw':w,'value':value,'ime_bit':bit})
        if rows[pc]['op']=='bl' and take is not False:
            child=next((c for c in route['children'] if c['start']==branch_target(w,pc)),None)
            if child is None:raise ValueError('unreviewed prefix helper')
            if child['start']==processor_target and any(rows[q]['op'].lower() in ('mrc','mcr') for q in child['visited']):
                # The separate full-encoding certificate validates this straight
                # CP15 initializer and forbids memory stores/other operations.
                allowed={'mrc','mcr','ldr','mov','orr','bic','bx'}
                if any(rows[q]['op'].lower() not in allowed for q in child['visited']):raise ValueError('unreviewed processor helper effects')
                helpers.append({'site':pc,'ime_writes':[]});continue
            # An unknown incoming carry/condition must not choose a convenient
            # helper path. Explore every NZCV combination; undefined GPR inputs
            # and unsupported helper operations still fail in the reference.
            flag_cases=[state[16]] if state[16] is not None else [(n<<28)|0xdf for n in range(16)]
            outcomes=[];all_writes=[]
            for flags in flag_cases:
                audit=[]
                evaluate([rows[q] for q in child['visited']],[],child['start'],pc+4,0,image,0x02000000,
                    initial_regs={r:v for r,v in enumerate(state[:15]) if v is not None},initial_sp=state[13],initial_psr=(flags&0xf0000000)|0xdf,
                    root_return=True,allowed_writes=[(0,0x100000000)],audit=audit.append)
                ime_writes=[e for e in audit if e['kind']=='write' and e['address']<=0x04000208<e['address']+e['width']]
                all_writes+=ime_writes
                if ime_writes:
                    last=ime_writes[-1];outcomes.append((last['value']>>(8*(0x04000208-last['address'])))&1)
                else:outcomes.append('unchanged')
            if any(v!='unchanged' for v in outcomes):
                value=outcomes[0] if all(v==outcomes[0] for v in outcomes) else None
                effects[pc]=(value,take is None)
            helpers.append({'site':pc,'ime_writes':all_writes,'incoming_flag_cases':len(flag_cases)})
    dominating=dominators(edges,start,stop)
    values=final_ime_values(edges,start,stop,effects)
    if values!={0}:raise ValueError('final IME state is not uniquely disabled')
    if not proofs:raise ValueError('IME write evidence absent')
    old=json.loads((args.run/'loader-reference-private.json').read_text())
    if any(r['address']==0x04000208 for c in old['cases'] for r in c['reads']):raise ValueError('unexpected prior device dependency')
    # Accepted generated path admits only checked RAM stores and c7 operations;
    # its 0-I/O contract and source provenance preclude an intervening IME write.
    record={'verified':True,'ime':0,'proof':proofs,'dominating_writers':[r['pc'] for r in proofs if r['pc'] in dominating],
            'helper_effects':helpers,'final_ime_values':[0],
            'certificate_source_sha256':digest(Path(__file__)),'run_sha256':digest(args.run/'result.json'),
            'image_sha256':digest(args.run/'main-image-private.bin'),'analysis_sha256':digest(args.analysis),
            'prefix_source_sha256':digest(Path(__file__).with_name('arm9_loader_state.py')),
            'decoder_sha256':digest(args.decoded),'decoder_image_identity_verified':True,
            'decoder_guard_sha256':digest(Path(__file__).with_name('arm9_certificate_inputs.py')),
            'scope':'ARM9 IME only, conditional on accepted entry path and no outside writer; queues/IF/peer order unknown',
            'remaining_assumptions':['accepted hardware-entry conditions','no external ARM9 debugger/device rewriting IME']}
    critical=[[r['pc'],4] for r in plan.get('rows',[])]+[[r['address'],r['width']] for r in plan.get('connected',{}).get('reads',[])]
    if args.candidate:
        candidate=json.loads(args.candidate.read_text())
        records=candidate['rows']
        if len({r['pc'] for r in records})!=len(records):raise ValueError('duplicate candidate decoder address')
        validate_arm_rows(image,{r['pc']:r for r in records},[r['pc'] for r in records])
        critical += [[r['pc'],4] for r in candidate['rows']]+[[r['address'],r['width']] for r in candidate['fault']['reads'] if 0x02000000<=r['address']<0x02000000+len(image)]
        record['candidate_sha256']=digest(args.candidate)
    record['prefix_proof']=prior_state_certificate(image,rows,route,plan['entry'],critical)
    args.out.mkdir(parents=True);(args.out/'ime-certificate-private.json').write_text(json.dumps(record,indent=2)+'\n')
    print('ARM9 path-complete final IME-disable proof PASS; all helper writes checked; peer/control/IF state remains unknown')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','run','analysis','route','decoded','out'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--candidate',type=Path)
    certify(p.parse_args())
