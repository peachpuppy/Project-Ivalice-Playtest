"""Structural ARM CFG facts only: no CPU, flags, memory or instruction evaluator.

Rows come from the separately verified decoder. Edges are potential source edges,
not evidence of dynamic execution, function ownership or a successful return.
"""


def graph(indexed, entry, low, size, resolved_tails=None, maximum=256):
    if any(type(v) is not int for v in (entry, low, size, maximum)) or size <= 0 or size > 1024 or size % 4 or maximum < 1 or maximum > 256:
        raise ValueError('bounded ARM root region required')
    if low < 0 or low % 4 or entry % 4 or not low <= entry < low + size or low + size > 1 << 32:
        raise ValueError('ARM root/window alignment or bounds differ')
    resolved_tails = resolved_tails or {}
    pending = [entry]; seen = set(); edges = []; exits = []; calls = []; services = []; missing = set()
    while pending:
        pc = pending.pop()
        if pc in seen:
            continue
        if not low <= pc < low + size:
            exits.append({'pc': pc, 'kind': 'outside_window'})
            continue
        if pc not in indexed:
            missing.add(pc)
            continue
        if len(seen) >= maximum:
            raise ValueError('static instruction-fact budget exhausted')
        row = indexed[pc]
        if row['pc'] != pc or type(row['cond']) is not int or not 0 <= row['cond'] <= 14:
            raise ValueError('decoder row identity or ARM condition unsupported')
        seen.add(pc); op = row['op'].lower(); conditional = row['cond'] != 14

        def edge(target, kind):
            if type(target) is not int or not 0 <= target <= 0xffffffff or target % 4:
                raise ValueError('ARM static edge alignment or range differs')
            edges.append({'source': pc, 'target': target, 'kind': kind})
            pending.append(target)

        if row['undefined']:
            exits.append({'pc': pc, 'kind': 'undefined'})
        elif op == 'swi':
            services.append({'pc': pc, 'kind': 'swi', 'completion_proved': False})
            edge(pc + 4, 'requires_service_completion')
            if conditional:
                edges.append({'source': pc, 'target': pc + 4, 'kind': 'predicate_false'})
        elif row['call']:
            calls.append({'pc': pc, 'target': None if row['indirect'] else row['target'],
                          'indirect': bool(row['indirect']), 'callee_return_proved': False})
            edge(pc + 4, 'requires_callee_return')
            if conditional:
                edges.append({'source': pc, 'target': pc + 4, 'kind': 'predicate_false'})
        elif op == 'b':
            edge(row['target'], 'branch')
            if conditional:
                edge(pc + 4, 'predicate_false')
        elif row['ret'] or (op == 'ldm' and row['brn'] == 13 and row['regs'] & 0x8000):
            exits.append({'pc': pc, 'kind': 'return_shape', 'conditional': conditional})
            if conditional:
                edge(pc + 4, 'predicate_false')
        elif row['indirect']:
            if pc in resolved_tails:
                if op != 'bx' or row['call']:
                    raise ValueError('resolved tail requires non-call BX source')
                edge(resolved_tails[pc], 'externally_proved_literal_tail')
            else:
                exits.append({'pc': pc, 'kind': 'unresolved_indirect'})
            if conditional:
                edge(pc + 4, 'predicate_false')
        elif row['pcwrite']:
            exits.append({'pc': pc, 'kind': 'unresolved_pc_write'})
            if conditional:
                edge(pc + 4, 'predicate_false')
        else:
            edge(pc + 4, 'fallthrough')
    return {'entry': entry, 'visited': sorted(seen), 'missing': sorted(missing),
            'edges': sorted(edges, key=lambda e: (e['source'], e['target'], e['kind'])),
            'exits': sorted(exits, key=lambda e: (e['pc'], e['kind'])),
            'calls': sorted(calls, key=lambda e: e['pc']),
            'services': services,
            'function_ownership_proved': False, 'dynamic_path_proved': False,
            'original_execution_admitted': False}


def zero_comparison_edges(indexed, pc, maximum=4):
    """Associate a CMP-immediate-zero with a later EQ/NE B, not its outcome.

    Only unconditional, non-flag-setting register moves may intervene. Their
    decoder flag-setting marker must be explicitly the integer zero; missing,
    unknown or malformed metadata is not evidence of flag preservation. No
    register/flag value is calculated. Returned edges label source predicates.
    """
    if type(maximum) is not int or not 1 <= maximum <= 8 or type(pc) is not int or not 0 <= pc <= 0xfffffffc or pc % 4:
        raise ValueError('bounded comparison/branch neighborhood required')
    comparison = indexed[pc]
    if comparison['pc'] != pc or comparison['op'].lower() != 'cmp' or comparison['cond'] != 14 or not comparison['immediate'] or comparison['imm'] != 0:
        raise ValueError('unconditional encoded zero comparison required')
    prefix = []
    for offset in range(1, maximum + 1):
        address = pc + 4 * offset
        if address not in indexed:
            raise ValueError('comparison/branch evidence incomplete')
        row = indexed[address]; op = row['op'].lower()
        if row['pc'] != address or address > 0xfffffffc:
            raise ValueError('source row identity or range differs')
        if op == 'b' and row['cond'] in (0, 1):
            if type(row['target']) is not int or not 0 <= row['target'] <= 0xfffffffc or row['target'] % 4 or address + 4 > 0xffffffff:
                raise ValueError('source branch target or continuation differs')
            return {'comparison': pc, 'branch': address, 'intervening': prefix,
                    'zero_edge': row['target'] if row['cond'] == 0 else address + 4,
                    'nonzero_edge': address + 4 if row['cond'] == 0 else row['target'],
                    'predicate_evaluated': False}
        flags = row.get('flags')
        if op != 'mov' or row['cond'] != 14 or type(flags) is not int or flags != 0 or row.get('rd') == 15 or row['pcwrite'] or row['call'] or row['indirect'] or row['undefined']:
            raise ValueError('intervening operation does not preserve source predicate')
        prefix.append(address)
    raise ValueError('no supported source branch within neighborhood')


def stack_contract(save, returns):
    """Check encoded SP save/restore slot shapes, not stack contents or execution."""
    if not returns or save['cond'] != 14 or save['op'].lower() != 'stm' or save['brn'] != 13 or save['bl_load'] or not save['bl_wb'] or not save['bl_pre'] or save['bl_add']:
        raise ValueError('checked STMDB SP save shape required')
    registers = save['regs']
    if type(registers) is not int or not 0 < registers <= 0xffff or not registers & 0x4000 or registers & 0xa000 or save['raw'] & (1 << 22):
        raise ValueError('unsupported saved register/status shape')
    wanted = (registers & ~0x4000) | 0x8000
    for restore in returns:
        if type(restore['cond']) is not int or not 0 <= restore['cond'] <= 14 or restore['op'].lower() != 'ldm' or restore['brn'] != 13 or not restore['bl_load'] or not restore['bl_wb'] or restore['bl_pre'] or not restore['bl_add'] or restore['regs'] != wanted or restore['raw'] & (1 << 22):
            raise ValueError('matching checked LDMIA SP/PC restore required')
    return {'save_bytes': 4 * bin(registers).count('1'),
            'saved_registers': [i for i in range(16) if registers & (1 << i)],
            'return_shapes': len(returns), 'LR_slot_restored_to_PC': True,
            'SP_runtime_alignment_and_range_still_required': True,
            'function_ownership_proved': False}


def checked_buffer_offset(address):
    """Byte offset in the existing CPU0 harness's saved-region concatenation.

    This describes its supplied mapping, not a general DS memory model. It reads
    no bytes and does not evaluate a guest memory operation. DTCM takes priority.
    """
    if type(address) is not int or not 0 <= address <= 0xffffffff:
        raise ValueError('guest address metadata required')
    if 0x027e0000 <= address < 0x027e4000:
        return 0x400000 + address - 0x027e0000
    if 0x01ff8000 <= address < 0x02000000:
        return 0x404000 + address - 0x01ff8000
    if 0x02000000 <= address < 0x03000000:
        return (address - 0x02000000) & 0x3fffff
    raise ValueError('outside declared saved CPU0 regions')
