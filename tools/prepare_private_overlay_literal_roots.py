"""Prepare native overlay entries from in-image ARM code-pointer literals.

Family evidence (2026-11-23): 18 of 21 retained ARM9 overlay stops that were
later recovered one build at a time were callback entries whose address is a
literal word loaded by an ``LDR Rd,[PC,#imm]`` inside the same overlay image.
This pass seeds every such target that also begins with an ARM push-with-LR
prologue, then reuses the pinned translator's bounded control-flow closure.

A literal reference plus a prologue is the root rule; neither alone is
admitted. Overlay identities stay separate. Nothing is preloaded into guest
memory, no guest code runs during preparation, and every generated row keeps
ordinary live instruction/dependency validation at actual entry.

``--rule table`` (2026-12-21) seeds the functions whose address stands in the
image's own data instead: a stored word holding the address of a push-with-LR
prologue (tools/audit_stored_address_roots.py, which also reports what is left).
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import struct
import tempfile

import prepare_private_overlay_roots as rooted
from audit_stored_address_roots import is_push_lr, stored_roots
from prepare_private_overlay_frontier import compile_inline_closure, exact_overlay_keys
from private_preparation_limits import require_bank_capacity
from retain_private_dev_boot import activity, checked

MAX_SEEDS_PER_OVERLAY = 256


def is_ldr_literal(word):
    """ARM LDR (literal): cond 0101 U001 1111 Rd imm12, excluding the unconditional space."""
    return (word & 0x0F7F0000) == 0x051F0000 and (word >> 28) != 0xF


def literal_roots(raw, load):
    """Return sorted ARM roots: in-image literal targets that start with a push-with-LR prologue.

    Pure function over image bytes; also exercised by authored tests.
    """
    count = len(raw) // 4
    words = struct.unpack_from('<%dI' % count, raw)
    end = load + 4 * count
    found = {}
    for index, word in enumerate(words):
        if not is_ldr_literal(word):
            continue
        offset = word & 0xFFF
        literal = load + 4 * index + 8 + (offset if word & (1 << 23) else -offset)
        if literal & 3 or not load <= literal < end:
            continue
        target = words[(literal - load) // 4]
        if target & 3 or not load <= target < end or target == literal:
            continue
        if is_push_lr(words[(target - load) // 4]):
            found.setdefault(target, []).append(dict(ldr=load + 4 * index, literal=literal))
    return found


def table_roots(raw, load):
    """Return ARM roots named by a stored word of the same image (no LDR of that word is needed)."""
    return {address: [dict(stored=place) for place in places]
            for (address, mode), places in stored_roots(raw, load).items() if mode == 'arm'}


# rule: (root finder, evidence kind, name used in files and records, description)
RULES = {
    'literal': (literal_roots, 'literal_callback_cfg_entry', 'literal',
                'in-image LDR literal target + ARM push-with-LR prologue'),
    'table': (table_roots, 'stored_address_cfg_entry', 'table',
              'stored in-image address of an ARM push-with-LR prologue'),
}


def plan(package, meta, rule='literal'):
    with rooted.source.OWNED_ROM.open('rb') as stream:
        header = (package / 'boot_header.bin').read_bytes()
        inventory = rooted.source.read_overlay_initializer_roots(stream, header, rooted.source.ROM_SHA256)
        total, hdr, table, fat = rooted.source._read_overlay_tables(stream, header, rooted.source.ROM_SHA256)
        groups, skipped = [], []
        for row in inventory['overlays']:
            if 'overlay_sha256' not in row:
                skipped.append(dict(overlay_table_index=row['overlay_table_index'], reason='unsupported payload'))
                continue
            actual, raw, _, _, _ = rooted.source._read_overlay_payload(stream, total, hdr, table, fat, row['overlay_table_index'])
            if rooted.identity(actual) != rooted.identity(row):
                raise ValueError('overlay identity changed while planning')
            known = exact_overlay_keys(package, meta, actual, raw)
            roots = RULES[rule][0](raw, actual['runtime_start'])
            seeds = sorted(address for address in roots if (address, 'arm') not in known)
            if not seeds:
                continue
            if len(seeds) > MAX_SEEDS_PER_OVERLAY:
                skipped.append(dict(overlay_table_index=row['overlay_table_index'], reason='seed budget', seeds=len(seeds)))
                continue
            groups.append(dict(row=actual, raw=raw, known=known, seeds=seeds,
                               references={hex(a): roots[a] for a in seeds}, literal_roots=len(roots)))
        if rooted.source._source_sha256(stream) != rooted.source.ROM_SHA256:
            raise ValueError('ROM changed during literal root planning')
    return groups, skipped


def prepare(args):
    root = checked(args.private_root or rooted.region.DEFAULT_ROOT)
    package, out = checked(args.package, root), checked(args.out, root)
    if package.parent != root or out.parent != root or out.exists():
        raise ValueError('unchanged private parent and fresh sibling output required')
    if not 1 <= args.max_new_entries <= 65536:
        raise ValueError('literal root entry budget must be 1..65536')
    before = (package / 'preparation.json').read_bytes()
    meta = json.loads(before)
    rule = getattr(args, 'rule', 'literal')
    _, evidence_kind, label, description = RULES[rule]
    groups, skipped = plan(package, meta, rule)
    if args.overlay_ids is not None:
        wanted = set(args.overlay_ids)
        groups = [g for g in groups if g['row']['overlay_id'] in wanted]
    extra = list(meta.get('extra_banks', []))
    summary = dict(overlay_identities=len(groups), seeds=sum(len(g['seeds']) for g in groups),
                   skipped=skipped, total_banks_before=2 + len(extra),
                   per_overlay=[dict(overlay_id=g['row']['overlay_id'], index=g['row']['overlay_table_index'],
                                     start=hex(g['row']['runtime_start']), size=g['row']['size'],
                                     literal_roots=g['literal_roots'], new_seeds=len(g['seeds']),
                                     prior_keys=len(g['known'])) for g in groups])
    if args.plan_only:
        print(json.dumps(dict(status=label.upper() + '_ROOT_PLAN_ONLY', **summary), indent=1))
        return summary
    require_bank_capacity(extra, len(groups))
    translator = rooted.region.pinned_translator(args.source)
    out.mkdir()
    hashes, storage = rooted.resident.copy_parent_files(package, out, rooted.region.parent_files(meta), meta)
    evidence = out / (label + '-overlay-roots.json')
    generated, failures, total = [], [], 0
    budget = dict(remaining=16 * max(1, len(groups)))
    for group in groups:
        row, raw = group['row'], group['raw']
        name = 'copy_cpu0_%d' % len(extra)
        seeds = {(address, 'arm') for address in group['seeds']}
        with tempfile.TemporaryDirectory(prefix='literal-work-', dir=out) as temporary:
            work = checked(temporary, out)
            try:
                closure = compile_inline_closure(
                    translator, row, raw, seeds, group['known'], name, work, out, required=set(),
                    max_new_entries=args.max_new_entries - total,
                    log_prefix='%s-overlay-%d-translation' % (label, row['overlay_table_index']), call_budget=budget)
            except (ValueError, OSError) as error:
                failures.append(dict(overlay_id=row['overlay_id'], index=row['overlay_table_index'], error=str(error)))
                for suffix in ('.bin', '.toml', '.c', '_dispatch.c', '.h'):
                    stray = out / (name + suffix)
                    if stray.exists():
                        stray.unlink()
                continue
        novel = closure['novel']
        total += len(novel)
        (out / (name + '_identity.c')).write_text(
            '#include "runtime_arm.h"\nunsigned %s_static(void){return NDS_STATIC_CPU;}\n' % name)
        if not all((out / (name + suffix)).is_file() for suffix in rooted.region.BANK_FILES):
            raise ValueError('missing literal-rooted overlay output')
        bank = {field: row[field] for field in rooted.IDENTITY}
        bank.update(id=name, cpu=0, source_kind='owned_rom_overlay', source_start=row['source_rom_offset'],
                    entry_count=len(novel), root_evidence_kind=evidence_kind, evidence=str(evidence))
        extra.append(bank)
        generated.append(dict(id=name, overlay_id=row['overlay_id'], index=row['overlay_table_index'],
                              seeds=len(group['seeds']), entries=len(novel),
                              by_mode=dict(Counter(m for _, m in novel)), passes=closure['passes'],
                              filtering=closure['filtering'], references=group['references']))
    if not generated:
        raise ValueError('no literal-rooted overlay bank was generated')
    rooted.region.bind_banks(out, extra)
    for filename, digest in hashes.items():
        if any(rooted.source.sha256((folder / filename).read_bytes()) != digest for folder in (package, out)):
            raise ValueError('immutable parent input changed during literal preparation')
    if (package / 'preparation.json').read_bytes() != before:
        raise ValueError('parent preparation changed')
    result = dict(schema='ivalice-%s-overlay-roots-v1' % label, parent=str(package),
                  parent_preparation_sha256=rooted.source.sha256(before), root_rule=description,
                  added_dispatch_entries=total, generated_banks=len(generated), total_banks_after=2 + len(extra),
                  generated=generated, failures=failures, skipped=skipped, parent_storage=storage,
                  compiler_input_preloaded=False, original_loader_required=True, live_validation_required=True,
                  execution='NOT_RUN')
    evidence.write_text(json.dumps(result, indent=2))
    meta.update(extra_banks=extra, status=label.upper() + '_OVERLAY_ROOTS_GENERATED_NOT_RUN',
                current_preparation_operation=label + '_overlay_roots')
    meta[label + '_overlay_roots'] = result
    (out / 'preparation.json').write_text(json.dumps(meta, indent=2))
    print(json.dumps({k: result[k] for k in ('added_dispatch_entries', 'generated_banks', 'total_banks_after', 'execution')}
                     | dict(failures=len(failures))))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('package', 'out'):
        parser.add_argument('--' + name, required=True, type=Path)
    parser.add_argument('--source', type=Path, help='pinned translator checkout (required unless --plan-only)')
    parser.add_argument('--private-root', type=Path)
    parser.add_argument('--max-new-entries', type=int, default=65536)
    parser.add_argument('--overlay-ids', type=int, nargs='+', help='restrict to these ROM overlay IDs')
    parser.add_argument('--rule', choices=sorted(RULES), default='literal',
                        help='literal: address loaded by an in-image LDR; table: address stored in the image data')
    parser.add_argument('--plan-only', action='store_true')
    args = parser.parse_args()
    if not args.plan_only and args.source is None:
        parser.error('--source is required unless --plan-only')
    if args.plan_only:
        prepare(args)
    else:
        with activity(args.private_root or rooted.region.DEFAULT_ROOT, 'prepare'):
            prepare(args)


if __name__ == '__main__':
    main()
