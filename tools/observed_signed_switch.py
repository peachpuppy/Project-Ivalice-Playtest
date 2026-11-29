"""Recognize one observed, signed-bounds ARM branch table in its registered source."""
import struct

import arm9_emitted_callback_rows as emitted
import arm9_move_switch_roots as move
import prepare_private_resident_links as links


PROOF_KIND = 'arm9_cmp_bgt_cmp_zero_addge_inline_branches_v1'


def _compare(row, pc, index, value):
    imm = f'0x{value:08X}u'
    effect = (f'uint32_t_rn_K=g_cpu.R[{index}];uint32_t_r_K;_r_K=_rn_K-{imm};'
              f'arm_set_nzcv_sub(_rn_K,{imm},_r_K);')
    return emitted.ordinary(row, pc, 1) == effect


def _upper_branch(row, pc, target, *, condition=12):
    h, dest = f'{pc:08X}', f'0x{target:08X}u'
    cost = f'_cyc_{h}=3u;_int_{h}=0u;'
    head = emitted.prelude(pc, 3)[:-len(cost)]
    taken = (f'{head}if(arm_cond_passes_i(0x{condition:x}u)){{{cost}g_cpu.R[15]={dest};'
             f'runtime_tick(g_nds_active==NDS_ARM9?arm9_refill_cycles({dest}):arm7_refill_cycles({dest}));'
             'if(runtime_unwinding())return;')
    trace = f'runtime_live_transfer(0x{h}u,{dest},NDS_LIVE_TRANSFER_B);'
    finish = (f'{{staticNdsLinkSlot_lnk_{h}_b={{0,0u,{dest},0}};runtime_link_branch(&_lnk_{h}_b);}}return;}}'
              f'g_cpu.R[15]=0x{pc+4:08X}u;runtime_tick(g_nds_active==NDS_ARM9?'
              f'arm9_cycle_combine(_code_{h},_data_{h},_int_{h},0u):'
              f'arm7_cycle_combine(_cyc_{h},_data_{h},0u,(_int_{h}!=0u)));if(runtime_unwinding())return;')
    return row[1] in (taken + finish, taken + trace + finish)


def site(bank, raw, source, dispatch, known, recent, key):
    """The caller binds bank provenance, full payload, registration union and live stop."""
    if key[1] != 'arm' or len(recent) < 4:
        return None
    last = int(recent[-1][1], 16)
    first = last - 12
    path = list(range(first, last+1, 4))
    if [(int(c), int(a, 16), mode) for c, a, mode in recent[-4:]] != [(0, a, 'ARM') for a in path]:
        return None
    table = decode(raw, bank['runtime_start'], first)
    if table is None or key[0] not in table['cases'] or key in known:
        return None
    rows = emitted.certified_rows(source, dispatch, raw, bank['runtime_start'], known)
    function = emitted_function(table, rows, known, raw, bank['runtime_start'])
    if function is None:
        return None
    return dict(proof_kind=PROOF_KIND, bank=bank['id'], function=function, **table)


def decode(raw, load, first, *, interposed=None):
    """Decode both signed guards, both defaults and every bounded branch slot."""
    if interposed not in (None, 'mov_zero', 'ldr_word'):
        raise ValueError('unknown signed guard variant')
    last = first + (16 if interposed else 12)
    if first % 4 or first < load or last + 4 > load + len(raw):
        return None
    words = struct.unpack_from('<5I' if interposed else '<4I', raw, first-load)
    upper = words[0]
    branch, lower, add = words[-3:]
    index, maximum = (upper >> 16) & 15, upper & 255
    if (index == 15 or upper != (0xe3500000 | index << 16 | maximum)
            or branch >> 24 != 0xca or lower != (0xe3500000 | index << 16)
            or add != (0xa08ff100 | index)):
        return None

    if interposed:
        dest = (words[1] >> 12) & 15
        if dest in (index, 15):
            return None
        if interposed == 'mov_zero' and words[1] != (0xe3a00000 | (dest << 12)):
            return None
        if interposed == 'ldr_word':
            base = (words[1] >> 16) & 15
            if base == 15 or dest == 13 or words[1] != (0xe5900000 | (base << 16) | (dest << 12)):
                return None
    upper_branch = last - 8
    table = last + 8
    end = table + 4*(maximum+1)
    if end > load + len(raw) - 4 or links.branch_target(raw, load, upper_branch, 'arm') != (end, 'arm'):
        return None
    cases = list(range(table, end, 4))
    # Also validate the negative-index fallthrough. The load variant permits
    # a pop to PC; its destination depends on the guest stack at execution.
    targets = []
    kinds = []
    for addr in [last+4] + cases:
        word, = struct.unpack_from('<I', raw, addr-load)
        if interposed == 'ldr_word' and word & 0xffffa000 == 0xe8bd8000:
            kinds.append('stack_pop_pc')
            targets.append(None)
            continue
        if word >> 24 != 0xea:
            return None
        target, _ = links.branch_target(raw, load, addr, 'arm')
        if target % 4 or not load <= target <= load + len(raw) - 4 or first <= target < end:
            return None
        targets.append(target)
        kinds.append('direct_branch')

    result = dict(compare=first, upper_branch=upper_branch, lower_compare=last-4, dispatch=last,
                  index_register=index, maximum_index=maximum, instruction_words=list(words),
                  negative_target=targets[0], upper_target=end, cases=cases, branch_targets=targets[1:])
    if interposed == 'mov_zero':
        result.update(move=first+4, move_register=dest)
    elif interposed == 'ldr_word':
        result.update(load_word=first+4, base_register=base, destination_register=dest,
                      negative_kind=kinds[0], case_kinds=kinds[1:])
    return result


def emitted_function(table, rows, known, raw, load):
    """Bind the decoded guard to one registered, fallthrough-connected ARM function."""
    first, last = table['compare'], table['dispatch']
    index, maximum, end = table['index_register'], table['maximum_index'], table['upper_target']
    path = range(first, last+1, 4)
    if any(addr not in rows or (addr, 'arm') not in known for addr in path):
        return None
    if 'move' in table:
        pc = table['move']
        if emitted.immediate(raw, load, pc, table['move_register'], rows[pc]) != 0:
            return None
    if 'load_word' in table:
        pc = table['load_word']
        effect = emitted.load_effect(pc, table['destination_register'], table['base_register'], 0, True)
        if emitted.ordinary(rows[pc], pc, 2, 1, 1) != effect:
            return None
    branch, lower = table['upper_branch'], table['lower_compare']
    if (len({rows[a][0] for a in path}) != 1 or any(rows[a][2] != a+4 for a in path[:-1])
            or not _compare(rows[first], first, index, maximum)
            or not _upper_branch(rows[branch], branch, end)
            or not _compare(rows[lower], lower, index, 0)
            or not move._dispatch_effect(rows[last][1], last, index, condition=10)):
        return None
    return rows[first][0]
