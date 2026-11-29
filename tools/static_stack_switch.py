"""Prove conditional ARM case roots for an unsigned, stack-reloaded inline switch."""
from functools import partial
import struct

import arm9_emitted_callback_rows as emitted
import arm9_move_switch_roots as move
import arm9_r2_callbacks as effects
import observed_signed_switch as signed
import static_signed_switch as shared


PROOF_KIND = 'arm9_unsigned_stack_reload_inline_branches_v1'
SOURCE_KINDS = ('observed_frontier_cfg_entry', 'static_loader_direct_entry')


def _move(op, index):
    dest, src = (op >> 12) & 15, op & 15
    return op & 0xffff0ff0 == 0xe1a00000 and dest <= 12 and src <= 12 and dest != index


def _target(raw, load, pc):
    return shared.inventory.links.branch_target(raw, load, pc, 'arm')[0]


def decode(raw, load, first):
    """Decode the nine-instruction path, padding, exact table extent and ARM targets."""
    if first % 4 or not load <= first <= load + len(raw) - 40:
        return None
    words = struct.unpack_from('<10I', raw, first-load)
    read, mov1, cmp, other, mov2, store, bhi, reload, add, padding = words
    index = (read >> 12) & 15
    maximum = cmp & 255
    src, temp, dst = (op & 4095 for op in (read, other, store))
    if (index > 12 or read != (0xe59d0000 | index << 12 | src) or reload != read
            or not _move(mov1, index) or not _move(mov2, index)
            or cmp != (0xe3500000 | index << 16 | maximum)
            or other != (0xe59d0000 | index << 12 | temp)
            or store != (0xe58d0000 | index << 12 | dst)
            or any(offset % 4 or offset > 252 for offset in (src, temp, dst))
            or len({src, temp, dst}) != 3 or bhi >> 24 != 0x8a
            or add != (0xe08ff100 | index) or padding != 0xe1a00000):
        return None
    # The only intervening write and both reads use SP with no writeback.
    # Aligned relative offsets keep distinct aligned bus words even if SP is unaligned.
    table = first + 40
    end = table + 4*(maximum+1)
    if end > load+len(raw):
        return None
    default = _target(raw, load, first+24)
    cases = list(range(table, end, 4))
    targets = []
    for pc in cases:
        if emitted.word(raw, load, pc) >> 24 != 0xea:
            return None
        targets.append(_target(raw, load, pc))
    if any(not load <= pc <= load+len(raw)-4 or first <= pc < end for pc in [default]+targets):
        return None
    return dict(first_load=first, compare=first+8, upper_branch=first+24, reload=first+28,
                dispatch=first+32, index_register=index, maximum_index=maximum, default_target=default,
                index_stack_offset=src, temporary_stack_offset=temp, store_stack_offset=dst,
                instruction_words=list(words), cases=cases, branch_targets=targets, mode='arm',
                path_condition='The registered first load and reload execute in the same ordinary stack '
                               'frame, the index word remains stable against external writes, and its '
                               'unsigned value is at most the comparison immediate.')


def _tables(raw, load):
    # Each permitted ADD PC,PC,Rm,LSL #2 has these three high bytes.
    marker = bytes.fromhex('f1 8f e0')
    pos = raw.find(marker, 33)
    while pos >= 0:
        table = decode(raw, load, load+pos-33)
        if table is not None:
            yield table
        pos = raw.find(marker, pos+1)


def _move_effect(row, pc, op):
    dest, src = (op >> 12) & 15, op & 15
    effect = (f'uint32_t_rm_K=g_cpu.R[{src}];uint32_t_op2_K;uint32_t_co_K;_op2_K=_rm_K;'
              f'_co_K=cpsr_c();uint32_t_r_K;_r_K=_op2_K;g_cpu.R[{dest}]=_r_K;')
    return emitted.ordinary(row, pc, 1) == effect


def emitted_function(site, rows, known, raw, load):
    first, last = site['first_load'], site['dispatch']
    path = range(first, last+1, 4)
    if ((site['default_target'], 'arm') not in known
            or any(pc not in rows or (pc, 'arm') not in known for pc in path)
            or len({rows[pc][0] for pc in path}) != 1
            or any(rows[pc][2] != pc+4 for pc in path[:-1])):
        return None
    index = site['index_register']
    for off, stack in ((0, site['index_stack_offset']), (12, site['temporary_stack_offset']),
                       (28, site['index_stack_offset'])):
        pc = first+off
        if emitted.ordinary(rows[pc], pc, 2, 1, 1) != emitted.load_effect(pc, index, 13, stack, True):
            return None
    if (not _move_effect(rows[first+4], first+4, emitted.word(raw, load, first+4))
            or not signed._compare(rows[first+8], first+8, index, site['maximum_index'])
            or not _move_effect(rows[first+16], first+16, emitted.word(raw, load, first+16))
            or not effects._store_matches(rows[first+20], first+20, 13, index, site['store_stack_offset'], 4)
            or not signed._upper_branch(rows[first+24], first+24, site['default_target'], condition=8)
            or not move._dispatch_effect(rows[last][1], last, index, condition=None)):
        return None
    return rows[first][0]


def _eligible(tables, dispatch):
    # A negative-only prefilter. The full proof checks the dispatch table and byte descriptors.
    return any(f"{{0x{site['first_load']:08X}u, 0u," in dispatch for site in tables)


def inspect(package, meta, root):
    scan = partial(shared._group, find_tables=_tables, match_function=emitted_function,
                   source_kinds=SOURCE_KINDS, proof_kind=PROOF_KIND, eligible=_eligible)
    return shared.loader_inventory(package, meta, root, scan, source_kinds=SOURCE_KINDS)
