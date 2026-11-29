"""Prepare fresh, identity-separated overlays from reviewed static loader roots.

Uses the existing translator's bounded control-flow discovery, not linear seeds
at every aligned address. Original loader execution and live validation remain
required at runtime. No guest execution, preload or interpreter is introduced.
"""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
import os
from pathlib import Path
import subprocess
import struct

import extend_private_resident_region as region
import prepare_private_resident_links as resident
from private_overlay_loader_roots import discover, alternate_state_roots
import private_overlay_source as source
from private_overlay_coverage import prune_unused_empty_validations
from private_preparation_limits import require_bank_capacity, MAX_PACKAGE_BANKS
from retain_private_dev_boot import activity, checked


IDENTITY = ('overlay_table_index', 'overlay_id', 'file_id', 'overlay_sha256',
            'runtime_start', 'size', 'source_rom_offset')


def identity(row):
    return tuple(row.get(key) for key in IDENTITY)


def select_new(package, meta, report):
    """Require corroboration from at least two distinct, already matched overlays."""
    matched, new = set(), defaultdict(list)
    matched_by_rule, new_rules = defaultdict(set), set()
    for root in report['roots']:
        banks = [bank for bank in meta.get('extra_banks', [])
                 if bank.get('source_kind') == 'owned_rom_overlay' and bank.get('cpu') == 0 and
                 all(bank.get(key) == root[key] for key in IDENTITY if key != 'overlay_table_index')]
        if banks:
            validated = False
            for bank in banks:
                if source.sha256((package/(bank['id']+'.bin')).read_bytes()) != root['overlay_sha256']:
                    raise ValueError('matched overlay compiler input differs')
                dispatch = (package/(bank['id']+'_dispatch.c')).read_text()
                keys = region.ext.dispatch_keys(dispatch)
                if (bank.get('root_evidence_kind') != 'static_loader_direct_entry' and
                    (root['address'], root['mode']) in keys and
                    not region.rejected_rows(dispatch, {root['address']}, root['mode'])):
                    validated = True
            if validated:
                matched.add(identity(root))
                matched_by_rule[root.get('evidence_rule','immediate_direct_entry')].add(identity(root))
            # Existing identities are calibration only; never silently fill them.
        else:
            new[identity(root)].append(root)
            new_rules.add(root.get('evidence_rule','immediate_direct_entry'))
    if len(matched) < 2:
        raise ValueError('two distinct previously matched overlay entries must corroborate the loader pattern')
    if not new:
        raise ValueError('no new supported overlay identities have static roots')
    if any(len(matched_by_rule[rule]) < 2 for rule in new_rules):
        raise ValueError('two distinct previously matched entries must corroborate each new root rule')
    return matched, dict(new)


def read_inputs(package, meta, rom, loader, alternate_loader=None, decoder=None):
    known, raw, _, _ = resident.inspect(package, meta)
    expected_header = (package/'boot_header.bin').read_bytes()
    with rom.open('rb') as stream:
        inventory = source.read_overlay_initializer_roots(stream, expected_header, source.ROM_SHA256)
        total, header, table, fat = source._read_overlay_tables(stream, expected_header, source.ROM_SHA256)
        # Bind the resident caller bytes to the same complete ROM, not just a
        # separately self-consistent preparation/configuration pair.
        offset, _, load, size = struct.unpack_from('<4I', header, 0x20)
        if (load, size) != (meta['images'][0]['load'], len(raw)) or source.read_exact(stream, offset, size, total) != raw:
            raise ValueError('resident initial image differs from matched ROM')
        report = discover(raw, load, known, inventory['overlays'], loader)
        if alternate_loader is not None:
            if decoder is None:
                raise ValueError('explicit project-owned decoder required for alternate loader proof')
            from private_overlay_loader_bridge import verify, decoder_reader
            bridge=verify(decoder_reader(decoder,raw,load),report['loader'],alternate_loader,known)
            roots,rejected=alternate_state_roots(raw,load,known,inventory['overlays'],bridge)
            report['loader_bridge']=bridge
            report['roots'].extend(roots)
            report['rejected_alternate_calls']=rejected
        matched, groups = select_new(package, meta, report)
        payloads = {}
        for key, roots in groups.items():
            row, data, _, _, _ = source._read_overlay_payload(stream, total, header, table, fat, roots[0]['overlay_table_index'])
            if identity(row) != key:
                raise ValueError('overlay identity changed after root discovery')
            payloads[key] = data
        if source._source_sha256(stream) != source.ROM_SHA256:
            raise ValueError('ROM changed during static root preparation')
    return report, matched, groups, payloads


def write_config(path, name, row, raw, roots):
    entries = sorted({(r['address'], r['mode']) for r in roots})
    # Omit authoritative_entry_points and instruction-sized extents: the pinned
    # finder follows control flow from these actual roots within this image.
    text = (f'[program]\nname="static rooted overlay"\nid="{name}"\ncpu="arm9"\n'
            f'load_address={row["runtime_start"]}\nsize={len(raw)}\nentry_pc={entries[0][0]}\n'
            f'[identity]\nsha1="{hashlib.sha1(raw).hexdigest()}"\n')
    for index, (address, mode) in enumerate(entries):
        text += f'[[entry_point]]\naddr={address}\nmode="{mode}"\nname="static_root_{index}"\n'
    with path.open('x') as file:
        file.write(text)


def filter_dispatch(text, name, roots, start, size):
    keys = region.ext.dispatch_keys(text)
    if not keys or len(keys) > source.MAX_OVERLAY_BYTES // 2:
        raise ValueError('empty or excessive discovered dispatch table')
    if any(address % resident.WIDTH[mode] or not start <= address <= start+size-resident.WIDTH[mode]
           for address, mode in keys):
        raise ValueError('discovered dispatch leaves selected initialized image')
    bad = set()
    for mode in resident.WIDTH:
        bad.update((a, mode) for a in region.rejected_rows(text, {a for a, m in keys if m == mode}, mode))
    valid = keys - bad
    if not {(r['address'], r['mode']) for r in roots} <= valid:
        raise ValueError('static overlay root lacks usable live-byte validation')
    final, removed = region.ext.restrict_dispatch(text, name, valid)
    final, pruned = prune_unused_empty_validations(final)
    return final, valid, dict(rejected_rows=len(bad), removed_dispatch_rows=removed, pruned_empty_arrays=pruned)


def prepare(args):
    private_root = checked(getattr(args, 'private_root', None) or region.DEFAULT_ROOT)
    package, out = [checked(path, private_root) for path in (args.package, args.out)]
    if package.parent != private_root or out.parent != private_root or out.exists():
        raise ValueError('unchanged private parent and fresh sibling output required')
    if not 1 <= args.max_new_entries <= 65536:
        raise ValueError('static batch entry limit must be 1..65536')
    parent_bytes = (package/'preparation.json').read_bytes()
    meta = json.loads(parent_bytes)
    report, matched, groups, payloads = read_inputs(package, meta, args.rom, args.loader_address,
                                                 getattr(args,'alternate_loader_address',None),getattr(args,'decoder',None))
    extra = list(meta.get('extra_banks', []))
    require_bank_capacity(extra, len(groups))
    summary = dict(corroborating_identities=len(matched), new_overlay_identities=len(groups),
                   static_roots=sum(len(roots) for roots in groups.values()),
                   planned_banks=len(groups), total_banks_before=2+len(extra),
                   bank_limit=MAX_PACKAGE_BANKS, execution='NOT_RUN')
    if args.plan_only:
        print(json.dumps(dict(status='STATIC_ROOT_PLAN_ONLY', **summary)))
        return summary
    translator = region.pinned_translator(args.source)
    names = region.parent_files(meta)
    if not all(hook in (package/'private_main.c').read_text() for hook in
               ('#include "extra_banks.inc"', 'private_bind_banks(&p);', 'private_release_banks();')):
        raise ValueError('immutable bank registration hooks required')
    out.mkdir()
    parent_hashes, storage = resident.copy_parent_files(package, out, names, meta)
    (out/'static-overlay-roots.json').write_text(json.dumps(report, indent=2))
    generated = []
    total = 0
    for key, roots in sorted(groups.items()):
        row = roots[0]
        raw = payloads[key]
        name = f'copy_cpu0_{len(extra)}'
        if any((out/(name+suffix)).exists() for suffix in region.BANK_FILES):
            raise ValueError('fresh immutable overlay bank name required')
        (out/(name+'.bin')).write_bytes(raw)
        write_config(out/(name+'.toml'), name, row, raw, roots)
        with (out/('translate-'+name+'.log')).open('x') as log:
            subprocess.run([str(translator), '--config', str(out/(name+'.toml')), '--bin', str(out/(name+'.bin')),
                            '--out', str(out), '--bank', name, '--validate-live-bytes', '--inline-leaf-max-insns', '0'],
                           check=True, timeout=90, stdout=log, stderr=subprocess.STDOUT,
                           env=dict(os.environ, NDSRECOMP_NO_RELOC_SCAN='1'))
        dispatch = out/(name+'_dispatch.c')
        text, keys, filtering = filter_dispatch(dispatch.read_text(), name, roots, row['runtime_start'], len(raw))
        total += len(keys)
        if total > args.max_new_entries:
            raise ValueError('discovered overlay batch exceeds explicit entry budget')
        dispatch.write_text(text)
        (out/(name+'_identity.c')).write_text(
            f'#include "runtime_arm.h"\nunsigned {name}_static(void){{return NDS_STATIC_CPU;}}\n')
        if not all((out/(name+suffix)).is_file() for suffix in region.BANK_FILES):
            raise ValueError('missing generated overlay artifact')
        bank = {field: row[field] for field in IDENTITY}
        bank.update(id=name, cpu=0, source_kind='owned_rom_overlay', source_start=row['source_rom_offset'],
                    entry_count=len(keys), root_evidence_kind='static_loader_direct_entry',
                    evidence=str(out/'static-overlay-roots.json'))
        extra.append(bank)
        generated.append(dict(id=name, overlay_id=row['overlay_id'], entries=len(keys),
                              by_mode=dict(Counter(mode for _, mode in keys)), filtering=filtering))
    region.bind_banks(out, extra)
    for name, digest in parent_hashes.items():
        if source.sha256((package/name).read_bytes()) != digest or source.sha256((out/name).read_bytes()) != digest:
            raise ValueError('immutable parent input differs after preparation')
    if (package/'preparation.json').read_bytes() != parent_bytes:
        raise ValueError('parent preparation changed')
    result = dict(schema='ivalice-static-overlay-root-batch-v1', **summary,
                  parent=str(package), parent_preparation_sha256=source.sha256(parent_bytes),
                  added_dispatch_entries=total, total_banks_after=2+len(extra), generated=generated,
                  parent_storage=storage, preserved_parent_files=len(names),
                  guest_preload_added=False, original_loader_required=True, live_validation_required=True)
    meta.update(extra_banks=extra, current_preparation_operation='static_overlay_root_batch',
                status='STATIC_OVERLAY_ROOTS_GENERATED_NOT_RUN', static_overlay_root_batch=result)
    (out/'preparation.json').write_text(json.dumps(meta, indent=2))
    print(json.dumps({k:result[k] for k in ('added_dispatch_entries','new_overlay_identities','total_banks_after','execution')}))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('package', 'out', 'source'):
        parser.add_argument('--'+name, required=True, type=Path)
    parser.add_argument('--rom', type=Path, default=source.OWNED_ROM)
    parser.add_argument('--loader-address', required=True, type=lambda value: int(value, 0))
    parser.add_argument('--alternate-loader-address', type=lambda value: int(value, 0))
    parser.add_argument('--decoder', type=Path, help='explicit shared-CMake ARM syntax adapter for alternate-loader proof')
    parser.add_argument('--private-root', type=Path)
    parser.add_argument('--max-new-entries', type=int, default=65536)
    parser.add_argument('--plan-only', action='store_true')
    args = parser.parse_args()
    if args.plan_only:
        prepare(args)
    else:
        with activity(args.private_root or region.DEFAULT_ROOT, 'prepare'):
            prepare(args)


if __name__ == '__main__':
    main()
