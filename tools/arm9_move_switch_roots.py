"""Read-only ARM9 overlay case roots for CMP / MOV Rd,#0 / ADDLS PC,PC,Ri,LSL #2."""
import struct

import arm9_emitted_callback_rows as emitted
import arm9_inline_switch_inventory as inventory
import arm9_r2_callbacks as callbacks
import prepare_private_resident_links as links


PROOF_KIND = 'arm9_cmp_mov_zero_addls_inline_cases_v1'


def _dispatch_effect(code, pc, index, *, condition=9):
    """Match the executed PC write and ARM dispatch, optionally predicated."""
    h = f'{pc:08X}'
    cost = f'_cyc_{h}=3u;_int_{h}=0u;'
    head = emitted.prelude(pc, 3)[:-len(cost)]
    guard = '' if condition is None else f'if(arm_cond_passes_i(0x{condition:x}u)){{'
    taken = (
        head + guard + cost
        + f'uint32_t_rm_{h}=g_cpu.R[{index}];uint32_t_op2_{h};uint32_t_co_{h};'
        f'_op2_{h}=_rm_{h}<<2;_co_{h}=(_rm_{h}>>30)&1u;'
        f'uint32_t_rn_{h}=0x{pc+8:08X}u;uint32_t_r_{h};_r_{h}=_rn_{h}+_op2_{h};'
        f'uint32_t_pc_{h}=_r_{h}&~3u;g_cpu.R[15]=_pc_{h};'
        f'runtime_tick(g_nds_active==NDS_ARM9?arm9_cycle_combine(_code_{h},_data_{h},_int_{h},0u)'
        f'+arm9_refill_cycles((_pc_{h})):arm7_cycle_combine(_cyc_{h},_data_{h},0u,(_int_{h}!=0u)));'
        'if(runtime_unwinding())return;'
    )
    trace = f'runtime_live_transfer(0x{h}u,_pc_{h},NDS_LIVE_TRANSFER_PC_WRITE);'
    jump = f'runtime_dispatch(_pc_{h});return;' + ('}' if condition is not None else '')
    return code.startswith((taken + trace + jump, taken + jump))


def _case_slots(raw, load, table, count):
    """Apply the existing inline collector's positive slot encodings."""
    if table + 4 * count > load + len(raw):
        return None
    kinds = []
    for (op,) in struct.iter_unpack('<I', raw[table-load:table-load+4*count]):
        if op & 0xff000000 == 0xea000000:
            kinds.append('direct_branch')
        elif op & 0xffff0000 == 0xe8bd0000 and op & 0x8000 and not op & 0x2000:
            kinds.append('stack_return')
        else:
            return None
    return kinds


def plan(bank, raw, source, dispatch, known, *, max_cases=256):
    """Return (novel ARM (address, mode) keys, site evidence) without writing files.

    The caller supplies a previously verified rooted bank and the complete set of
    registered keys for precisely its overlay identity. This verifier rechecks
    the selected bank payload, registrations and their emitted functions.
    """
    if type(max_cases) is not int or not 1 <= max_cases <= 256:
        raise ValueError('finite inline case bound required')
    identity = callbacks._bind_bank(bank, raw)
    if bank.get('root_evidence_kind') not in callbacks.POSITIVE | {'reviewed_r2_callback_cfg_entry'}:
        raise ValueError('verified rooted ARM9 overlay required')
    load = identity['runtime_start']
    own = inventory._dispatch(bank['id'], links._code_mask(dispatch)[0], raw, load, bank['entry_count'])
    known = set(known)
    if not own <= known:
        raise ValueError('same-version registration union omits selected bank rows')
    rows = emitted.certified_rows(source, dispatch, raw, load, known)
    seeds = set()
    sites = []
    for pc, compare_row in sorted(rows.items()):
        move, jump = pc + 4, pc + 8
        move_row, jump_row = rows.get(move), rows.get(jump)
        if (not move_row or not jump_row or compare_row[0] != move_row[0] or move_row[0] != jump_row[0]
                or compare_row[2] != move or move_row[2] != jump):
            continue
        cmp_op, move_op, jump_op = struct.unpack_from('<3I', raw, pc-load)
        index, dest = (cmp_op >> 16) & 15, (move_op >> 12) & 15
        if (cmp_op & 0xfff0f000 != 0xe3500000 or index == 15
                or move_op != (0xe3a00000 | dest << 12) or dest in (15, index)
                or jump_op != (0x908ff100 | index)):
            continue
        byte, rotation = cmp_op & 255, 2 * ((cmp_op >> 8) & 15)
        maximum = ((byte >> rotation) | (byte << (32-rotation))) & 0xffffffff
        if maximum + 1 > max_cases:
            continue
        imm = f'0x{maximum:08X}u'
        compare = (f'uint32_t_rn_K=g_cpu.R[{index}];uint32_t_r_K;_r_K=_rn_K-{imm};'
                   f'arm_set_nzcv_sub(_rn_K,{imm},_r_K);')
        if (emitted.ordinary(compare_row, pc, 1) != compare
                or emitted.immediate(raw, load, move, dest, move_row) != 0
                or not _dispatch_effect(jump_row[1], jump, index)):
            continue
        table = jump + 8
        kinds = _case_slots(raw, load, table, maximum + 1)
        if kinds is None:
            continue
        cases = list(range(table, table + 4 * len(kinds), 4))
        sites.append(dict(proof_kind=PROOF_KIND, bank=bank['id'], identity=identity,
                          function=compare_row[0], compare=pc, move=move, dispatch=jump,
                          index_register=index, move_register=dest, maximum_index=maximum,
                          instruction_words=[cmp_op, move_op, jump_op], cases=cases, case_kinds=kinds))
        seeds.update((addr, 'arm') for addr in cases if (addr, 'arm') not in known)
    return seeds, sites
