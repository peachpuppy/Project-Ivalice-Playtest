"""Read-only caller-side inventory for the reviewed ARM9 R2 callback factory."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re

import arm9_emitted_callback_rows as emitted
import arm9_inline_switch_inventory as inventory
import prepare_private_resident_links as links
import private_overlay_source as overlay


CONTRACT = 'arm9-r2-wrapper-forward-store-offset-zero-dispatch-blx-v1'
POSITIVE = {'static_loader_direct_entry', 'observed_frontier_cfg_entry', 'inline_switch_case_cfg_entry', 'static_field_callback_cfg_entry'}
WIDTH = links.WIDTH


def identity(bank):
    return {key: bank[key] for key in inventory.IDENTITY}


def _bind_bank(bank, raw):
    ident = identity(bank)
    load = ident['runtime_start']
    if (type(bank.get('cpu')) is not int or bank['cpu'] != 0 or bank.get('source_kind') != 'owned_rom_overlay'
            or not re.fullmatch(r'copy_cpu0_[0-9]+', bank['id'])
            or any(type(v) is not int or v < 0 for k, v in ident.items() if k != 'overlay_sha256')
            or ident['size'] != len(raw) or not 8 <= len(raw) <= overlay.MAX_OVERLAY_BYTES
            or bank.get('source_start') != ident['source_rom_offset'] or load % 4
            or overlay.sha256(raw) != ident['overlay_sha256']):
        raise ValueError('exact ARM9 overlay identity required')
    end = load+len(raw)
    if not (0x02000000 <= load < end <= 0x02400000 or
            0x01000000 <= load < end <= 0x02000000 and (load & 32767)+len(raw) <= 32768):
        raise ValueError('unsupported initialized overlay span')
    return ident


def _registers_only(op, row, pc):
    """Whitelist ordinary argument moves, ADD/SUB immediates and non-writing word loads."""
    rd, rn, rm = (op >> 12) & 15, (op >> 16) & 15, op & 15
    if rd not in (0, 1, 3):
        return False
    if op & 0xffff0ff0 == 0xe1a00000 and rm <= 13:
        expected = (f'uint32_t_rm_K=g_cpu.R[{rm}];uint32_t_op2_K;uint32_t_co_K;_op2_K=_rm_K;'
                    f'_co_K=cpsr_c();uint32_t_r_K;_r_K=_op2_K;g_cpu.R[{rd}]=_r_K;')
        return emitted.ordinary(row, pc, 1) == expected
    if op & 0xfff00000 in (0xe2800000, 0xe2400000) and rn <= 13:
        imm, rot = op & 255, 2*((op >> 8) & 15)
        value = ((imm >> rot) | (imm << (32-rot))) & 0xffffffff
        sign = '+' if op & 0xfff00000 == 0xe2800000 else '-'
        expected = (f'uint32_t_rn_K=g_cpu.R[{rn}];uint32_t_r_K;'
                    f'_r_K=_rn_K{sign}0x{value:08X}u;g_cpu.R[{rd}]=_r_K;')
        return emitted.ordinary(row, pc, 1) == expected
    if op & 0xff700000 == 0xe5100000 and rn <= 13:
        return emitted.ordinary(row, pc, 2, 1, 1) == emitted.load_effect(pc, rd, rn, op & 4095, bool(op & 0x800000))
    return False


def _stack_store(op, row, pc):
    if op & 0xffff0000 == 0xe58d0000:
        size, offset = 4, op & 4095
    elif op & 0xffff00f0 == 0xe1cd00b0:
        size, offset = 2, ((op >> 4) & 0xf0) | (op & 15)
    else:
        return False
    reg = (op >> 12) & 15
    if offset % size or not 0 <= offset <= 256-size or reg >= 15:
        return False
    return _store_matches(row, pc, 13, reg, offset, size)


def _store_matches(row, pc, base, reg, offset, size):
    value = f'g_cpu.R[{reg}]'
    trace = value if size == 4 else f'(uint32_t)({value}&0xFFFFu)'
    write = value if size == 4 else f'(uint16_t)({value}&0xFFFFu)'
    effect = (f'uint32_t_base_K=g_cpu.R[{base}];uint32_t_off_K;_off_K=0x{offset:08X}u;'
              'uint32_t_ea_K=_base_K+_off_K;uint32_t_post_K=_base_K+_off_K;'
              f'{{uint32_t_m=runtime_mem_cycles(_ea_K,{size}u,0u);_cyc_K+=_m;_data_K+=_m;}}'
              f'runtime_trace_event(RUNTIME_TRACE_MEM_WRITE,0x{pc:08X}u,_ea_K&~{size-1}u,{trace},{size}u);'
              f'bus_write_u{size*8}(_ea_K&~{size-1}u,{write});')
    return emitted.ordinary(row, pc, 1, 1, 0) == effect


def _after_r2_memory(op, row, pc):
    """Certify fallthrough with R2 intact; the effective address and I/O effects are unknown."""
    rn, rd, offset = (op >> 16) & 15, (op >> 12) & 15, op & 4095
    # Only argument or callee-saved base registers. Exclude R2 itself, IP, SP, LR and PC.
    if rn > 11 or rn == 2:
        return False
    if op & 0xfff00000 == 0xe5900000 and offset == 0 and 4 <= rd <= 11:
        return emitted.ordinary(row, pc, 2, 1, 1) == emitted.load_effect(pc, rd, rn, 0, True)
    if op & 0xfff00000 == 0xe5800000 and rd <= 11 and offset % 4 == 0:
        return _store_matches(row, pc, rn, rd, offset, 4)
    return False


def _scan(start, rows, raw, load, callee, *, extra_effect=None):
    """Straight predecessor only. Each nonbranch row proves fallthrough to the next label."""
    owner = rows[start][0]
    literal = None
    slots = set()
    stack_stores = False
    for i in range(24):
        pc = start+4*i
        row = rows.get(pc)
        if not row or row[0] != owner:
            return None, 'missing_or_split_row'
        op = emitted.word(raw, load, pc)
        if op >> 24 == 0xeb:
            if not literal or links.branch_target(raw, load, pc, 'arm') != (callee, 'arm'):
                return None, 'different_call_or_missing_r2'
            if not emitted.registration_call(row, pc, callee):
                return None, 'call_emission_differs'
            origin, slot, pointer = literal
            target, mode = pointer & ~1, 'thumb' if pointer & 1 else 'arm'
            width = WIDTH[mode]
            if target % width or not load <= target <= load+len(raw)-width:
                return None, 'callback_outside_typed_overlay_span'
            if any(start <= a <= pc or target < a+4 and a < target+width for a in slots):
                return None, 'literal_overlaps_code'
            return dict(caller_entry=start, function=owner, r2_load=origin, literal_slot=slot, pointer=pointer,
                        address=target, mode=mode, callsite=pc, callee=callee, setup_rows=(pc-origin)//4-1,
                        target_initial_bytes_sha256=overlay.sha256(raw[target-load:target-load+width]),
                        r2_to_bl_sha256=overlay.sha256(raw[origin-load:pc-load+4]),
                        literal_word_sha256=overlay.sha256(raw[slot-load:slot-load+4]),
                        uses_stack_stores=stack_stores), 'matched'
        rd = (op >> 12) & 15
        if rd in (0, 1, 2, 3):
            loaded = emitted.literal(raw, load, pc, rd, row)
            if loaded:
                slots.add(loaded[0])
                if rd == 2:
                    if literal:
                        return None, 'r2_overwritten'
                    literal = (pc, *loaded)
                continue
            if rd in (0, 1, 3) and emitted.immediate(raw, load, pc, rd, row) is not None:
                continue
        if _stack_store(op, row, pc):
            stack_stores = True
            continue
        if literal is not None and _after_r2_memory(op, row, pc):
            continue
        if literal is not None and extra_effect is not None and extra_effect(raw, load, pc, op, row):
            continue
        if not _registers_only(op, row, pc):
            return None, 'unsupported_or_clobber'
    return None, 'entry_window_limit'


def locate_reached_loads(raw, load, reached_rows, callee):
    """Find candidate R2 loads only behind reviewed reached ARM BLs. plan() certifies the emitted path."""
    if not 8 <= len(raw) <= overlay.MAX_OVERLAY_BYTES:
        raise ValueError('bounded initialized overlay required')
    emitted.address(callee)
    reached = set()
    for pc, mode in reached_rows:
        if mode not in WIDTH or type(pc) is not int or pc % WIDTH[mode] or not load <= pc <= load+len(raw)-WIDTH[mode]:
            raise ValueError('reached rows must belong to this initialized overlay')
        if mode == 'arm':
            reached.add(pc)
    starts = set()
    for call in reached:
        if emitted.word(raw, load, call) >> 24 != 0xeb or links.branch_target(raw, load, call, 'arm') != (callee, 'arm'):
            continue
        for distance in range(1, 24):
            pc = call-4*distance
            if pc not in reached:
                break
            if emitted.word(raw, load, pc) & 0xff7ff000 == 0xe51f2000:
                starts.add((pc, 'arm'))
                break
    return sorted(starts)


def plan(bank, raw, source, dispatch, reached_entries, contract, resident_raw, resident_load,
         *, registration_tables=(), coverage_complete=False, required_registration=()):
    """Inputs are manually reviewed statically registered ARM setup entries.

    Their supplied list is not a dynamic witness or a complete constructor CFG
    certificate. This routine certifies the exact argument window if entered.

    registration_tables supplies (same-identity bank, dispatch text) for other retained banks.
    Set coverage_complete only after accounting for the registration banks of this overlay.
    """
    ident = _bind_bank(bank, raw)
    if bank.get('root_evidence_kind') not in POSITIVE:
        raise ValueError('positive overlay bank required')
    load = ident['runtime_start']
    callee = emitted.address(contract['callee'])
    if (contract.get('kind') != CONTRACT or type(resident_load) is not int or resident_load % 4
            or not 0x02000000 <= resident_load < resident_load+len(resident_raw) <= 0x02400000
            or contract.get('resident_sha256') != overlay.sha256(resident_raw)
            or not resident_load <= callee <= resident_load+len(resident_raw)-4
            or load < resident_load+len(resident_raw) and resident_load < load+len(raw)):
        raise ValueError('reviewed distinct resident image and ARM callee required')
    if type(coverage_complete) is not bool:
        raise ValueError('explicit coverage completeness boolean required')
    known = set()
    names = set()
    table_hashes = {}
    for row, table in [(bank, dispatch), *registration_tables]:
        if _bind_bank(row, raw) != ident or row['id'] in names:
            raise ValueError('distinct registration bank of same overlay identity required')
        names.add(row['id'])
        table_hashes[row['id']] = overlay.sha256(table.encode())
        known.update(inventory._dispatch(row['id'], links._code_mask(table)[0], raw, load, row['entry_count']))
    if not set(required_registration) <= known:
        raise ValueError('configured seed missing from exact registration union')
    starts = set(reached_entries)
    if len(starts) > 1024 or any(mode != 'arm' or emitted.address(pc) != pc
            or not load <= pc <= load+len(raw)-4 for pc, mode in starts):
        raise ValueError('bounded typed ARM caller entries required')
    rows = emitted.certified_rows(source, dispatch, raw, load, known)
    sites, counts = {}, Counter()
    for start, _ in sorted(starts):
        if start not in rows:
            counts['missing_registered_caller'] += 1
            continue
        site, status = _scan(start, rows, raw, load, callee)
        counts[status] += 1
        if site:
            key = site['callsite'], site['r2_load']
            if key not in sites:
                sites[key] = dict(site, reached_entries=[])
            sites[key]['reached_entries'].append(start)
    targets = {}
    for site in sites.values():
        key = site['address'], site['mode']
        targets.setdefault(key, []).append(site['callsite'])
    roots = [dict(address=a, mode=m, registered=(a,m) in known, callsites=sorted(set(calls)))
             for (a,m), calls in sorted(targets.items())]
    missing = sum(not root['registered'] for root in roots)
    source_hash = overlay.sha256(source.encode())
    dispatch_hash = overlay.sha256(dispatch.encode())
    for site in sites.values():
        material = dict(identity=ident, bank=bank['id'], resident_sha256=contract['resident_sha256'],
                        source_sha256=source_hash, registration_sha256=table_hashes, site=site)
        site['proof_sha256'] = overlay.sha256(json.dumps(material, sort_keys=True, separators=(',', ':')).encode())
    return dict(schema='ivalice-arm9-r2-callback-caller-plan-v1', identity=ident, bank=bank['id'],
                status='ADVISORY_CALLER_ARGUMENTS', reviewed_entry_count=len(starts),
                contract=dict(kind=CONTRACT, callee=callee, resident_sha256=contract['resident_sha256']),
                source_sha256=source_hash, dispatch_sha256=dispatch_hash,
                registration_banks=sorted(names), registration_sha256=table_hashes,
                coverage_complete=coverage_complete, counts=dict(counts),
                site_count=len(sites), sites=list(sites.values()), target_count=len(roots), roots=roots,
                known_count=len(roots)-missing, missing_from_supplied_banks=missing,
                novel_count=missing if coverage_complete else None,
                typed_seeds=[dict(address=r['address'], mode=r['mode']) for r in roots if not r['registered']]
                            if coverage_complete else [], execution='NOT_RUN')


def inspect(package, bank_name, expected_identity, reached_entries, contract, *, private_root=None, legacy_rom=None):
    """Bind prepared files and original root report. reached_entries is a separate caller review input."""
    root = links.checked(private_root or links.region.DEFAULT_ROOT)
    package = links.checked(package, root)
    if package.parent != root or not re.fullmatch(r'copy_cpu0_[0-9]+', bank_name):
        raise ValueError('explicit package and ARM9 bank required')
    def file(name):
        return links.checked(package/name, package)
    meta = json.loads(file('preparation.json').read_bytes())
    legacy_registration = None
    if legacy_rom is not None:
        import legacy_overlay_registration as compatibility
        meta, legacy_registration = compatibility.registration_view(package, meta, legacy_rom, root)
    banks = meta['extra_banks']
    selected = [b for b in banks if b['id'] == bank_name]
    if len(selected) != 1 or identity(selected[0]) != expected_identity:
        raise ValueError('reviewed overlay identity differs from package')
    bank = selected[0]
    raw = file(bank_name+'.bin').read_bytes()
    _bind_bank(bank, raw)
    if bank.get('root_evidence_kind') not in POSITIVE:
        raise ValueError('positive overlay bank required')
    image = file('image0.bin').read_bytes()
    image_row = meta['images'][0]
    if len(image) != image_row['bytes'] or type(image_row.get('cpu', 0)) is not int or image_row.get('cpu',0) != 0:
        raise ValueError('original ARM9 image metadata differs')
    ctx = inventory._context(package, bank_name, raw, bank['runtime_start'], bank['entry_count'])
    report = inventory._json(links.checked(bank['evidence'], root))
    inventory._root_proof(ctx, bank, report, package, root, image, meta)
    other_tables, incomplete = [], []
    for other in banks:
        if other is bank or other.get('cpu') != 0 or other.get('source_kind') != 'owned_rom_overlay':
            continue
        if any(other[key] != value for key, value in expected_identity.items() if key in other):
            continue
        if not all(key in other for key in inventory.IDENTITY):
            incomplete.append(other['id'])
            continue
        _bind_bank(other, raw)
        if file(other['id']+'.bin').read_bytes() != raw:
            raise ValueError('same-identity overlay payload differs')
        other_tables.append((other, file(other['id']+'_dispatch.c').read_text()))
    result = plan(bank, raw, ctx['source'], file(bank_name+'_dispatch.c').read_text(),
                  reached_entries, contract, image, image_row['load'], registration_tables=other_tables,
                  coverage_complete=not incomplete, required_registration=ctx['roots'])
    result['incomplete_registration_banks'] = incomplete
    result['root_evidence_kind'] = bank['root_evidence_kind']
    if legacy_registration is not None:
        compatibility.validate_unchanged(package, legacy_registration)
        result['legacy_registration'] = legacy_registration
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--request', type=Path, required=True)
    parser.add_argument('--private-root', type=Path, default=links.region.DEFAULT_ROOT)
    parser.add_argument('--legacy-rom', type=Path)
    args = parser.parse_args()
    root = links.checked(args.private_root)
    request = inventory._json(links.checked(args.request, root))
    entered = [(row['address'], row['mode']) for row in request['reached_entries']]
    result = inspect(args.package, request['bank'], request['identity'], entered, request['contract'],
                     private_root=root, legacy_rom=args.legacy_rom)
    print(json.dumps(result))


if __name__ == '__main__':
    main()
