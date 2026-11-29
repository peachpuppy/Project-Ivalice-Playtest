"""Plan unregistered ARM callback arguments to an independently reviewed resident factory."""
from functools import partial
import hashlib

import arm9_emitted_callback_rows as emitted
import arm9_inline_switch_inventory as inventory
import arm9_r2_callbacks as callers
import static_signed_switch as shared


PROOF_KIND = 'arm9_reviewed_object_factory_r2_extended_arguments_v1'
ORIGINS = ('static_loader_direct_entry', 'observed_frontier_cfg_entry', 'inline_switch_case_cfg_entry')


def _byte_memory(row, pc, rd, rn, offset, *, load):
    body = (f'uint32_t_base_K=g_cpu.R[{rn}];uint32_t_off_K;_off_K=0x{offset:08X}u;'
            'uint32_t_ea_K=_base_K+_off_K;uint32_t_post_K=_base_K+_off_K;'
            '{uint32_t_m=runtime_mem_cycles(_ea_K,1u,0u);_cyc_K+=_m;_data_K+=_m;}')
    if load:
        body += f'uint32_t_v_K;_v_K=(uint32_t)(int32_t)(int8_t)bus_read_u8(_ea_K);g_cpu.R[{rd}]=_v_K;'
        return emitted.ordinary(row, pc, 2, 1, 1) == body
    value = f'g_cpu.R[{rd}]&0xFFu'
    body += (f'runtime_trace_event(RUNTIME_TRACE_MEM_WRITE,0x{pc:08X}u,_ea_K,(uint32_t)({value}),1u);'
             f'bus_write_u8(_ea_K,(uint8_t)({value}));')
    return emitted.ordinary(row, pc, 1, 1, 0) == body


def extra_effect(raw, load, pc, op, row, *, protected=2):
    """Only unpredicated, non-writeback rows that preserve the chosen argument."""
    rd, rn, rm = (op >> 12) & 15, (op >> 16) & 15, op & 15
    if rd == protected or rd > 12 or rn == protected or rn > 12:
        return False
    if op & 0xfff00000 == 0xe5900000:
        return emitted.ordinary(row, pc, 2, 1, 1) == emitted.load_effect(pc, rd, rn, op & 4095, True)
    if op & 0xfff00000 == 0xe5c00000:
        return _byte_memory(row, pc, rd, rn, op & 4095, load=False)
    if op & 0xfff000f0 == 0xe1d000d0:
        return _byte_memory(row, pc, rd, rn, ((op >> 4) & 0xf0) | rm, load=True)
    if op & 0xffff0000 == 0xe3a00000:
        return emitted.immediate(raw, load, pc, rd, row) is not None
    if op & 0xfff00000 == 0xe2800000:
        rotation = 2*((op >> 8) & 15)
        imm = op & 255
        value = ((imm >> rotation) | (imm << (32-rotation))) & 0xffffffff
        effect = (f'uint32_t_rn_K=g_cpu.R[{rn}];uint32_t_r_K;_r_K=_rn_K+0x{value:08X}u;'
                  f'g_cpu.R[{rd}]=_r_K;')
    elif op & 0xfff00ff0 == 0xe0800000 and rm <= 12:
        effect = (f'uint32_t_rm_K=g_cpu.R[{rm}];uint32_t_op2_K;uint32_t_co_K;_op2_K=_rm_K;'
                  f'_co_K=cpsr_c();uint32_t_rn_K=g_cpu.R[{rn}];uint32_t_r_K;_r_K=_rn_K+_op2_K;'
                  f'g_cpu.R[{rd}]=_r_K;')
    else:
        return False
    return emitted.ordinary(row, pc, 1) == effect


def _anchor(package, meta, root, image, name, ancestors, cache):
    selected = [b for b in meta['extra_banks'] if b['id'] == name]
    if len(selected) != 1 or selected[0].get('root_evidence_kind') != 'reviewed_r2_callback_cfg_entry':
        raise ValueError('a prior independently reviewed R2 callback bank is required')
    bank = selected[0]
    raw = inventory._file(package, name+'.bin').read_bytes()
    ident = callers._bind_bank(bank, raw)
    context = inventory._context(package, name, raw, ident['runtime_start'], bank['entry_count'])
    path = inventory.links.checked(bank['evidence'], root)
    report = inventory._json(path)
    # This reopens and validates the independent resident review, its instruction
    # ranges, the original request and its matching immutable parent/caller proof.
    inventory._root_proof(context,bank,report,package,root,image,meta,ancestors,cache)
    return dict(bank=name, contract=report['request']['contract'], review_sha256=report['review_sha256'],
                request_sha256=report['request_sha256'], report_sha256=hashlib.sha256(path.read_bytes()).hexdigest())


def _group(package, meta, root, image, sources, overlays, *, anchor, ancestors, cache):
    first = sources[0]
    raw = inventory._file(package,first['id']+'.bin').read_bytes()
    identity = callers._bind_bank(first,raw)
    load, end = identity['runtime_start'], identity['runtime_start']+len(raw)
    resident = meta['images'][0]['load']
    if load < resident+len(image) and resident < end:
        return None
    known, names = shared.registrations(package, raw, identity, overlays)
    callee = anchor['contract']['callee']
    pending = []
    for pc, _ in callers.locate_reached_loads(raw,load,known,callee):
        op = emitted.word(raw,load,pc)
        slot = pc + 8 + (op & 4095)*(1 if op & 0x800000 else -1)
        if slot % 4 or not load <= slot <= end-4:
            continue
        target = emitted.word(raw,load,slot)
        if target % 4 == 0 and load <= target <= end-4 and (target,'arm') not in known:
            pending.append(pc)
    if not pending:
        return None

    sites, proofs = [], []
    for bank in sources:
        name = bank['id']
        table = inventory._file(package,name+'_dispatch.c').read_text()
        starts = [pc for pc in pending if f'{{0x{pc:08X}u, 0u,' in table]
        if not starts:
            continue
        rows, proof = shared.loader_source(package,root,image,meta,bank,raw,known,source_kinds=ORIGINS,
                                           ancestors=ancestors,proof_cache=cache)
        found = []
        for pc in starts:
            if pc not in rows:
                continue
            site, _ = callers._scan(pc,rows,raw,load,callee,extra_effect=extra_effect)
            if site and site['mode'] == 'arm' and (site['address'],'arm') not in known:
                found.append(dict(site,bank=name))
        if found:
            proofs.append(proof)
            sites.extend(found)
    if sites:
        targets = sorted({s['address'] for s in sites})
        return dict(identity=dict(cpu=0,source_kind='owned_rom_overlay',**identity),proof_kind=PROOF_KIND,
                    family_anchor=anchor,execution='UNOBSERVED',registration_banks=names,source_proofs=proofs,
                    sites=sites,novelty_known=True,novel_case_count=len(targets),
                    novel_case_roots=[dict(address=pc,mode='arm') for pc in targets])


def inspect(package, meta, root, anchor_bank, *, ancestors=(), proof_cache=None):
    package = inventory.links.checked(package,root)
    if package in ancestors or len(ancestors) >= 16:
        raise ValueError('R2 factory proof parent cycle/depth')
    if proof_cache is None:
        proof_cache = {}
    image = inventory._file(package,'image0.bin').read_bytes()
    anchor = _anchor(package,meta,root,image,anchor_bank,ancestors,proof_cache)
    scan = partial(_group,anchor=anchor,ancestors=ancestors,cache=proof_cache)
    return shared.loader_inventory(package,meta,root,scan,source_kinds=ORIGINS)
