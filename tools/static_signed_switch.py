"""Plan unobserved signed branch tables in positively rooted static loader banks."""
import hashlib
from functools import partial

import arm9_inline_switch_inventory as inventory
import arm9_r2_callbacks as callbacks
import observed_signed_switch as signed


PROOF_KIND = 'arm9_static_loader_signed_two_bound_branches_v1'
ZERO_MOVE_PROOF_KIND = 'arm9_static_loader_cmp_mov_zero_bgt_cmp_zero_addge_v1'
WORD_LOAD_PROOF_KIND = 'arm9_static_loader_cmp_ldr_bgt_cmp_zero_addge_v1'
GUARD_PROOFS = {None: PROOF_KIND, 'mov_zero': ZERO_MOVE_PROOF_KIND, 'ldr_word': WORD_LOAD_PROOF_KIND}


def _tables(raw, load, interposed):
    # Negative-only prefilter for the three invariant high bytes of ADDGE.
    marker = bytes.fromhex('f1 8f a0')
    distance = 17 if interposed else 13
    offset = raw.find(marker, distance)
    while offset >= 0:
        first = load + offset - distance
        if first % 4 == 0:
            table = signed.decode(raw, load, first, interposed=interposed)
            if table is not None:
                yield table
        offset = raw.find(marker, offset + 1)


def registrations(package, raw, identity, overlays):
    def file(name):
        return inventory._file(package, name)
    load = identity['runtime_start']
    registered = set()
    names = []
    for bank in overlays:
        if not all(bank[k] == v for k, v in identity.items() if k in bank):
            continue
        if any(k not in bank for k in identity):
            raise ValueError('incomplete matching overlay registration identity: '+bank['id'])
        name = bank['id']
        if file(name+'.bin').read_bytes() != raw or callbacks._bind_bank(bank, raw) != identity:
            raise ValueError('matching registration payload differs: '+name)
        dispatch = inventory.links._code_mask(file(name+'_dispatch.c').read_text())[0]
        registered.update(inventory._dispatch(name, dispatch, raw, load, bank['entry_count']))
        names.append(name)
    return registered, names


def loader_source(package, root, image, meta, bank, raw, registered, *, source_kinds=('static_loader_direct_entry',),
                  ancestors=(), proof_cache=None):
    def file(name):
        return inventory._file(package, name)
    name, load = bank['id'], bank['runtime_start']
    if bank.get('root_evidence_kind') not in source_kinds:
        raise ValueError('positive overlay root of the requested kind required')
    context = inventory._context(package, name, raw, load, bank['entry_count'])
    report_file = inventory.links.checked(bank['evidence'], root)
    report = inventory._json(report_file)
    inventory._root_proof(context, bank, report, package, root, image, meta, ancestors, proof_cache)
    if not context['roots'] <= registered:
        raise ValueError('loader root missing from exact same-overlay registration')
    rows = signed.emitted.certified_rows(context['source'], file(name+'_dispatch.c').read_text(),
                                         raw, load, registered)
    source = dict(bank=name, root_kind=bank['root_evidence_kind'],
                  root_report_sha256=hashlib.sha256(report_file.read_bytes()).hexdigest(),
                  file_sha256={ext: hashlib.sha256(file(name+ext).read_bytes()).hexdigest()
                               for ext in ('.bin','.toml','.c','_dispatch.c')})
    return rows, source


def _group(package, meta, root, image, candidates, overlays, *, find_tables, match_function, proof_kind,
           source_kinds=('static_loader_direct_entry',), eligible=None):
    first = candidates[0]
    def file(name):
        return inventory._file(package, name)
    raw = file(first['id']+'.bin').read_bytes()
    identity = callbacks._bind_bank(first, raw)
    load = identity['runtime_start']
    tables = list(find_tables(raw, load))
    if not tables:
        return None
    registered, names = registrations(package, raw, identity, overlays)
    pending = [t for t in tables if any((a, 'arm') not in registered for a in t['cases'])]
    if not pending:
        return None
    sites = {}
    seeds = set()
    sources = []
    for bank in candidates:
        name = bank['id']
        if eligible is not None and not eligible(pending, file(name+'_dispatch.c').read_text()):
            continue
        rows, source = loader_source(package, root, image, meta, bank, raw, registered, source_kinds=source_kinds)
        matched = False
        for table in pending:
            function = match_function(table, rows, registered, raw, load)
            if function is None:
                continue
            matched = True
            site = sites.setdefault(table['compare'], dict(table, sources=[]))
            site['sources'].append(dict(bank=name, function=function))
            seeds.update((a,'arm') for a in table['cases'] if (a,'arm') not in registered)
        if matched:
            sources.append(source)
    if seeds:
        return dict(identity=dict(cpu=0,source_kind='owned_rom_overlay',**identity),
                    proof_kind=proof_kind,
                    execution='UNOBSERVED', registration_banks=names,
                    source_proofs=sources, sites=[sites[k] for k in sorted(sites)],
                    novelty_known=True, novel_case_count=len(seeds),
                    novel_case_roots=[dict(address=a,mode=m) for a,m in sorted(seeds)])


def loader_inventory(package, meta, root, scan, *, source_kinds=('static_loader_direct_entry',)):
    """Restrict discovery to requested positive origins and retain each version's registrations."""
    package = inventory.links.checked(package, root)
    if package.parent != root or inventory._json(inventory._file(package,'preparation.json')) != meta:
        raise ValueError('immutable direct parent preparation required')
    image = inventory._file(package,'image0.bin').read_bytes()
    description = meta['images'][0]
    if description.get('cpu', 0) != 0 or len(image) != description['bytes']:
        raise ValueError('parent ARM9 image differs')
    banks = meta.get('extra_banks', [])
    if len({b['id'] for b in banks}) != len(banks):
        raise ValueError('duplicate parent bank identifier')
    overlays = [b for b in banks if b.get('cpu') == 0 and b.get('source_kind') == 'owned_rom_overlay']
    candidates = {}
    for bank in overlays:
        if bank.get('root_evidence_kind') in source_kinds:
            key = tuple(bank[k] for k in inventory.IDENTITY)
            candidates.setdefault(key, []).append(bank)
    groups, deferred = [], []
    for sources in candidates.values():
        try:
            group = scan(package, meta, root, image, sources, overlays)
        except (KeyError, ValueError, OSError) as exc:
            deferred.append(dict(bank=sources[0]['id'], reason=str(exc)))
            continue
        if group is not None:
            groups.append(group)
    return dict(groups=groups, deferred=deferred, novelty_complete=not deferred)


def inspect(package, meta, root, *, interposed=None):
    scan = partial(_group, find_tables=partial(_tables, interposed=interposed),
                   match_function=signed.emitted_function, proof_kind=GUARD_PROOFS[interposed])
    return loader_inventory(package, meta, root, scan)
