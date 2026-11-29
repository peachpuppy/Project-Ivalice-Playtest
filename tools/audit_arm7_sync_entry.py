"""Fail-closed saved-entry audit through the first peer synchronization store.

No ROM input, native generation or service execution. Evidence stays private.
The top-level offline reference sentinel is deliberately NOT an original LR.
"""
import argparse
import json
from pathlib import Path

from arm9_memory_probe import private_paths
from arm9_init_reference import evaluate
from arm7_admission_rules import ALL,check_saved_memory
from audit_arm7_native_entry import FlagAudit
from entry_copy_contract import arm7_main_ram_address
from ipc_reference import IpcReference
from probe_arm9_translation import digest


def entry_registers(summary):
    """Retain unknown inputs; the reference's root-return sentinel proves no LR."""
    return {i:v if i in summary['known_registers'] and i!=14 else None
            for i,v in enumerate(summary['registers'])}


def audit(args):
    root=args.saved_root;out=args.out;repo=Path(__file__).resolve().parents[1]
    names={'meta':'ipc-arm7-analysis-20261102-01/startup-ipc-private.json',
           'image':'ipc-arm7-analysis-20261102-01/main-arm7-private.bin',
           'prefix':'arm7-entry-prefix-20261102-01/loader-path-private.json',
           'provenance':'arm7-entry-provenance-20261102-03/entry-provenance-private.json',
           'accepted':'ipc-arm9-native-20261102-02/loader-reference-private.json',
           'admission':'arm7-entry-admission-20261102-09/entry-admission-private.json'}
    paths={k:root/v for k,v in names.items()}
    private_paths(args.private_root,list(paths.values())+[out])
    if out.exists():raise ValueError('fresh private report required')
    sources={str(p.relative_to(repo)):digest(p) for p in [Path(__file__).resolve()]+[
        repo/'tools'/n for n in ('arm9_init_reference.py','arm7_admission_rules.py',
        'audit_arm7_native_entry.py','entry_copy_contract.py','ipc_reference.py')]}
    inputs={k:digest(p) for k,p in paths.items()};load=lambda k:json.loads(paths[k].read_text())
    meta=load('meta');prov=load('provenance');prefix=load('prefix');admission=load('admission')
    if inputs['image']!=meta['image_sha256'] or inputs['image']!=prov['source_image_sha256']:
        raise ValueError('saved image identity differs')
    image=paths['image'].read_bytes();base=meta['image_base'];out.mkdir(parents=True)
    reports=[]
    for case_index,case in enumerate(load('accepted')['cases']):
        rp=paths['admission'].parent/('shared-arm7-case{}/runtime-entry-private.json'.format(case_index))
        private_paths(args.private_root,[rp]);inputs['runtime'+str(case_index)]=digest(rp)
        runtime=json.loads(rp.read_text())
        first=admission['reports'][case_index]['first_peer_event']
        if not first or first['kind']!='io_write' or first['address']!=0x04000180:
            raise ValueError('first original synchronization event absent')
        rows={e['pc']:{'pc':e['pc'],'raw':e['raw']} for e in prov['second_audit'] if e['kind']=='instruction'}
        runtime_rows={r['pc']:r for region in runtime['regions'] for r in region['rows']}
        targets={e['event']['target'] for e in prov['second_audit'] if e['kind']=='boundary' and e['event']['kind']==1}
        targets.update(region['entry'] for region in runtime['regions'])
        tails=set(runtime['tails'])
        handoff=runtime['opaque_stack_save']['exit']-4 if runtime['opaque_stack_save'] else runtime['entry']
        tails.add(handoff)
        memory=dict(prefix['fault']['writes']);memory.update(prov['post_summary_fault']['writes'])
        opaque_ranges=[]
        for c in (prov['copy'],prov['additional_copy']):
            opaque_ranges.append((c['physical_destination'],c['size']))
            for a in range(c['physical_destination'],c['physical_destination']+c['size']):memory.pop(a,None)
        initial=entry_registers(prov['additional_copy']);entry_inputs=dict(initial);entry=prov['additional_copy']['exit']
        state={};trace=[];record=FlagAudit(state,trace,ALL);device=IpcReference(case['ipc_final'])
        def io_read(a,w):
            if a in (0x04000180,0x04000184,0x04000208,0x04000210,0x04000214):return device.access(1,a,w)
            return None
        def io_write(a,w,v):
            if a==0x04000208 and v&1:raise ValueError('unsupported interrupt delivery')
            if a in (0x04000180,0x04000184,0x04000208,0x04000210,0x04000214):device.access(1,a,w,v);return True
            return False
        try:
            for stage,code,begin,end in ((0,rows,entry,handoff),(1,runtime_rows,handoff,first['pc']+4)):
                if stage:
                    memory.update(state['writes']);old=state
                    initial={i:v if i in old['known_registers'] else None for i,v in enumerate(old['registers'])}
                    frames=list(old['frames']);psr=old['flags'];state={};record=FlagAudit(state,trace,record.validity.known)
                else:frames=prov['post_summary_fault']['frames'];psr=prov['additional_copy']['flags']
                evaluate(list(code.values()),[],begin,end,targets,image,base,
                    initial_regs=initial,initial_sp=initial[13],initial_psr=psr,
                    initial_memory=memory,initial_frames=frames,
                    state_out=state,audit=record,address_mapper=arm7_main_ram_address,
                    allowed_writes=[(0x02000000,0x02000000)],analysis_banked_modes=True,
                    analysis_status_contract=lambda v:v&31==31 and not v&32,
                    analysis_opaque_stack=(arm7_main_ram_address(initial[13]-4096,4096),4096),
                    io_read=io_read,io_write=io_write,tail_targets=tails,step_limit=300000,allow_suspended=True)
            reason='first synchronization store completed'
        except ValueError as error:reason=str(error)
        # Previous reads must agree through physical aliases, including the
        # omitted opaque writes. This is a supplied mode, not discovered boot state.
        replay=check_saved_memory([(prefix['audit'],[]),(prov['audit'],[opaque_ranges[0]]),
                                  (trace,[opaque_ranges[1]])],image,base,3)
        events=[e for e in trace if e['kind'] in ('io_read','io_write')]
        state['counts']=dict(state['counts']);state['writes']=list(state['writes'].items())
        reports.append({'case':case_index,'stop_reason':reason,'state':state,'audit':trace,
            'entry_registers':entry_inputs,'entry_flags':prov['additional_copy']['flags'],
            'entry_lr_unknown':True,'initial_pending_returns':prov['post_summary_fault']['frames'],
            'instruction_count':sum(e['kind']=='instruction' for e in trace),
            'distinct_instructions':len({e['pc'] for e in trace if e['kind']=='instruction'}),
            'physical_replay':replay,'ipc_events':events,'ipc_final':device.s,
            'native_admission':False,'native_execution':False})
    if any(digest(repo/k)!=v for k,v in sources.items()):raise ValueError('audit sources changed')
    (out/'sync-entry-private.json').write_text(json.dumps({'sources':sources,'inputs':inputs,
        'supplied_wram_mode':3,'actual_boot_state_proved':False,'reports':reports,
        'native_execution':False,'ROM_read':False},indent=2)+'\n')
    print(json.dumps({'offline_only':True,'reports':[{'case':r['case'],'reason':r['stop_reason'],
        'instructions':r['instruction_count'],'distinct':r['distinct_instructions'],
        'physical_consistency':r['physical_replay']['consistent']} for r in reports]},indent=2))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','saved-root','out'):p.add_argument('--'+n,type=Path,required=True)
    audit(p.parse_args())
