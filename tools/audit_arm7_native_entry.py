"""Bounded saved-main-image admission audit. No ROM, BIOS or native execution.

All addresses, instruction evidence and resulting manifests stay private.
"""
import argparse
from contextlib import redirect_stdout
from copy import deepcopy
import io
import json
from pathlib import Path
from types import SimpleNamespace
from arm9_memory_probe import private_paths,decode
from arm9_callback_analysis import function_region
from arm9_init_reference import evaluate,condition
from arm9_pair_reference import branch_target
from arm9_loader_state import TCM_RANGES
from arm7_admission_rules import FlagValidity,merge_known,check_saved_memory
from copied_word_provenance import copied_word_sources
from entry_copy_contract import arm7_main_ram_address
from inspect_arm7_runtime_entry import investigate
from ipc_reference import IpcReference
from native_probe_paths import native_init_executable
from probe_arm9_translation import digest

class FlagAudit:
    """The real offline callback: commit flag validity only after retirement."""
    def __init__(self,state,trace,known=0):
        self.state=state;self.trace=trace;self.validity=FlagValidity(known);self.pending=None
    def __call__(self,event):
        if event['kind']=='instruction':
            if self.pending is not None:self.validity.after(*self.pending)
            self.validity.before(event['raw'])
            self.pending=(event['raw'],condition(event['raw']>>28,self.state['flags']))
        self.trace.append(event)

def audit(args):
    root=args.saved_root;out=args.out
    names={'meta':'ipc-arm7-analysis-20261102-01/startup-ipc-private.json',
           'arm7':'ipc-arm7-analysis-20261102-01/main-arm7-private.bin',
           'prefix':'arm7-entry-prefix-20261102-01/loader-path-private.json',
           'provenance':'arm7-entry-provenance-20261102-03/entry-provenance-private.json',
           'service':'arm7-service-contract-20261102-01/service-contract-private.json',
           'arm9':'ipc-arm9-native-20261102-02/main-image-private.bin',
           'arm9_cases':'ipc-arm9-native-20261102-02/loader-reference-private.json',
           'arm9_result':'ipc-arm9-native-20261102-02/result.json',
           'prefix_proof':'entry-proof-review-20261102-03/ime-certificate-private.json'}
    paths={k:root/v for k,v in names.items()};private_paths(args.private_root,list(paths.values())+[out])
    if out.exists():raise ValueError('fresh private audit required')
    repo=Path(__file__).resolve().parents[1]
    sources={str(p.relative_to(repo)):digest(p) for p in [Path(__file__).resolve()]+[repo/'tools'/n for n in
        ('arm7_admission_rules.py','inspect_arm7_runtime_entry.py','arm9_init_reference.py','entry_copy_contract.py',
         'copied_word_provenance.py','ipc_reference.py','arm9_callback_analysis.py','arm9_pair_reference.py')]+
        [repo/'runtime'/n for n in ('ivalice_native_context.c','ivalice_native_context.h','ivalice_ipc.c','ivalice_ipc.h')]}
    inputs={k:digest(v) for k,v in paths.items()};load=lambda k:json.loads(paths[k].read_text())
    meta=load('meta');prov=load('provenance');prefix=load('prefix');service=load('service');accepted=load('arm9_result')
    if inputs['arm7']!=meta['image_sha256'] or inputs['arm7']!=prov['source_image_sha256'] or inputs['arm7']!=service['source_image_sha256']:raise ValueError('saved image identity differs')
    executable=native_init_executable(paths['arm9_result'].parent)
    if not accepted['native_verified'] or digest(executable)!=accepted['executable_sha256']:raise ValueError('accepted ARM9 artifact differs')
    inputs['accepted_executable']=digest(executable)
    image=paths['arm7'].read_bytes();arm9=paths['arm9'].read_bytes();base=meta['image_base']
    copies=[prov['copy'],prov['additional_copy']]
    if sum(c['size'] for c in copies)!=384 or any(c.get('native_admission') is not False for c in copies):raise ValueError('opaque copy contract differs')
    opaque={a for c in copies for a in range(c['physical_destination'],c['physical_destination']+c['size'])}
    mapping,_=copied_word_sources(prov['second_audit'],image,base)
    out.mkdir(parents=True);reports=[]
    for index,case in enumerate(load('arm9_cases')['cases']):
        # DTCM/ITCM are ARM9-private backing, not ARM7-visible main-RAM aliases.
        shared={0x02000000+i:v for i,v in enumerate(arm9)}
        for a,v in case['write_bytes']:
            if 0x02000000<=a<0x03000000 and not any(b<=a<b+n for b,n in TCM_RANGES):shared[arm7_main_ram_address(a,1)]=v
        required={arm7_main_ram_address(base+i,1):v for i,v in enumerate(image)}
        compatibility=merge_known(shared,required)
        prefix_writes=dict(prefix['fault']['writes'])
        required_prefix={arm7_main_ram_address(a,1):v for a,v in prefix_writes.items() if 0x02000000<=a<0x03000000}
        compatibility['prefix_effect_overlap']=merge_known(shared,required_prefix)
        seed=deepcopy(case['ipc_final'])
        # Preserve the complete accepted queue/latch state and event budget.
        IpcReference.validate(seed);prefix_conditions=[]
        for e in prefix['audit']:
            if e['kind']=='io_write':
                # This work precedes the proposed entry. Compare the proved IME
                # bit, not an invented replay of reserved bits/earlier events.
                if e['address']!=0x04000208 or seed['master_enable'][1]!=(e['value']&1):raise ValueError('post-copy device precondition incompatible')
                prefix_conditions.append({'register':'ARM7 IME','defined_bit_matches':True,'reserved_bits_not_replayed':True})
        seed_path=out/('shared-ipc-case{}.json'.format(index));seed_path.write_text(json.dumps(seed,indent=2)+'\n')
        runtime_out=out/('shared-arm7-case{}'.format(index))
        ns=SimpleNamespace(private_root=args.private_root,analysis=paths['meta'].parent,prefix=paths['prefix'].parent,
            provenance=paths['provenance'].parent,out=runtime_out,decoder=args.decoder,device_case=None,device_state=seed_path)
        with redirect_stdout(io.StringIO()):investigate(ns)
        runtime=json.loads((runtime_out/'runtime-entry-private.json').read_text());events=runtime['audit']
        sync=next((e for e in events if e['kind']=='io_write' and e['address']==0x04000180),None)
        first_index=events.index(sync) if sync else None
        before=events[:first_index] if sync else events
        stages=[(prefix['audit'],[]),(prov['audit'],[(copies[0]['physical_destination'],copies[0]['size'])]),
                (prov['second_audit'],[(copies[1]['physical_destination'],copies[1]['size'])]),(before,[])]
        wram_cases=[dict(mode=mode,**check_saved_memory(stages,image,base,mode)) for mode in range(4)]
        reads_opaque=[e for e in before if e['kind']=='read' and any(a in opaque for a in range(e['address'],e['address']+e['width']))]
        # Fixed saved runtime reconstruction, not numeric data for the omitted copies.
        memory=dict(prefix_writes);memory.update(prov['second_summary_fault']['writes']);memory.update(runtime['fault']['writes'])
        for a in opaque:memory.pop(a,None)
        for a in runtime['fault']['opaque_stack']:memory.pop(int(a),None)
        indexed={r['pc']:r for region in runtime['regions'] for r in region['rows']}
        f=runtime['fault'];post={'attempted':False,'reason':'saved path did not reach the recorded Thumb service'}
        if runtime['blocker']=='Thumb tail requires separate admission' and f['registers'][14]==service['return_lr']:
            if not f['frames'] or f['frames'][-1]!=service['return_lr']:raise ValueError('service return order differs')
            # Check the complete saved wrapper bytes at the actual runtime address.
            start=service['runtime_address'];facts=service['facts']
            if [r['op'] for r in facts]!=['swi','bx'] or any(start+i not in mapping for i in range(4)):raise ValueError('wrapper copy provenance absent')
            data=bytes(memory[start+i] for i in range(4))
            import hashlib
            if hashlib.sha256(data).hexdigest()!=service['runtime_bytes_sha256']:raise ValueError('wrapper runtime bytes differ')
            entry=service['return_lr']&~1;frames=f['frames'][:-1];initial={i:v if i in f['known_registers'] else None for i,v in enumerate(f['registers'])}
            for i in (0,1,2,3,12):initial[i]=None
            initial[15]=entry;state={};trace=[]
            def io_read(a,w):
                if a in (0x04000180,0x04000184,0x04000208,0x04000210,0x04000214):return replay.access(1,a,w)
                return None
            def io_write(a,w,v):
                if a==0x04000208 and v&1:raise ValueError('unsupported interrupt delivery')
                if a in (0x04000180,0x04000184,0x04000208,0x04000210,0x04000214):replay.access(1,a,w,v);return True
                return False
            targets={region['entry'] for region in runtime['regions']};tails=set(runtime['tails'])
            reason='unresolved saved continuation'
            for attempt in range(8):
                state={};trace=[];record=FlagAudit(state,trace);validity=record.validity
                # Rebuild the same post-service device snapshot on every discovery attempt.
                replay=IpcReference(seed)
                for e in events:
                    if e['kind']=='io_write':replay.access(1,e['address'],e['width'],e['value'])
                    elif e['kind']=='io_read':
                        if replay.access(1,e['address'],e['width'])!=e['value']:raise ValueError('shared device replay differs')
                try:
                    evaluate(list(indexed.values()),[],entry,0x0f000000,targets,image,base,initial_regs=initial,
                        initial_sp=initial[13],initial_psr=f['flags']&~32,initial_memory=memory,initial_frames=frames,
                        address_mapper=arm7_main_ram_address,allowed_writes=[(0x02000000,0x02000000)],
                        analysis_banked_modes=True,analysis_status_contract=lambda v:v&31 in (18,19,31) and not v&32,
                        analysis_opaque_stack=(arm7_main_ram_address(prov['second_summary_fault']['registers'][13]-4096,4096),4096),
                        initial_opaque_stack={int(k):v for k,v in f['opaque_stack'].items()},state_out=state,audit=record,
                        io_read=io_read,io_write=io_write,step_limit=1024,tail_targets=tails,allow_suspended=True)
                    reason='bounded continuation completed'
                except ValueError as error:reason=str(error)
                target=state['pc'] if reason=='unresolved control-flow target' else branch_target(indexed[state['pc']]['raw'],state['pc']) if reason=='unknown call target' else None
                if target is None or target&3:break
                size=0
                while size<1024 and target+size in mapping and target+size in memory:size+=1
                size &=~3
                if size<4:reason='continuation target lacks saved runtime copy provenance';break
                if any(target+i in state.get('writes',{}) or target+i in state.get('opaque_stack',{}) for i in range(size)):
                    reason='post-service target overwritten since saved copy';break
                facts=decode(args.decoder,bytes(memory[target+i] for i in range(size)),target,output=out/('post-decode-{}-{}.tsv'.format(index,attempt)))
                new=function_region({r['pc']:r for r in facts},target,128)
                indexed.update({r['pc']:r for r in new['rows']});targets.add(target)
            thumb_boundary=None
            if reason=='Thumb tail requires separate admission':
                raw=indexed[state['pc']]['raw'];r=raw&15
                if r in state['known_registers']:
                    tag=state['registers'][r];address=tag&~1
                    if tag&1 and all(address+i in mapping and address+i in memory and address+i not in state['writes'] for i in range(4)):
                        facts=decode(args.decoder,bytes(memory[address+i] for i in range(4)),address,mode='thumb',output=out/('next-thumb-{}.tsv'.format(index)))
                        thumb_boundary={'target':address,'facts':facts,'copy_provenance_verified':True,
                            'input_r0_known':0 in state['known_registers'],'input_r0':state['registers'][0] if 0 in state['known_registers'] else None}
                        if facts[0]['op']=='swi':
                            reason='next copied Thumb service request requires separate admission'
                            thumb_boundary['same_wait_by_loop_wrapper']=address==service['runtime_address'] and facts[0]['raw']&255==3
            post={'attempted':True,'functional_outputs_supplied':False,'initial_unknown_registers':[0,1,2,3,12],
                  'flags_initially_unknown':True,'flags_known_at_stop':validity.known,'reason':reason,'state':state,'trace':trace,'native_execution':False,
                  'next_thumb_boundary':thumb_boundary,
                  'scratch_isolation_established':False,'conditional_on_unverified_scratch_noninterference':True,
                  'scope':'dependency audit under proposed conservative service abstraction; no service executed; not a scratch-safety certificate'}
            if 'writes' in state:state['writes']=list(state['writes'].items())
            if 'counts' in state:state['counts']=dict(state['counts'])
        reports.append({'case':index,'shared_image_compatibility':compatibility,'prefix_device_conditions':prefix_conditions,'first_peer_event':sync,
            'before_event_instruction_count':sum(e['kind']=='instruction' for e in before),'opaque_reads_before_event':reads_opaque,
            'service_needed_before_first_event':False if sync else None,'shared_runtime_blocker':runtime['blocker'],
            'post_delay':post,'wram_hypotheses':wram_cases,
            'bank_gate':{'inactive_bank_values_required_before_event':not (prov['second_summary_fault']['counts'].get('analysis_mode_writes',0)==0 and f['counts'].get('analysis_mode_writes',0)<=1 and (prov['additional_copy']['flags']&31)==31 and (f['flags']&31)==31),
                         'complete_banked_entry_state_exported':False},'native_admission':'BLOCKED'})
    manifest={'manifest_version':1,'service_profile':'Nds7WaitByLoopConservativeV1',
        'role':'arm7_post_copy_entry_v1','entry':prov['additional_copy']['exit'],'cpu':1,'instruction_mode':'arm',
        'public_source_sha256':sources,
        'source_image_sha256':inputs['arm7'],'inputs':inputs,'input_paths':{k:str(v) for k,v in paths.items()},
        'opaque_copies':copies,'entry_registers':prov['additional_copy']['registers'],
        'known_registers':prov['additional_copy']['known_registers'],'entry_flags':prov['additional_copy']['flags'],
        'pending_returns':prov['post_summary_fault']['frames'],'reports':reports,
        'audit_source_sha256':digest(Path(__file__)),'flags_source_sha256':digest(Path(__file__).with_name('arm7_admission_rules.py')),
        'native_admission':'BLOCKED','original_execution':False,'ROM_read':False,'BIOS_accessed':False,
        'WRAMCNT_writer_in_reviewed_prefix':any(a<=0x04000247<a+n for a,n in load('prefix_proof')['prefix_proof']['direct_store_ranges']),
        'missing_entry_fact':'justified CPU-specific WRAM ownership/physical state and alias-correct copy/code provenance; inactive banks may remain unknown only where proved unread',
        'missing_service_fact':'scratch isolation and any live unspecified post-service CPU outputs; no implementation effects invented'}
    if any(digest(repo/name)!=sha for name,sha in sources.items()) or any(digest(paths[name])!=sha for name,sha in inputs.items() if name in paths):raise ValueError('audit sources or inputs changed during analysis')
    (out/'entry-admission-private.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print(json.dumps({'audit_completed':True,'native_admission':'BLOCKED','original_execution':False,'cases':len(reports),
        'first_peer_event_before_delay':[r['service_needed_before_first_event'] is False for r in reports],
        'post_delay_stop_kinds':[r['post_delay']['reason'] for r in reports]},indent=2))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','saved-root','out','decoder'):p.add_argument('--'+name,type=Path,required=True)
    audit(p.parse_args())
