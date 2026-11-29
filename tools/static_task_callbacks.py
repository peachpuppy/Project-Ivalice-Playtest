"""Recover task entry pointers passed to the resident factory in two witnessed ARM calling patterns."""
from functools import partial
import hashlib
import re

import arm9_emitted_callback_rows as emitted
import arm9_inline_switch_inventory as inventory
import arm9_r2_callbacks as callers
from arm9_inline_switch_patterns import TASK_PATTERNS
import static_signed_switch as shared
from static_r2_factory_callbacks import _byte_memory, extra_effect


ORIGINS = ('static_loader_direct_entry', 'observed_frontier_cfg_entry')
PROOF = 'arm9_task_factory_r1_with_observed_direct_and_stack_entries_v1'
MEMORY_PROOF = 'arm9_task_factory_r1_with_memory_argument_setup_v1'
NESTED_PROOF = 'arm9_task_registration_in_retained_task_bank_v1'
# Fingerprint of the reviewed scheduler, constructor, saved context and trampoline.
# The original guest instructions and guest state remain in the private package.
REVIEWED_RANGE_SHA256 = 'a1c498e22b48d6b26e1927511111a8ed62d32cd16925de2d468b6ae2ddac5975'


def bind_factory(image, resident, factory, anchors):
    # The constructor preserves R1 in R7. The zero-size branch stores R7 at
    # object+0x10 for BLX. With a positive size it seeds saved R4 at +0x1c
    # and the saved LR with the trampoline that transfers to restored R4.
    start = factory-0x150
    offset = start-resident
    consumers = {a['kind']:a['consumer'] for a in anchors}
    if (start%4 or not 0<=offset<=len(image)-0x51c
            or consumers!={'direct':start+0x64,'stack':start+0x488}
            or hashlib.sha256(image[offset:offset+0x51c]).hexdigest()!=REVIEWED_RANGE_SHA256):
        raise ValueError('reviewed task factory and consumer range differs')
    return dict(factory=factory, anchors=anchors, reviewed_start=start, reviewed_size=0x51c,
                reviewed_sha256=REVIEWED_RANGE_SHA256, resident_sha256=hashlib.sha256(image).hexdigest())


def caller_windows(raw, load, resident, size, *, target=None, factory=None):
    """Locate possible R1 literals within an eight-instruction ARM setup window."""
    end = load + len(raw)
    for pc in range(load, end-3, 4):
        op = emitted.word(raw, load, pc)
        if op & 0xff7ff000 != 0xe51f1000:
            continue
        slot = pc+8 + (op & 4095)*(1 if op & 0x800000 else -1)
        if slot % 4 or not load <= slot <= end-4:
            continue
        pointer = emitted.word(raw, load, slot)
        if pointer%4 or pointer==slot or not load<=pointer<=end-4 or target is not None and pointer!=target:
            continue
        for call in range(pc+4, min(pc+36, end-3), 4):
            if emitted.word(raw, load, call) >> 24 != 0xeb:
                continue
            callee = inventory.links.branch_target(raw, load, call, 'arm')[0]
            if (resident<=callee<=resident+size-4 and (factory is None or callee==factory)
                    and not pc<=slot<=call and not pc<=pointer<=call):
                yield dict(load=pc, slot=slot, target=pointer, call=call, factory=callee)
            break


def _memory_argument(row, pc, op):
    """Match the complete effect of non-writeback memory instructions that preserve R1."""
    rd,rn=(op>>12)&15,(op>>16)&15
    if rn>=13:
        return False
    if op & 0xfff0f000 == 0xe5902000:
        return emitted.ordinary(row,pc,2,1,1)==emitted.load_effect(pc,2,rn,op&4095,True)
    if op & 0xfff00000 == 0xe5c00000 and rd<13:
        return _byte_memory(row,pc,rd,rn,op&4095,load=False)
    if op & 0xfff0ffff != 0xe1d030f0:
        return False
    # ARM9 reads a signed byte on an odd address and a signed halfword on an even address.
    body=(f'uint32_t_base_K=g_cpu.R[{rn}];uint32_t_off_K;_off_K=0x00000000u;'
          'uint32_t_ea_K=_base_K+_off_K;uint32_t_post_K=_base_K+_off_K;'
          '{uint32_t_m=runtime_mem_cycles(_ea_K,2u,0u);_cyc_K+=_m;_data_K+=_m;}'
          'uint32_t_v_K;if(_ea_K&1u)_v_K=(uint32_t)(int32_t)(int8_t)bus_read_u8(_ea_K);'
          'else_v_K=(uint32_t)(int32_t)(int16_t)bus_read_u16(_ea_K);g_cpu.R[3]=_v_K;')
    return emitted.ordinary(row,pc,2,1,1)==body


def certify(site, raw, load, rows, known, *, memory_setup=False, nested=False):
    """Check the emitted R1 argument and report a known R2 size when one is established."""
    first, call = site['load'], site['call']
    path = range(first, call+1, 4)
    if (any(pc not in rows or (pc,'arm') not in known for pc in path)
            or len({rows[pc][0] for pc in path}) != 1
            or any(rows[pc][2]!=pc+4 for pc in path[:-1])
            or emitted.literal(raw,load,first,1,rows[first]) != (site['slot'],site['target'])
            or not emitted.registration_call(rows[call],call,site['factory'])):
        return None
    stack_size = None
    for pc in path[1:-1]:
        op = emitted.word(raw,load,pc)
        rd, rn = (op>>12)&15, (op>>16)&15
        if rd in (0,2,3) and op & 0xfffff000 == (0xe3a00000 | rd<<12):
            value = emitted.immediate(raw,load,pc,rd,rows[pc])
            if value is None or rd==2 and stack_size is not None:
                return None
            if rd==2:
                stack_size=value
        elif (op & 0xfff00000 == 0xe5800000 and rn<13 and rd<13 and op%4==0
              and callers._store_matches(rows[pc],pc,rn,rd,op&4095,4)):
            continue
        elif memory_setup and _memory_argument(rows[pc],pc,op):
            if op & 0xfff0f000 == 0xe5902000:
                stack_size=None
        elif (nested and op & 0xfff00ff0 == 0xe0800000 and rd==2
              and extra_effect(raw,load,pc,op,rows[pc],protected=1)):
            stack_size=None
        else:
            return None
    if (stack_size is None and not memory_setup) or (stack_size is not None and stack_size>=0x80000000):
        return None
    return dict(site, stack_size=stack_size, function=rows[first][0])


def _anchor(package, meta, root, image, name, ancestors, cache):
    banks = [b for b in meta['extra_banks'] if b['id']==name and b.get('root_evidence_kind')=='observed_frontier_cfg_entry']
    if len(banks)!=1:
        raise ValueError('one retained observed ARM task bank required')
    bank, = banks
    raw = inventory._file(package,name+'.bin').read_bytes()
    identity = callers._bind_bank(bank,raw)
    ctx = inventory._context(package,name,raw,identity['runtime_start'],bank['entry_count'])
    path = inventory.links.checked(bank['evidence'],root)
    report = inventory._json(path)
    inventory._root_proof(ctx,bank,report,package,root,image,meta,ancestors,cache)
    if report['root']['mode']!='arm':
        raise ValueError('observed ARM callback required')
    log = inventory.links.checked(inventory.links.checked(report['origin_run'],root)/'stderr.log',root).read_bytes()
    trace=re.findall(rb'recent cpu=(\d+) pc=([\da-fA-F]+) mode=(ARM|Thumb)',log)
    if len(trace)<3:
        raise ValueError('missing task entry trace')
    pc=int(trace[-1][1],16)
    if trace[-3:]!=[(b'0',f'{a:08x}'.encode(),b'ARM') for a in range(pc-8,pc+1,4)]:
        raise ValueError('task transfer path differs')
    resident=meta['images'][0]['load']
    if pc%4 or not resident+8<=pc<=resident+len(image)-4:
        raise ValueError('task consumer outside resident image')
    words=[emitted.word(image,resident,a) for a in range(pc-8,pc+1,4)]
    if words==[0xe5991010,0xe1a00009,0xe12fff31]:
        mode='direct'
    elif words[0]&0xff7ff000==0xe51fe000 and words[1:]==[0xe1a00005,0xe1a0f004]:
        mode='stack'
    else:
        raise ValueError('expected task entry consumer differs')
    return dict(bank=name,identity=identity,target=report['root']['address'],consumer=pc,kind=mode,
                root_sha256=hashlib.sha256(path.read_bytes()).hexdigest(),trace_sha256=hashlib.sha256(log).hexdigest())


def _find(package,meta,root,image,sources,overlays,*,anchor=None,family=None,ancestors=(),cache=None,memory_setup=False,nested=False):
    bank=sources[0]
    if anchor and callers.identity(bank)!=anchor['identity']:
        return None
    raw=inventory._file(package,bank['id']+'.bin').read_bytes()
    identity=callers._bind_bank(bank,raw)
    load,resident=identity['runtime_start'],meta['images'][0]['load']
    if load<resident+len(image) and resident<load+len(raw):
        return None
    windows=list(caller_windows(raw,load,resident,len(image),target=anchor['target'] if anchor else None,
                                factory=family['factory'] if family else None))
    if not windows:
        return None
    known,names=shared.registrations(package,raw,identity,overlays)
    pending=[s for s in windows if anchor or (s['target'],'arm') not in known]
    sites,proofs=[],[]
    for source in sources:
        name=source['id']
        if nested:
            report=inventory._json(inventory.links.checked(source['evidence'],root))
            if report.get('case_pattern') not in TASK_PATTERNS:
                continue
        dispatch=inventory._file(package,name+'_dispatch.c').read_text()
        starts=[s for s in pending if f"{{0x{s['load']:08X}u, 0u," in dispatch]
        if not starts:
            continue
        source_kinds=('static_field_callback_cfg_entry',) if nested else ORIGINS
        rows,proof=shared.loader_source(package,root,image,meta,source,raw,known,source_kinds=source_kinds,
                                        ancestors=ancestors,proof_cache=cache)
        matches=[certify(s,raw,load,rows,known,memory_setup=memory_setup,nested=nested) for s in starts]
        found=[dict(s,bank=name) for s in matches if s and
               (not anchor or (s['stack_size']>0)==(anchor['kind']=='stack'))]
        if found:
            sites.extend(found)
            proofs.append(proof)
    if sites:
        targets=sorted({s['target'] for s in sites})
        kind=NESTED_PROOF if nested else MEMORY_PROOF if memory_setup else PROOF
        return dict(identity=dict(cpu=0,source_kind='owned_rom_overlay',**identity),proof_kind=kind,
                    execution='UNOBSERVED',registration_banks=names,source_proofs=proofs,sites=sites,
                    family=family,novelty_known=True,novel_case_count=len(targets),
                    novel_case_roots=[dict(address=a,mode='arm') for a in targets])


def inspect(package,meta,root,anchor_banks,*,ancestors=(),proof_cache=None,memory_setup=False,nested=False):
    if package in ancestors or len(ancestors)>=16:
        raise ValueError('task callback proof parent cycle/depth')
    if not isinstance(anchor_banks,str) or not re.fullmatch(r'copy_cpu0_\d+,copy_cpu0_\d+',anchor_banks):
        raise ValueError('provide two observed ARM banks, one direct and one stack entry')
    image=inventory._file(package,'image0.bin').read_bytes()
    cache={} if proof_cache is None else proof_cache
    anchors=[_anchor(package,meta,root,image,n,ancestors,cache) for n in anchor_banks.split(',')]
    if {a['kind'] for a in anchors}!={'direct','stack'}:
        raise ValueError('independent direct and stack entry witnesses required')
    def scan(*,source_kinds=ORIGINS,**options):
        return shared.loader_inventory(package,meta,root,partial(_find,ancestors=ancestors,cache=cache,**options),
                                       source_kinds=source_kinds)
    factories=set()
    for anchor in anchors:
        origin=scan(anchor=anchor)
        if len(origin['groups'])!=1 or origin['deferred']:
            raise ValueError('witness needs a certified same-overlay argument setup')
        group,=origin['groups']
        setters={s['factory'] for s in group['sites']}
        if len(setters)!=1:
            raise ValueError('ambiguous witnessed task factory')
        factories.update(setters)
        anchor.update(writer_sites=group['sites'],writer_proofs=group['source_proofs'])
    if len(factories)!=1:
        raise ValueError('task creation witnesses call different resident functions')
    family=bind_factory(image,meta['images'][0]['load'],factories.pop(),anchors)
    # An unknown R2 can select either witnessed constructor path. Both consume R1.
    if nested:
        return scan(family=family,memory_setup=True,nested=True,source_kinds=('static_field_callback_cfg_entry',))
    return scan(family=family,memory_setup=memory_setup)
