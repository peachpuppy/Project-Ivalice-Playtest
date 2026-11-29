"""Inventory calls to the retained, independently reviewed ARM9 R2 wrapper."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re

import arm9_inline_switch_inventory as proof
import arm9_r2_callbacks as callbacks
import overlay_resident_inventory as cfg
import prepare_private_r2_callback_roots as prepared
import prepare_private_resident_links as links


ERRORS = (OSError, ValueError, KeyError, TypeError, IndexError)
REVIEWED = 'reviewed_r2_callback_cfg_entry'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def overlay_input(package, bank):
    if not re.fullmatch(r'copy_cpu0_[0-9]+', bank['id']):
        raise ValueError('ordinary ARM9 overlay bank name required')
    raw = proof._file(package, bank['id']+'.bin').read_bytes()
    callbacks._bind_bank(bank, raw)
    return raw


def bound_origin(package, root, meta, image, bank, cache):
    raw = overlay_input(package, bank)
    context = proof._context(package, bank['id'], raw, bank['runtime_start'], bank['entry_count'])
    report = proof._json(links.checked(bank['evidence'], root))
    proof._root_proof(context, bank, report, package, root, image, meta, proof_cache=cache)
    origins = cfg._entry_roots(bank, context, report)
    return context, report, origins


def review_anchor(package, root, meta, image, banks, request_path, reviewed_bank, cache):
    if (request_path is None) == (reviewed_bank is None):
        raise ValueError('specify exactly one retained request or reviewed callback bank')
    request_path = links.checked(request_path, root) if request_path is not None else None
    matches = []
    for bank in banks:
        if bank.get('root_evidence_kind') != REVIEWED:
            continue
        if reviewed_bank is not None:
            if bank['id'] == reviewed_bank:
                matches.append(bank)
        else:
            try:
                report = proof._json(links.checked(bank['evidence'], root))
                retained_path = links.checked(report['request_path'], root)
            except ERRORS:
                # A bad sibling is reported in the per-bank inventory.
                continue
            if retained_path == request_path:
                matches.append(bank)
    if len(matches) != 1:
        raise ValueError('exactly one retained reviewed callback bank must bind this selection')
    bank, = matches
    bound = bound_origin(package, root, meta, image, bank, cache)
    _, report, _ = bound
    request = report['request']
    contract = request['contract']
    # _root_proof reproduced the immutable parent plan, request and independent review.
    review_bytes = links.checked(request['independent_review'], root).read_bytes()
    review = prepared.bind_review(request, review_bytes, image, meta['images'][0]['load'])
    callee = callbacks.emitted.address(contract['callee'])
    if (contract['kind'] != callbacks.CONTRACT or contract['resident_sha256'] != digest(image)
            or not any(r['start'] <= callee <= r['start']+r['size']-4 for r in review['ranges'])):
        raise ValueError('callee must lie in an original reviewed instruction range')
    info = dict(bank=bank['id'], caller_bank=request['bank'], identity=request['identity'],
                contract=contract, request_sha256=report['request_sha256'],
                review_sha256=report['review_sha256'], prior_plan_sha256=report['plan_sha256'])
    return info, bound


def registration(package, banks):
    """Group all validated dispatch tables, including ones without positive origins."""
    groups = {}
    failures = []
    for bank in banks:
        ident = {k: bank.get(k) for k in proof.IDENTITY}
        key = tuple(ident.values())
        try:
            raw = overlay_input(package, bank)
            table = proof._file(package, bank['id']+'_dispatch.c').read_text()
            keys = proof._dispatch(bank['id'], links._code_mask(table)[0], raw,
                                   bank['runtime_start'], bank['entry_count'])
        except ERRORS as exc:
            failures.append(dict(bank=bank['id'], identity=ident, reason=str(exc)))
            continue
        group = groups.setdefault(key, dict(identity=ident, known=set(), banks={}, targets={}))
        group['known'].update(keys)
        group['banks'][bank['id']] = digest(table.encode())
    for group in groups.values():
        group['incomplete'] = [
            f['bank'] for f in failures if all(value is None or value == group['identity'][k]
                                               for k, value in f['identity'].items())]
    return groups, failures


def inspect(package, *, private_root, request=None, reviewed_bank=None, max_nodes=65536, max_edges=16384,
            legacy_rom=None):
    if any(type(n) is not int or not 1 <= n <= 65536 for n in (max_nodes, max_edges)):
        raise ValueError('node and edge budgets per bank must be integers in [1, 65536]')
    root = links.checked(private_root)
    package = links.checked(package, root)
    if package.parent != root:
        raise ValueError('direct prepared package required')
    meta = proof._json(proof._file(package, 'preparation.json'))
    image = proof._file(package, 'image0.bin').read_bytes()
    image_row = meta['images'][0]
    load = image_row['load']
    if (type(image_row.get('cpu', 0)) is not int or image_row.get('cpu', 0) != 0
            or image_row['bytes'] != len(image) or type(load) is not int or load % 4
            or not 0x02000000 <= load < load+len(image) <= 0x02400000):
        raise ValueError('original ARM9 resident image required')
    extras = meta['extra_banks']
    if len({b['id'] for b in extras}) != len(extras):
        raise ValueError('duplicate preparation bank id')
    banks = [b for b in extras if b.get('cpu') == 0 and b.get('source_kind') == 'owned_rom_overlay']
    blocked = []
    for bank in extras:
        if bank.get('cpu') != 0 or bank.get('source_kind') == 'resident_initial_image':
            continue
        start, size = bank.get('runtime_start'), bank.get('size')
        if type(start) is not int or type(size) is not int or not 0 <= start < start+size <= 2**32:
            raise ValueError('unknown initialized ARM9 span for '+bank['id'])
        blocked.append((start, start+size))
    cache = {}
    anchor, anchor_bound = review_anchor(package, root, meta, image, banks, request, reviewed_bank, cache)
    callee = anchor['contract']['callee']
    if any(callee < end and start < callee+4 for start, end in blocked):
        raise ValueError('reviewed resident wrapper overlaps an initialized nonresident span')

    registration_banks = banks
    legacy_registration = None
    if legacy_rom is not None:
        import legacy_overlay_registration as compatibility
        registration_meta, legacy_registration = compatibility.registration_view(package, meta, legacy_rom, root)
        registration_banks = [b for b in registration_meta['extra_banks']
                              if b.get('cpu') == 0 and b.get('source_kind') == 'owned_rom_overlay']
    groups, failures = registration(package, registration_banks)
    bad = {f['bank']: f['reason'] for f in failures}
    records = []
    for bank in banks:
        name = bank['id']
        kind = bank.get('root_evidence_kind')
        record = dict(bank=name, kind=kind or 'registration_only')
        records.append(record)
        if kind not in cfg.KINDS:
            record['status'] = 'registration_only'
            continue
        try:
            if name in bad:
                raise ValueError(bad[name])
            identity = callbacks.identity(bank)
            group = groups[tuple(identity.values())]
            ctx, report, origins = (anchor_bound if name == anchor['bank'] else
                                    bound_origin(package, root, meta, image, bank, cache))
            sites, stats = [], Counter()
            table = proof._file(package, name+'_dispatch.c').read_text()
            if digest(table.encode()) != group['banks'][name]:
                raise ValueError('registration changed during inspection')

            def review_rows(reached, edges, provenance):
                calls = {e['origin']: e for e in edges if e['transfer'] == 'BL' and
                         e['origin_mode'] == 'arm' and (e['address'], e['mode']) == (callee, 'arm')}
                stats['reached_wrapper_bl'] = len(calls)
                if not calls:
                    return
                starts = callbacks.locate_reached_loads(ctx['raw'], ctx['load'], reached, callee)
                stats['reached_r2_literal_starts'] = len(starts)
                if not starts:
                    return
                rows = callbacks.emitted.certified_rows(ctx['source'], table, ctx['raw'], ctx['load'], group['known'])
                for pc, _ in starts:
                    if pc not in rows:
                        stats['missing_emitted_load'] += 1
                        continue
                    # Same original/ordinary-emission argument verifier used by callbacks.plan.
                    site, status = callbacks._scan(pc, rows, ctx['raw'], ctx['load'], callee)
                    if not site:
                        stats[status] += 1
                        continue
                    if (site['callsite'] not in calls or
                            any((a, 'arm') not in reached for a in range(pc, site['callsite']+4, 4))):
                        stats['missing_verified_walk_edge_or_window'] += 1
                        continue
                    site['load_path'] = provenance((pc, 'arm'))
                    site['bank'] = name
                    sites.append(site)
                    stats['matched'] += 1

            walk = cfg._walk(bank, ctx['raw'], ctx['source'], origins, cfg._owners(package, ctx),
                             len(image), load, set(), blocked_ranges=blocked, max_nodes=max_nodes,
                             max_edges=max_edges, review_reached=review_rows)
            walk.pop('edges')
            deferred = (walk['node_limit_reached'] or walk['edge_limit_reached'] or
                        walk['counts'].get('overlapping_instruction_paths') or not walk['roots_with_owned_emission'])
            record.update(status='deferred' if deferred else 'walked', identity=identity, **walk,
                          arguments=dict(stats), site_count=len(sites), source_lf_sha256=digest(ctx['source'].encode()),
                          root_report_canonical_sha256=prepared.batch.digest(report))
            if deferred:
                record['reason'] = 'CFG budget, overlapping paths or missing origin emission'
                continue
            for site in sites:
                key = site['address'], site['mode']
                group['targets'].setdefault(key, []).append(site)
        except ERRORS as exc:
            record.update(status='deferred', reason=str(exc))

    results = []
    totals = Counter(known=0, novel=0, unresolved=0)
    for group in groups.values():
        targets = []
        for (address, mode), refs in sorted(group['targets'].items()):
            status = ('known' if (address, mode) in group['known'] else
                      'unresolved' if group['incomplete'] else 'novel')
            totals[status] += 1
            targets.append(dict(address=address, mode=mode, status=status, references=refs,
                                distinct_callsites=len({s['callsite'] for s in refs})))
        novel = [dict(address=t['address'], mode=t['mode']) for t in targets if t['status']=='novel']
        results.append(dict(identity=group['identity'], registration_sha256=group['banks'],
                            incomplete_registration_banks=group['incomplete'], targets=targets,
                            novel_typed_candidates=novel))
    by_kind = {}
    for record in records:
        bucket = by_kind.setdefault(record['kind'], Counter())
        bucket[record['status']] += 1
    result = dict(schema='ivalice-arm9-r2-overlay-inventory-v1', plan_only=True, execution='NOT_RUN',
                review=anchor, counts=dict(totals), banks=records, registration_failures=failures,
                by_identity=results, bank_statuses_by_origin=by_kind,
                scope='Statically reachable in the supported registered CFG. Counts cover verified paths only. '
                      'Conditional branches and returning calls admit alternatives; runtime feasibility and '
                      'callback execution are unverified. Novel means absent from the exact overlay registration.')
    if legacy_registration is not None:
        compatibility.validate_unchanged(package, legacy_registration)
        result['legacy_registration'] = legacy_registration
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--private-root', type=Path, default=links.region.DEFAULT_ROOT)
    selected = parser.add_mutually_exclusive_group(required=True)
    selected.add_argument('--request', type=Path, help='request bound by a retained R2 callback bank')
    selected.add_argument('--reviewed-bank', help='retained R2 callback bank containing the historical request')
    parser.add_argument('--max-nodes', type=int, default=65536)
    parser.add_argument('--max-edges', type=int, default=16384)
    parser.add_argument('--legacy-rom', type=Path)
    args = parser.parse_args(argv)
    print(json.dumps(inspect(**vars(args)), indent=2))


if __name__ == '__main__':
    main()
