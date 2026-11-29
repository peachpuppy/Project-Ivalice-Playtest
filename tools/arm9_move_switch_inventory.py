"""Inventory CMP/MOV-zero/ADDLS case heads in positively rooted ARM9 overlay banks."""
import argparse
import json
from pathlib import Path

import arm9_inline_switch_inventory as original
import arm9_move_switch_roots as moves


def _typed(keys):
    return [dict(address=a, mode=m) for a, m in sorted(keys)]


def _scan_group(package, group, banks, max_cases):
    base = group['identity']['runtime_start']
    representative = group['banks'][0]
    raw = original._file(package, representative+'.bin').read_bytes()
    identity = moves.callbacks._bind_bank(banks[representative], raw)
    if any(group['identity'][key] != value for key, value in identity.items()):
        raise ValueError('verified overlay identity changed')
    # All allowed little-endian ADDLS words share these three bytes. This
    # negative-only filter avoids rereading generated C for unrelated overlays.
    if b'\xf1\x8f\x90' not in raw:
        return dict(sites=[], known_case_heads=[], novel_case_heads=[])
    registered = set()
    tables = {}
    for name in group['registration_banks']:
        bank = banks[name]
        if moves.callbacks._bind_bank(bank, raw) != identity:
            raise ValueError('verified overlay identity changed')
        table = original._file(package, name+'_dispatch.c').read_text()
        registered.update(original._dispatch(name, original.links._code_mask(table)[0], raw, base, bank['entry_count']))
        if name in group['banks']:
            tables[name] = table
    if len(registered) != group['registered_keys']:
        raise ValueError('verified registration count changed')
    sites = {}
    cases = set()
    for name in group['banks']:
        source = original._file(package, name+'.c').read_text()
        _, found = moves.plan(banks[name], raw, source, tables[name], registered, max_cases=max_cases)
        for site in found:
            key = (site['compare'], site['dispatch'])
            if key not in sites:
                sites[key] = {k: v for k, v in site.items() if k not in ('bank', 'identity', 'function')}
                sites[key]['sources'] = []
            sites[key]['sources'].append(dict(bank=name, function=site['function']))
            cases.update((a, 'arm') for a in site['cases'])
    return dict(sites=[sites[k] for k in sorted(sites)], known_case_heads=_typed(cases & registered),
                novel_case_heads=_typed(cases - registered))


def inspect(package, *, private_root=None, exclude_identity_of=None, max_cases=256,
            _ancestors=(), _proof_cache=None, legacy_rom=None):
    if type(max_cases) is not int or not 1 <= max_cases <= 256:
        raise ValueError('finite inline case bound required')
    root = original.links.checked(private_root or original.links.region.DEFAULT_ROOT)
    package = original.links.checked(package, root)
    if package.parent != root:
        raise ValueError('direct prepared package required')
    manifest = original._file(package, 'preparation.json')
    # Same metadata bound as the public inventory CLI.
    with manifest.open('rb') as stream:
        before = stream.read(4*1024*1024+1)
    if len(before) > 4*1024*1024:
        raise ValueError('bounded preparation metadata required')
    meta = json.loads(before)
    legacy_registration = None
    if legacy_rom is not None:
        import legacy_overlay_registration as compatibility
        meta, legacy_registration = compatibility.registration_view(package, meta, legacy_rom, root)
    banks = {b['id']: b for b in meta['extra_banks']}
    if len(banks) != len(meta['extra_banks']):
        raise ValueError('duplicate preparation bank id')
    exclude = None
    if exclude_identity_of is not None:
        bank = banks.get(exclude_identity_of, {})
        if (bank.get('cpu') != 0 or bank.get('source_kind') != 'owned_rom_overlay'
                or any(k not in bank for k in original.IDENTITY)):
            raise ValueError('named exclusion requires an exact overlay identity in this package')
        exclude = {k: bank[k] for k in original.IDENTITY}
    # The original recognizer must still replay its own immutable producer proofs.
    prior = original.inspect(package, meta, private_root=root, _ancestors=_ancestors, _proof_cache=_proof_cache)
    skipped = [item for item in prior['skipped']
               if banks.get(item['bank'], {}).get('source_kind') == 'owned_rom_overlay']
    # The original inventory defers a partially named legacy overlay in matching
    # groups. If it retained no identity fields at all, any group may match.
    unlocated = [item for item in skipped if item['reason'] == 'legacy_overlay_without_complete_table_identity'
                 and not any(k in banks[item['bank']] for k in original.IDENTITY)]
    result = []
    for group in prior['groups']:
        identity = group['identity']
        if identity['source_kind'] != 'owned_rom_overlay' or (
                exclude is not None and all(identity[k] == v for k, v in exclude.items())):
            continue
        problems = list(group['incomplete_banks']) + unlocated
        item = dict(identity=identity, banks=group['banks'], registration_banks=group['registration_banks'],
                    deferred=problems, known_case_heads=None, novel_case_heads=None, sites=None)
        if group['novelty_known'] and not problems:
            try:
                item.update(_scan_group(package, group, banks, max_cases))
            except (KeyError, OSError, ValueError, TypeError) as exc:
                problems.append(dict(reason=str(exc)))
        result.append(item)
    if manifest.read_bytes() != before:
        raise ValueError('preparation metadata changed during inventory')
    result = dict(schema='ivalice-arm9-move-switch-inventory-v1', plan_only=True,
                proof_kind=moves.PROOF_KIND, excluded_identity=exclude, groups=result, skipped=skipped,
                novelty_complete=prior['novelty_complete'] and all(g['novel_case_heads'] is not None for g in result),
                verified_novel_case_count=sum(len(g['novel_case_heads'] or []) for g in result),
                identities_with_verified_novel_cases=sum(bool(g['novel_case_heads']) for g in result),
                deferred_identity_count=sum(g['novel_case_heads'] is None for g in result))
    if legacy_registration is not None:
        compatibility.validate_unchanged(package, legacy_registration)
        result['legacy_registration'] = legacy_registration
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package', required=True, type=Path)
    parser.add_argument('--private-root', type=Path)
    parser.add_argument('--exclude-identity-of', metavar='BANK')
    parser.add_argument('--max-cases', type=int, default=256)
    parser.add_argument('--legacy-rom', type=Path)
    args = parser.parse_args(argv)
    print(json.dumps(inspect(args.package, private_root=args.private_root,
                             exclude_identity_of=args.exclude_identity_of, max_cases=args.max_cases,
                             legacy_rom=args.legacy_rom), indent=2))


if __name__ == '__main__':
    main()
