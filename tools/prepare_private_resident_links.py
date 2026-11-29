"""Close bounded resident dispatch gaps from existing constant native links.

No game run or stopped PC is required. Generated coverage is speculative until
exercised. Only one unchanged resident image is considered; overlays and copied
code versions are preserved separately, never unioned by virtual address.
"""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import re

import extend_private_resident_region as region
from retain_private_dev_boot import activity, checked

LINK = re.compile(r'NdsLinkSlot\s+_lnk_([0-9A-Fa-f]+)_([bcf])\s*=\s*'
                  r'\{0,\s*0u,\s*0x([0-9A-Fa-f]+)u,\s*0\}')
WIDTH = {'arm': 4, 'thumb': 2}


def signed(value, bits):
    return (value ^ (1 << (bits - 1))) - (1 << (bits - 1))


def branch_target(raw, load, origin, mode, cpu=0):
    """Decode only direct forms supported by this planner, not guest execution."""
    width = WIDTH[mode]
    offset = origin - load
    if origin % width or not 0 <= offset <= len(raw) - width:
        return None
    instruction = int.from_bytes(raw[offset:offset + width], 'little')
    if mode == 'thumb':
        if instruction & 0xf800 == 0xe000:
            return origin + 4 + 2 * signed(instruction & 0x7ff, 11), 'thumb'
        if instruction & 0xf000 == 0xd000 and (instruction >> 8) & 15 < 14:
            return origin + 4 + 2 * signed(instruction & 255, 8), 'thumb'
    else:
        if cpu == 1 and instruction >> 28 == 15:
            return None  # ARM7 is ARMv4T, without ARMv5 BLX immediate.
        if instruction & 0xfe000000 == 0xfa000000:  # ARMv5T BLX immediate.
            displacement = ((instruction & 0xffffff) << 2) | ((instruction >> 23) & 2)
            return origin + 8 + signed(displacement, 26), 'thumb'
        if instruction >> 28 != 15 and instruction & 0x0e000000 == 0x0a000000:
            return origin + 8 + 4 * signed(instruction & 0xffffff, 24), 'arm'
    return None


def can_fallthrough(raw, load, address, mode, cpu=0):
    """Conservatively admit sequential control flow, not merely a tail slot.

    The emitter may append an unreachable _f slot after a terminator. Unknown
    unconditional encodings and exception instructions are deferred. Calls may
    return; ordinary conditional ARM instructions may fail their condition.
    """
    width = WIDTH[mode]
    offset = address - load
    if address % width or not 0 <= offset <= len(raw) - width:
        return False
    instruction = int.from_bytes(raw[offset:offset + width], 'little')
    if mode == 'arm':
        condition = instruction >> 28
        if condition < 14:
            return True  # The condition-failed path is sequential.
        if condition == 15:
            return cpu == 0 and instruction & 0xfe000000 == 0xfa000000  # ARM9 BLX call.
        opcode = instruction & 0x0fffffff
        if cpu == 1 and opcode & 0x0fff0ff0 == 0x016f0f10:
            return False  # CLZ is ARMv5, unavailable on ARM7/ARMv4T.
        if opcode & 0x0ffffff0 == 0x012fff10:  # BX, including return via LR.
            return False
        if opcode & 0x0ffffff0 == 0x012fff30:  # BLX register call.
            return cpu == 0
        group = (instruction >> 25) & 7
        if group == 5:
            return bool(instruction & (1 << 24))  # BL may return; B cannot.
        if group == 4:
            return bool(instruction & 0xffff) and not (instruction & (1 << 20) and instruction & (1 << 15))
        if instruction & 0x0c000000 == 0x04000000:
            return not (instruction & (1 << 20) and (instruction >> 12) & 15 == 15)
        if instruction & 0x0c000000 == 0:
            if opcode & 0x0ff000f0 == 0x01200070:  # BKPT.
                return False
            if not instruction & (1 << 25) and instruction & 0x90 == 0x90:
                return False  # Multiply/extra transfer/misc: not decoded here.
            operation = (instruction >> 21) & 15
            comparison = 8 <= operation <= 11 and bool(instruction & (1 << 20))
            return (instruction >> 12) & 15 != 15 or comparison
        return False
    if instruction & 0xf800 == 0xe000:
        return False  # Unconditional Thumb B.
    if instruction & 0xf000 == 0xd000:
        return (instruction >> 8) & 15 < 14  # Conditional B, excluding UDF/SWI.
    if instruction & 0xfc00 == 0x4400:
        operation = (instruction >> 8) & 3
        if operation == 3:
            return cpu == 0 and bool(instruction & 0x80)  # ARM9 BLX register call, not BX.
        destination = (instruction & 7) | ((instruction >> 4) & 8)
        return operation == 1 or destination != 15  # CMP does not write PC.
    if instruction & 0xf000 == 0xb000:
        if instruction & 0xff00 == 0xbd00:
            return False  # POP including PC.
        return (instruction & 0xff00 == 0xb000 or
                instruction & 0xfe00 in (0xb400, 0xbc00) and bool(instruction & 0x1ff))
    if instruction & 0xf000 == 0xc000 and not instruction & 255:
        return False  # Empty register lists have special/unpredictable behavior.
    if instruction & 0xf800 == 0xf000:
        if offset + 4 > len(raw):
            return False
        low = int.from_bytes(raw[offset+2:offset+4], 'little')
        return low & 0xf800 in ((0xf800, 0xe800) if cpu == 0 else (0xf800,))
    if instruction & 0xf800 in (0xf800, 0xe800):
        if cpu == 1 and instruction & 0xf800 == 0xe800:
            return False
        if offset < 2:
            return False
        high = int.from_bytes(raw[offset-2:offset], 'little')
        return high & 0xf800 == 0xf000
    return instruction < 0xe000


def resident_sources(meta):
    return ['authored_cpu0'] + [bank['id'] for bank in meta.get('extra_banks', [])
                               if bank['cpu'] == 0 and bank.get('source_kind') == 'resident_initial_image']


def terminal_kind(raw, load, address, mode, cpu=0):
    """Recognize a block endpoint without inventing its sequential successor."""
    width = WIDTH[mode]
    offset = address - load
    if address % width or not 0 <= offset <= len(raw) - width:
        return None
    instruction = int.from_bytes(raw[offset:offset+width], 'little')
    if mode == 'thumb':
        if instruction & 0xf800 == 0xe000:
            return 'direct_branch'
        if instruction & 0xff00 == 0xbd00:
            return 'return'
        if instruction & 0xff87 == 0x4700:
            return 'return' if (instruction >> 3) & 15 == 14 else 'indirect_branch'
        if instruction & 0xfc00 == 0x4400:
            operation = (instruction >> 8) & 3
            destination = (instruction & 7) | ((instruction >> 4) & 8)
            if operation in (0, 2) and destination == 15:
                return 'return' if operation == 2 and (instruction >> 3) & 15 == 14 else 'indirect_branch'
        return None
    if instruction >> 28 != 14:
        return None  # Conditional PC changes still have a condition-failed path.
    opcode = instruction & 0x0fffffff
    if (instruction >> 25) & 7 == 5 and not instruction & (1 << 24):
        return 'direct_branch'
    if opcode & 0x0ffffff0 == 0x012fff10:
        return 'return' if instruction & 15 == 14 else 'indirect_branch'
    if (instruction >> 25) & 7 == 4 and instruction & (1 << 20) and instruction & (1 << 15):
        return 'return' if (instruction >> 16) & 15 == 13 else 'indirect_branch'
    if instruction & 0x0c000000 == 0x04000000 and instruction & (1 << 20) and (instruction >> 12) & 15 == 15:
        if instruction & (1 << 22):
            return None  # Byte loads cannot supply a supported PC endpoint.
        indexed = bool(instruction & (1 << 24))
        writeback = bool(instruction & (1 << 21))
        base = (instruction >> 16) & 15
        if (not indexed and writeback) or (base == 15 and (not indexed or writeback)):
            return None  # Defer unprivileged forms and PC-base writeback.
        if instruction & (1 << 25) and (instruction & (1 << 4) or instruction & 15 == 15):
            return None
        return 'indirect_branch'
    if instruction & 0x0c000000 == 0 and (instruction >> 12) & 15 == 15:
        operation = (instruction >> 21) & 15
        ordinary = bool(instruction & (1 << 25)) or instruction & 0x90 != 0x90
        if ordinary and operation not in (8, 9, 10, 11):
            return 'return' if instruction & 0x0fffffff == 0x01a0f00e else 'indirect_branch'
    return None


def collect_links(sources, known, raw, load, cpu=0):
    """Validate emitted link targets against the exact resident image and modes."""
    roots, counts = {}, Counter()
    end = load + len(raw)
    for source in sources:
        for encoded_origin, kind, encoded_target in LINK.findall(source):
            origin, target = int(encoded_origin, 16), int(encoded_target, 16)
            mode = 'thumb' if target & 1 else 'arm'
            address, width = target & ~1, WIDTH[mode]
            if not load <= address <= end - width or address % width:
                counts['outside_image_or_unaligned'] += 1
                continue
            if (address, mode) in known:
                counts['already_registered'] += 1
                continue
            if kind == 'f':
                valid = (origin == address and (address - width, mode) in known and
                         can_fallthrough(raw, load, address - width, mode, cpu))
            else:
                valid = any((origin, source_mode) in known and
                            branch_target(raw, load, origin, source_mode, cpu) == (address, mode)
                            for source_mode in WIDTH)
            if not valid:
                counts['unverified_' + kind] += 1
                continue
            counts['verified_' + kind + '_' + mode] += 1
            key = address, mode
            row = roots.setdefault(key, {'references': 0, 'kinds': set()})
            row['references'] += 1
            row['kinds'].add(kind)
    return roots, dict(counts)


def plan_gaps(known, roots, load, raw, maximum, gap_limit=4, *, terminals=False, cpu=0):
    """Choose complete runs ending at known code or an explicitly decoded terminal.

    Exact direct edges discovered in a proposed block may seed another bounded
    block. Nothing after an unconditional endpoint is traversed as fallthrough.
    """
    if not 1 <= maximum <= region.MAX_NEW or not 1 <= gap_limit <= 64:
        raise ValueError('entry budget must be 1..65536 and gap limit 1..64')
    budget = min(maximum, region.ext.MAX_BANK_ENTRIES - len(known))
    if budget < 1:
        raise ValueError('no resident dispatch capacity remains')
    end = load + len(raw)
    candidates, deferred = [], Counter()
    evidence_roots = dict(roots)
    pending = list(sorted(roots))
    discovered = set()
    for address, mode in pending:
        evidence = evidence_roots[address, mode]
        width = WIDTH[mode]
        if address % width or not load <= address <= end - width or (address, mode) in known:
            raise ValueError('validated missing aligned link target required')
        run, cursor = [], address
        terminated = False
        endpoint = 'registered_entry'
        while cursor <= end - width and (cursor, mode) not in known and len(run) < gap_limit:
            if not can_fallthrough(raw, load, cursor, mode, cpu):
                kind = terminal_kind(raw, load, cursor, mode, cpu) if terminals else None
                if kind:
                    run.append((cursor, mode))
                    endpoint = kind
                    break
                terminated = True
                break
            run.append((cursor, mode))
            cursor += width
        if terminated:
            deferred['nonsequential_or_undecoded_instruction'] += 1
            continue
        if not run or (endpoint == 'registered_entry' and (cursor > end - width or (cursor, mode) not in known)):
            deferred['not_closed_within_gap_limit'] += 1
            continue
        candidates.append((len(run), -evidence['references'], mode, address, run, endpoint))
        if terminals:
            for instruction_address, instruction_mode in run:
                target = branch_target(raw, load, instruction_address, instruction_mode, cpu)
                if target is None or target in known or target in evidence_roots:
                    continue
                target_address, target_mode = target
                if target_address % WIDTH[target_mode] or not load <= target_address <= end - WIDTH[target_mode]:
                    deferred['direct_target_outside_image'] += 1
                    continue
                if len(evidence_roots) >= region.MAX_NEW:
                    deferred['direct_target_discovery_limit'] += 1
                    continue
                evidence_roots[target] = {'references': 1, 'kinds': {'decoded_direct_edge'}}
                pending.append(target)
                discovered.add(target)
    selected = set()
    selected_runs = []
    for _, _, mode, address, run, endpoint in sorted(candidates):
        addition = set(run) - selected
        if len(selected) + len(addition) > budget:
            deferred['entry_budget'] += 1
            continue
        selected.update(run)
        selected_runs.append({'root': address, 'mode': mode, 'entries': [a for a, _ in run], 'endpoint': endpoint})
    return selected, {'budget': budget, 'gap_limit': gap_limit,
                      'verified_link_targets': len(roots), 'closable_link_targets': len(candidates),
                      'selected_link_targets': sum(key in selected for key in roots),
                      'planned_dispatch_keys': len(selected), 'deferred': dict(deferred),
                      'terminal_blocks_enabled': terminals, 'discovered_direct_targets': len(discovered),
                      'selected_endpoints': dict(Counter(row['endpoint'] for row in selected_runs)),
                      'runs': selected_runs}


# Evidence format from pinned ndsrecomp's ordinary (non-flat) emitted bodies.
# A suffix entry, registered keys, or neighboring ROM halfwords alone is NOT
# evidence of the predecessor LR value. Keep this inventory out of collect_links.
PAIR_FUNCTION = re.compile(
    r'^/\* 0x([0-9A-Fa-f]{8})  mode=thumb  end=0x([0-9A-Fa-f]{8})[^\n]*\*/\n'
    r'(?:NDS_HLE_BODY_STORAGE )?void ([A-Za-z_][A-Za-z_0-9]*)\(void\) \{\n(.*?)^\}', re.M | re.S)
PAIR_LABEL = re.compile(r'^L_([0-9A-Fa-f]{8}):\n[ \t]*/\* ([0-9A-Fa-f]{8})  '
                        r'([0-9A-Fa-f]{8}) T (bl\.hi|bl\.lo) 0x([0-9A-Fa-f]{8}) \*/\n', re.M)
ALL_LABEL = re.compile(r'^L_([0-9A-Fa-f]{8}):', re.M)


def _code_mask(text):
    # Preserve offsets while distinguishing real C labels from quoted/commented
    # examples. The generated profile uses ordinary C strings, not raw strings.
    token = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', re.S)
    comments = set()
    def blank(item):
        if item[0].startswith('/*'):
            comments.add(item.start())
        return re.sub(r'[^\n]', ' ', item[0])
    return token.sub(blank, text), comments


def _compact(text):
    return re.sub(r'\s+', '', text)


def _pair_prelude(pc, cost):
    """Recognize the pinned prologue without introducing any guest LR writes."""
    h = f'{pc:08X}'
    return (f'g_cpu.R[15]=0x{h}u;if(runtime_should_yield())return;'
            '++g_insn_count[g_nds_active];if(g_insn_hook_armed)runtime_insn_slow();'
            f'uint32_t _cyc_{h}=1u;uint32_t _code_{h}=nds_code_numc(0x{h}u,NDS_ARM9_CODE_K(0x{h}u,1));'
            f'uint32_t _data_{h}=0u;uint32_t _int_{h}=0u;_cyc_{h}={cost}u;_int_{h}=0u;')


def _pair_prefix_body(pc, partial):
    h = f'{pc:08X}'
    return (_pair_prelude(pc, 1) + f'g_cpu.R[14]=0x{partial:08X}u;g_cpu.R[15]=0x{pc+2:08X}u;'
            f'runtime_tick(g_nds_active==NDS_ARM9?arm9_cycle_combine(_code_{h},_data_{h},_int_{h},0u)'
            f':arm7_cycle_combine(_cyc_{h},_data_{h},0u,(_int_{h}!=0u)));if(runtime_unwinding())return;')


def _pair_suffix_path(pc, low, blx):
    """Require the exact straight path through LR use and actual call dispatch."""
    h, target = f'{pc:08X}', f'_blt_{pc:08X}'
    mask, dispatch = (3, 'runtime_dispatch_with_exchange') if blx else (1, 'runtime_dispatch')
    refill = target if blx else f'({target}|1u)'
    path = (_pair_prelude(pc, 3) + f'uint32_t {target}=(g_cpu.R[14]+0x{low:08X}u)&~{mask}u;'
            f'g_cpu.R[14]=0x{(pc+2)|1:08X}u;g_cpu.R[15]={target};runtime_call_push_return(0x{pc+2:08X}u);')
    if blx:
        path += 'g_cpu.cpsr&=~CPSR_T_BIT;'
    path += (f'runtime_tick(g_nds_active==NDS_ARM9?arm9_refill_cycles({refill}):arm7_refill_cycles({refill}));'
             f'if(runtime_unwinding())return;_cyc_{h}=0u;_code_{h}=0u;_data_{h}=0u;_int_{h}=0u;')
    trace = f'runtime_live_transfer(0x{pc:08X}u,{target},NDS_LIVE_TRANSFER_' + ('BLX_REG' if blx else 'BL') + ');'
    return path, trace, f'{dispatch}({target});'


def collect_paired_calls(sources, known, raw, load, baseline_roots=()):
    """Separate candidate inventory; never changes current roots or planner counts.

    sources maps bank IDs to generated C (or yields named texts), bound by existing_keys in
    inspect_paired_calls. Evidence is an ordered same-function emitted prefix
    and suffix path, not merely registration or adjacent matching bytes. Only
    pinned non-flat code generation is recognized; unknown shapes defer.
    """
    if type(load) is not int or load < 0 or load+len(raw) > 0x100000000:
        raise ValueError('bounded immutable resident image required')
    image = dict(cpu=0, source_kind='resident_initial_image', runtime_start=load,
                 size=len(raw), source_sha256=hashlib.sha256(raw).hexdigest())
    roots, counts = {}, Counter()
    named_sources = sorted(sources.items()) if hasattr(sources, 'items') else sources
    for bank, text in named_sources:
        text = text.replace('\r\n', '\n')
        source_hash = hashlib.sha256(text.encode('utf-8')).hexdigest()
        code, comments = _code_mask(text)
        for function in PAIR_FUNCTION.finditer(text):
            if function.start() not in comments or code[function.start(3):function.end(3)] != function[3]:
                continue
            entry, end = int(function[1],16), int(function[2],16)
            body = function[4]
            if entry % 2 or not load <= entry < end <= load+len(raw):
                counts['bad_function_extent'] += 1
                continue
            body_code = code[function.start(4):function.end(4)]
            labels = [m for m in ALL_LABEL.finditer(body) if body_code[m.start():m.end()] == m[0]]
            decoded = {m.start():m for m in PAIR_LABEL.finditer(body)}
            for index, first in enumerate(labels):
                hi = decoded.get(first.start())
                if hi is None or hi[4] != 'bl.hi':
                    continue
                counts['prefix_sites'] += 1
                origin = int(first[1],16)
                if index+1 >= len(labels):
                    counts['missing_ordered_suffix'] += 1
                    continue
                following = labels[index+1]
                lo = decoded.get(following.start())
                if (lo is None or lo[4] != 'bl.lo' or int(following[1],16) != origin+2
                        or any(int(m[k],16) != int(m[1],16) for m in (hi,lo) for k in (2,3))
                        or origin % 2 or not entry <= origin < origin+4 <= end
                        or (origin,'thumb') not in known or (origin+2,'thumb') not in known):
                    counts['bad_order_or_registration'] += 1
                    continue
                offset = origin-load
                high = int.from_bytes(raw[offset:offset+2],'little')
                low = int.from_bytes(raw[offset+2:offset+4],'little')
                if high & 0xf800 != 0xf000 or low & 0xf800 not in (0xf800,0xe800):
                    counts['bad_pair_bytes'] += 1
                    continue
                partial = (origin+4+(signed(high & 0x7ff,11)<<12)) & 0xffffffff
                displacement, blx = (low & 0x7ff)<<1, low & 0xf800 == 0xe800
                prefix = _compact(body[hi.end():following.start()])
                finish = labels[index+2].start() if index+2 < len(labels) else len(body)
                suffix = _compact(body[lo.end():finish])
                path, trace, dispatch = map(_compact,_pair_suffix_path(origin+2,displacement,blx))
                if (int(hi[5],16) != partial or int(lo[5],16) != 0
                        or prefix != _compact(_pair_prefix_body(origin,partial))
                        or not (suffix.startswith(path+dispatch) or suffix.startswith(path+trace+dispatch))):
                    counts['unproven_predecessor_path'] += 1
                    continue
                target = ((partial+displacement) & 0xffffffff) & (~3 if blx else ~1)
                mode = 'arm' if blx else 'thumb'
                if target % WIDTH[mode] or not load <= target <= load+len(raw)-WIDTH[mode]:
                    counts['target_outside_resident_image'] += 1
                    continue
                counts['proven_pair_references'] += 1
                key = target, mode
                roots.setdefault(key,[]).append(dict(bank=bank, function=function[3], prefix=origin,
                    suffix=origin+2, function_start=entry, function_end=end,
                    prefix_halfword=high, suffix_halfword=low, call='BLX' if blx else 'BL', generated_source_lf_sha256=source_hash,
                    evidence='ordered_same_function_emitted_lr_path'))
    paired, baseline = set(roots), set(baseline_roots)
    missing = paired-set(known)
    return dict(schema='ivalice-resident-paired-call-inventory-v1', image=image,
                current_missing_unique_targets=len(baseline), paired_unique_targets=len(paired),
                paired_already_registered=len(paired & set(known)), paired_missing_unique_targets=len(missing),
                overlap_with_current_missing_targets=len(missing & baseline),
                newly_missing_unique_targets=len(missing-baseline),
                newly_missing_targets=[dict(address=a,mode=m) for a,m in sorted(missing-baseline)],
                overlapping_missing_targets=[dict(address=a,mode=m) for a,m in sorted(missing & baseline)],
                counts=dict(counts),
                roots=[dict(address=a,mode=m,registered=(a,m) in known,
                            overlaps_current_missing=(a,m) in baseline,references=roots[a,m])
                       for a,m in sorted(roots)])


def inspect_paired_calls(package, meta):
    """Read-only separate inventory; existing inspect/collect/prepare stay unchanged."""
    known, raw, baseline, _ = inspect(package,meta)
    sources = ((name,(package/(name+'.c')).read_text()) for name in resident_sources(meta))
    return collect_paired_calls(sources,known,raw,meta['images'][0]['load'],baseline)


def copy_parent_files(package, out, names, meta):
    """Reuse only immutable extra-bank files; mutable preparation inputs are copied."""
    immutable = {bank['id'] + suffix for bank in meta.get('extra_banks', []) for suffix in region.BANK_FILES}
    hashes, report = {}, Counter(linked_files=0, copied_files=0, linked_bytes=0, copied_bytes=0)
    for name in names:
        source, target = package / name, out / name
        data = source.read_bytes()
        hashes[name] = hashlib.sha256(data).hexdigest()
        linked = False
        if name in immutable:
            try:
                os.link(source, target)
                linked = True
            except OSError:
                if target.exists():
                    raise ValueError('fresh immutable destination required')
        if not linked:
            with target.open('xb') as destination:
                destination.write(data)
        report['linked_files' if linked else 'copied_files'] += 1
        report['linked_bytes' if linked else 'copied_bytes'] += len(data)
    return hashes, dict(report)


def key_digest(keys):
    return hashlib.sha256('\n'.join(f'{address:08x}:{mode}' for address, mode in sorted(keys)).encode('ascii')).hexdigest()


def inspect(package, meta):
    known, raw = region.existing_keys(package, meta['images'], meta.get('extra_banks', []), 0)
    region.existing_keys(package, meta['images'], meta.get('extra_banks', []), 1)
    roots, references = collect_links([(package / (name + '.c')).read_text() for name in resident_sources(meta)],
                                     known, raw, meta['images'][0]['load'])
    return known, raw, roots, references


def prepare(args):
    root = checked(getattr(args, 'private_root', None) or region.DEFAULT_ROOT)
    package, out = [checked(path, root) for path in (args.package, args.out)]
    if package.parent != root or out.parent != root or out.exists():
        raise ValueError('direct private parent and fresh sibling output required')
    if not 1 <= args.chunk_entries <= region.MAX_CHUNK:
        raise ValueError('chunk size must be 1..8192')
    manifest = checked(package / 'preparation.json', root)
    parent_bytes = manifest.read_bytes()
    meta = json.loads(parent_bytes)
    names = region.parent_files(meta)
    for name in names:
        if not checked(package / name, root).is_file():
            raise ValueError('prepared parent input missing: ' + name)
    main = (package / 'private_main.c').read_text()
    if not all(hook in main for hook in ('#include "extra_banks.inc"', 'private_bind_banks(&p);', 'private_release_banks();')):
        raise ValueError('immutable bank registration hooks required')
    before, raw, roots, references = inspect(package, meta)
    planned, plan = plan_gaps(before, roots, meta['images'][0]['load'], raw,
                              args.max_new_entries, args.max_gap_entries,
                              terminals=getattr(args, 'terminal_blocks', False))
    if not planned:
        raise ValueError('no complete linked resident gaps fit the current limits')
    extra = list(meta.get('extra_banks', []))
    batches = {mode: sorted(address for address, selected_mode in planned if selected_mode == mode) for mode in WIDTH}
    chunks = sum((len(entries) + args.chunk_entries - 1) // args.chunk_entries for entries in batches.values())
    if 2 + len(extra) + chunks > region.MAX_BANKS:
        raise ValueError('insufficient package bank slots for planned mode-separated chunks')
    summary = {'resident_keys_before': len(before), 'planned_dispatch_keys': len(planned),
               'verified_link_targets_before': len(roots), 'selected_link_targets': plan['selected_link_targets'],
               'planned_by_mode': dict(sorted(Counter(mode for _, mode in planned).items())), 'planned_banks': chunks}
    if getattr(args, 'plan_only', False):
        print(json.dumps(dict(status='STATIC_PLAN_ONLY_NOT_GENERATED', **summary)))
        return summary
    translator = region.pinned_translator(args.source)
    out.mkdir()
    parent_hashes, storage = copy_parent_files(package, out, names, meta)
    (out / 'static-link-plan.json').write_text(json.dumps(dict(
        schema='ivalice-static-resident-link-plan-v2', references=references, plan=plan,
        roots=[dict(address=a, mode=m, references=row['references'], kinds=sorted(row['kinds']))
               for (a, m), row in sorted(roots.items())]), indent=2))
    generated = {}
    for mode, entries in batches.items():
        if entries:
            generated[mode] = region.generate(out, translator, extra, raw, meta['images'][0]['load'],
                                              entries, args.chunk_entries, mode, require_frontier=False,
                                              log_name='link-translation-' + mode)
    region.bind_banks(out, extra)
    meta['extra_banks'] = extra
    after, after_raw, remaining, after_references = inspect(out, meta)
    added = after - before
    if not before <= after or not added or not added <= planned or raw != after_raw:
        raise ValueError('generated dispatch delta or resident image differs from the static plan')
    if len(added) != sum(row['added_instructions'] for row in generated.values()):
        raise ValueError('generated entry accounting differs from actual dispatch maps')
    for name, digest in parent_hashes.items():
        if hashlib.sha256((package / name).read_bytes()).hexdigest() != digest or hashlib.sha256((out / name).read_bytes()).hexdigest() != digest:
            raise ValueError('parent input changed or copied bank differs: ' + name)
    report = dict(schema='ivalice-static-resident-link-batch-v2', parent=str(package),
                  parent_preparation_sha256=hashlib.sha256(parent_bytes).hexdigest(),
                  resident_keys_before=len(before), resident_keys_after=len(after),
                  dispatch_digest_before=key_digest(before), dispatch_digest_after=key_digest(after),
                  added_dispatch_keys=len(added), added_by_mode=dict(sorted(Counter(mode for _, mode in added).items())),
                  verified_link_targets_before=len(roots), verified_link_targets_after=len(remaining),
                  input_link_targets_registered=sum(key in after for key in roots),
                  new_verified_link_targets=len(set(remaining) - set(roots)),
                  complete_selected_gaps=sum(all((a, row['mode']) in after for a in row['entries']) for row in plan['runs']),
                  total_banks_before=2 + len(json.loads(parent_bytes).get('extra_banks', [])),
                  total_banks_after=2 + len(extra), preserved_parent_files=len(names),
                  parent_storage=storage,
                  references_before=references, references_after=after_references, plan=plan, generation=generated,
                  limits=dict(new_entries=args.max_new_entries, gap_entries=args.max_gap_entries,
                              chunk_entries=args.chunk_entries, resident_entries_per_cpu=region.ext.MAX_BANK_ENTRIES,
                              banks=region.MAX_BANKS, translator_calls_per_mode=region.MAX_CALLS,
                              split_depth=region.MAX_SPLIT_DEPTH, filter_retries=region.MAX_FILTER_RETRIES), execution='NOT_RUN')
    meta.update(status='STATIC_RESIDENT_LINK_GAPS_GENERATED_NOT_RUN',
                current_preparation_operation='resident_link_batch', resident_link_batch=report)
    if manifest.read_bytes() != parent_bytes:
        raise ValueError('parent preparation changed during the batch')
    (out / 'preparation.json').write_text(json.dumps(meta, indent=2))
    print(json.dumps({key: report[key] for key in ('resident_keys_before', 'resident_keys_after', 'added_dispatch_keys',
          'added_by_mode', 'verified_link_targets_before', 'verified_link_targets_after',
          'input_link_targets_registered', 'total_banks_after', 'execution')}))
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('package', 'out', 'source'):
        parser.add_argument('--' + name, required=True, type=Path)
    parser.add_argument('--private-root', type=Path)
    parser.add_argument('--max-new-entries', type=int, default=5000)
    parser.add_argument('--max-gap-entries', type=int, default=4)
    parser.add_argument('--chunk-entries', type=int, default=region.MAX_CHUNK)
    parser.add_argument('--plan-only', action='store_true', help='read-only inventory; create no files and invoke no translator')
    parser.add_argument('--terminal-blocks', action='store_true',
                        help='include decoded terminal instructions as block endpoints and follow bounded exact direct edges')
    args = parser.parse_args()
    if args.plan_only:
        prepare(args)
    else:
        with activity(args.private_root or region.DEFAULT_ROOT, 'prepare'):
            prepare(args)


if __name__ == '__main__':
    main()
