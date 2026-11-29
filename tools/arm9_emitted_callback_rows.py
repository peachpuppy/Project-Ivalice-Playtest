"""Corroborate original, registered ARM rows with ordinary pinned C emission.

The matching functions are shared with the staged ARM9 callback planner.
"""
import re

import arm7_arm_coverage as arm
import prepare_private_resident_links as links
from private_overlay_loader_roots import word


ROW = re.compile(r'^\s*\{0x([\da-fA-F]+)u,\s*0u,\s*(\w+),\s*&(g_validation_\w+)\},\s*$', re.M)


def address(value):
    if type(value) is not int or not 0 <= value <= 0xffffffff or value % 4:
        raise ValueError('aligned unsigned ARM address required')
    return value


def certified_rows(source, dispatch, raw, load, known=()):
    """Join actual ARM labels to the dispatch function and its exact validation bytes."""
    dispatch = links._code_mask(dispatch)[0]
    arrays = {name: bytes(int(t, 16) for t in re.findall(r'0x([0-9a-fA-F]{2})u', body))
              for name, body in re.findall(r'uint8_t (g_validation_\w+)\[\] = \{([^}]*)\};', dispatch)}
    valid = {}
    for name, base, length, blob in re.findall(
            r'NdsStaticValidation (g_validation_\w+) = \{0x([\da-fA-F]+)u, (\d+)u, (\w+),', dispatch):
        base, length = int(base, 16), int(length)
        if (length and load <= base <= load + len(raw) - length and
                arrays.get(blob) == raw[base-load:base-load+length]):
            valid[name] = (base, base+length)
    owners = {}
    guards = {}
    for pc, fn, descriptor in ROW.findall(dispatch):
        pc = int(pc, 16)
        if pc in owners:
            raise ValueError('ambiguous same-bank ARM row')
        lo, hi = valid.get(descriptor, (0, 0))
        owners[pc] = fn if lo <= pc <= hi-4 else None
        if owners[pc]:
            guards.setdefault(fn, set()).add((lo, hi))
    source = source.replace('\r\n', '\n')
    mask, comments = links._code_mask(source)
    result = {}
    for fn in arm._ARM_FUNCTION.finditer(source):
        start, end = int(fn[1], 16), int(fn[2], 16)
        if (fn.start() not in comments or mask[fn.start(3):fn.end(3)] != fn[3]
                or not load <= start < end <= load+len(raw)):
            continue
        body = mask[fn.start(4):fn.end(4)]
        labels = list(links.ALL_LABEL.finditer(body))
        for i, label in enumerate(labels):
            pc = int(label[1], 16)
            annotated = arm._ARM_LABEL.match(fn[4], label.start())
            # A pruned row can still execute in the same generated straight-line
            # function. Require its own version's registration and byte guard.
            covered = (pc not in owners and (pc, 'arm') in known and
                       any(lo <= pc <= hi-4 for lo, hi in guards.get(fn[3], ())))
            if not annotated or (owners.get(pc) != fn[3] and not covered) or not start <= pc <= end-4:
                continue
            if pc in result:
                raise ValueError('ambiguous matching function body')
            nxt = labels[i+1] if i+1 < len(labels) else None
            code = links._compact(body[annotated.end():nxt.start() if nxt else len(body)])
            result[pc] = (fn[3], code, int(nxt[1], 16) if nxt else None)
    return result


def prelude(pc, cost):
    # The shared Thumb prelude differs only in the state bit for code timing.
    return links._compact(links._pair_prelude(pc, cost)).replace(f'0x{pc:08X}u,1))', f'0x{pc:08X}u,0))')


def ordinary(row, pc, cost, mem9=0, mem7=0):
    """Return only the executable guest effect of a pinned ordinary straight row."""
    _, code, nxt = row
    if nxt != pc+4:
        return None
    head, h = prelude(pc, cost), f'{pc:08X}'
    tail = (f'g_cpu.R[15]=0x{pc+4:08X}u;runtime_tick(g_nds_active==NDS_ARM9?'
            f'arm9_cycle_combine(_code_{h},_data_{h},_int_{h},{mem9}u):'
            f'arm7_cycle_combine(_cyc_{h},_data_{h},{mem7}u,(_int_{h}!=0u)));if(runtime_unwinding())return;')
    if code.startswith(head) and code.endswith(tail):
        return code[len(head):-len(tail)].replace('_'+h, '_K')
    return None


def load_effect(pc, rd, rn, imm, add):
    base = f'0x{pc+8:08X}u' if rn == 15 else f'g_cpu.R[{rn}]'
    delta = '+_off_K' if add else '-_off_K'
    return (f'uint32_t_base_K={base};uint32_t_off_K;_off_K=0x{imm:08X}u;'
            f'uint32_t_ea_K=_base_K{delta};uint32_t_post_K=_base_K{delta};'
            '{uint32_t_m=runtime_mem_cycles(_ea_K,4u,0u);_cyc_K+=_m;_data_K+=_m;}'
            'uint32_t_v_K;{uint32_t_w=bus_read_u32(_ea_K&~3u);uint32_t_rot=(_ea_K&3u)*8u;'
            '_v_K=(_rot==0u)?_w:((_w>>_rot)|(_w<<(32u-_rot)));}'
            f'g_cpu.R[{rd}]=_v_K;')


def literal(raw, load, pc, rd, row):
    op = word(raw, load, pc)
    if op & 0xff7ff000 != 0xe51f0000 | (rd << 12):
        return None
    imm, add = op & 4095, bool(op & 0x800000)
    slot = pc+8+(imm if add else -imm)
    if slot % 4 or not load <= slot <= load+len(raw)-4:
        return None
    if ordinary(row, pc, 2, 1, 1) == load_effect(pc, rd, 15, imm, add):
        return slot, word(raw, load, slot)
    return None


def immediate(raw, load, pc, rd, row):
    op = word(raw, load, pc)
    if op & 0xfffff000 != 0xe3a00000 | (rd << 12):
        return None
    val, rot = op & 255, ((op >> 8) & 15)*2
    val = ((val >> rot) | (val << (32-rot))) & 0xffffffff
    if ordinary(row, pc, 1) == f'uint32_t_r_K;_r_K=0x{val:08X}u;g_cpu.R[{rd}]=_r_K;':
        return val
    return None


def registration_call(row, pc, callee):
    """Corroborate the factory call through the actual link use."""
    _, code, _ = row
    h, dst, ret = f'{pc:08X}', f'0x{callee:08X}u', f'0x{pc+4:08X}u'
    before = (prelude(pc, 3) + f'g_cpu.R[14]={ret};g_cpu.R[15]={dst};runtime_call_push_return({ret});'
              f'runtime_tick(g_nds_active==NDS_ARM9?arm9_refill_cycles({dst}):arm7_refill_cycles({dst}));'
              f'if(runtime_unwinding())return;_cyc_{h}=0u;_code_{h}=0u;_data_{h}=0u;_int_{h}=0u;'
              f'runtime_live_transfer(0x{h}u,{dst},NDS_LIVE_TRANSFER_BL);'
              f'{{staticNdsLinkSlot_lnk_{h}_c={{0,0u,{dst},0}};runtime_link_call(&_lnk_{h}_c);}}')
    return code.startswith(before)
