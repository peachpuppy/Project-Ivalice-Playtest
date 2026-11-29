"""Read-only registration membership for legacy ARM9 overlays missing their table index."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import struct

import arm9_inline_switch_inventory as proof
import arm9_r2_callbacks as callbacks
import overlay_resident_inventory as emitted
import private_overlay_source as source


LEGACY = tuple(k for k in proof.IDENTITY if k != 'overlay_table_index')
POLICY = 'original-overlay-table-registration-v2'


class MissingEmission(ValueError):
    def __init__(self, missing):
        super().__init__(f'{len(missing)} typed registrations lack their own emitted row')
        self.missing = missing


def missing_shape(source_text, owners, key, raw, load):
    """Diagnostic categories only. This function grants no registration membership."""
    pc, mode = key
    function = owners[key]
    record = dict(address=pc, mode=mode, function=function, shape='missing_or_ambiguous_definition')
    functions = [f for f in emitted.FUNCTION.finditer(source_text.replace('\r\n','\n')) if f[3]==function]
    if len(functions) != 1:
        return record
    body = functions[0][4]
    labels = list(proof.links.ALL_LABEL.finditer(body))
    matching = [(i,label) for i,label in enumerate(labels) if int(label[1],16)==pc]
    record['shape'] = 'owner_without_matching_label'
    if len(matching) != 1:
        return record
    index, label = matching[0]
    end = labels[index+1].start() if index+1<len(labels) else len(body)
    row = body[label.end():end]
    code = proof.links._compact(row)
    record['row_lf_sha256'] = source.sha256(row.encode())
    record['shape'] = 'nonstandard_owned_row'
    if f'runtime_unimplemented_op("undefined",0x{pc:08X}u);return;' in code:
        record['shape'] = 'explicit_undefined_abort'
    elif mode == 'arm' and int.from_bytes(raw[pc-load:pc-load+4],'little')>>28 == 15:
        if 'condNV:neverexecutes' in code and f'g_cpu.R[15]=0x{pc+4:08X}u;' in code:
            record['shape'] = 'arm_nv_fetch_only'
    return record


def _decodes_arm_nv(word):
    # The pinned ArmDecoder::decode overrides NV for BLX immediate and PLD.
    # Its undefined paths take precedence over cond_never in ArmCodegen.
    if (word >> 28 != 15 or word & 0x0e000000 in (0x0a000000, 0x0c000000)
            or word & 0x0d70f000 == 0x0550f000 or word & 0x0e000010 == 0x06000010):
        return False
    if word & 0x0e0000f0 == 0x90:
        # sh=0 in the extra-transfer space is undefined unless the earlier
        # multiply, long multiply or swap decoder consumes the word.
        return word & 0x0f800000 in (0, 0x00800000) or word & 0x0fb00000 == 0x01000000
    return True


def _mapped_nv_body(body, pc):
    current, following = f'{pc:08X}', f'{pc+4:08X}'
    prefix = (f'    if (g_cpu.R[15] != 0x{current}u) {{\n'
              '        switch (g_cpu.R[15]) {\n'
              '            default: runtime_dispatch_bad_entry(g_cpu.R[15]); return;\n'
              '        }\n    }\n'
              f'L_{current}:\n')
    if not body.startswith(prefix):
        return False
    marker, _, code = body[len(prefix):].partition('\n')
    # The listing comment identifies the typed PC and NV condition. The ROM
    # word establishes the decode path independently of its display mnemonic.
    if not re.fullmatch(rf'    /\* {current}  {pc:08x} A [a-z][a-z0-9.]*nvs? [^*]*\*/', marker):
        return False
    # ArmCodegen::emit_instr's early NV case followed by the ordinary
    # emit_function_body tail for a standalone four-byte ARM mapping.
    return code == (
        '    /* cond NV: never executes */\n'
        f'    g_cpu.R[15] = 0x{current}u;\n'
        '    ++g_insn_count[g_nds_active];\n'
        '    if (g_insn_hook_armed) runtime_insn_slow();\n'
        f'    g_cpu.R[15] = 0x{following}u;\n'
        '    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_cycle_combine('
        f'nds_code_numc(0x{current}u, NDS_ARM9_CODE_K(0x{current}u, 0)), 0u, 0u, 0u)'
        ' : arm7_cycle_combine(1u, 0u, 0u, (0u != 0u)));\n'
        f'    /* fall-through to 0x{following} */\n'
        f'    g_cpu.R[15] = 0x{following}u;\n'
        f'    {{ static NdsLinkSlot _lnk_{following}_f = {{0, 0u, 0x{following}u, 0}};\n'
        f'      runtime_link_fallthrough(&_lnk_{following}_f); }}\n'
        '    return;\n')


def mapped_nv_registrations(context, owners, missing):
    """Prove exact mapped fetch-only owners for membership, outside CFG nodes."""
    if not missing:
        return set()
    text = context['source'].replace('\r\n', '\n')
    header, *entries = context['config'].split('[[entry_point]]')
    if ('authoritative_entry_points=true' not in header.splitlines()
            or re.search(r'\\\n|\?\?[/=]|%:', text)):
        return set()
    entries = set(entries)
    load, raw = context['load'], context['raw']
    candidates = {}
    for pc, mode in missing:
        mapped = f'mapped_{pc:x}_arm'
        symbol = context['name']+'_'+mapped
        if (mode == 'arm' and pc % 4 == 0 and load <= pc <= load+len(raw)-4
                and owners[pc, mode] == symbol
                and f'\naddr={pc}\nmode="arm"\nname="{mapped}"\nsize=4\n' in entries
                and _decodes_arm_nv(struct.unpack_from('<I', raw, pc-load)[0])):
            candidates[symbol] = pc
    if not candidates:
        return set()
    masked, comments = proof.links._code_mask(text)
    matches = {}
    for fn in emitted.FUNCTION.finditer(text):
        symbol = fn[3]
        if symbol not in candidates:
            continue
        pc = candidates[symbol]
        if symbol in matches:
            matches[symbol] = False
            continue
        label = f'L_{pc:08X}:'
        position = fn.start(4)+fn[4].find(label)
        matches[symbol] = (
            fn.start() in comments and masked[fn.start(3):fn.end(3)] == symbol
            and re.fullmatch(rf'/\* 0x{pc:08X}  mode=arm  end=0x{pc+4:08X}'
                             r'  branches=[0-9]+(?:  indirect)? \*/', fn[0].split('\n', 1)[0])
            and masked[position:position+len(label)] == label and _mapped_nv_body(fn[4], pc))
    return {(candidates[symbol], 'arm') for symbol, exact in matches.items() if exact}


def metadata_ranges(header, table, fat):
    fat_start, _, table_start, _ = struct.unpack_from('<4I', header, 0x48)
    ranges = [(0, len(header)), (fat_start, fat_start+len(fat)), (table_start, table_start+len(table))]
    for i, (lo, hi) in enumerate(ranges):
        if any(lo < end and start < hi for start, end in ranges[i+1:]):
            raise ValueError('overlapping ROM metadata')
    return ranges


def resolve(stream, tables, table_hashes, ranges, directory, bank):
    name = bank['id']
    if (type(bank['cpu']) is not int or bank['cpu'] != 0 or bank.get('source_kind') != 'owned_rom_overlay'
            or bank.get('root_evidence_kind') not in (None, 'registration_only')
            or 'overlay_table_index' in bank or not re.fullmatch(r'copy_cpu0_[0-9]+', name)):
        raise ValueError('unrooted ARM9 legacy overlay with absent table index required')
    if (any(type(bank.get(k)) is not int or bank[k] < 0 for k in LEGACY if k != 'overlay_sha256')
            or not isinstance(bank.get('overlay_sha256'), str) or not re.fullmatch(r'[0-9a-f]{64}', bank['overlay_sha256'])
            or bank.get('source_start') != bank['source_rom_offset']):
        raise ValueError('retained original overlay coordinates and SHA256 required')
    # Each FAT file ID names one span in this bound ROM. Identical numeric rows
    # can name the same bytes while carrying different table indices.
    coords = tuple(bank[k] for k in ('overlay_id','runtime_start','size','file_id'))
    matches = directory.get(coords, [])
    if len(matches) != 1:
        raise ValueError(f'{len(matches)} matching ARM9 descriptor rows; a unique row is required')
    row, raw, _, _, _ = source._read_overlay_payload(stream, *tables, matches[0], table_hashes)
    if any(bank[k] != row[k] for k in LEGACY):
        raise ValueError('descriptor, FAT offset or original overlay digest differs from legacy bank')
    for field in ('overlay_table_sha256', 'fat_table_sha256'):
        if field in bank and bank[field] != row[field]:
            raise ValueError('retained table hash differs')
    start, size = row['source_rom_offset'], row['size']
    if any(start < end and lo < start+size for lo, end in ranges):
        raise ValueError('overlay payload overlaps ROM metadata')
    return row, raw


def registration(package, bank, row, raw):
    name = bank['id']
    if proof._file(package, name+'.bin').read_bytes() != raw:
        raise ValueError('retained compiler input differs from original ROM overlay')
    identity = callbacks._bind_bank(dict(bank, overlay_table_index=row['overlay_table_index']), raw)
    table_path = proof._file(package, name+'_dispatch.c')
    table = table_path.read_text()
    ctx = proof._context(package, name, raw, row['runtime_start'], bank['entry_count'])
    for text in (table, ctx['source']):
        if re.search(r'(?m)^[ \t]*#[ \t]*(?:if|ifdef|ifndef|elif|else|endif|define|undef)\b', text):
            raise ValueError('conditional or macro-generated registration/emission needs separate review')
    if ctx['roots'] != ctx['known']:
        raise ValueError('legacy compiler entry list and retained registration differ')
    owners = emitted._owners(package, ctx)
    nodes = emitted._nodes(ctx['source'], owners, ctx['load'], len(raw))
    missing = owners.keys()-nodes.keys()
    nv_entries = mapped_nv_registrations(ctx, owners, missing)
    if missing-nv_entries:
        raise MissingEmission([missing_shape(ctx['source'],owners,key,raw,ctx['load'])
                               for key in sorted(missing-nv_entries)])
    mode = bank.get('coverage_mode')
    if mode is not None and (mode not in ('arm','thumb') or {m for _,m in owners} != {mode}):
        raise ValueError('declared legacy mode and dispatch differ')
    if table_path.read_text() != table:
        raise ValueError('dispatch changed during registration check')
    return identity, set(owners), dict(config_lf_sha256=source.sha256(ctx['config'].encode()),
        source_lf_sha256=source.sha256(ctx['source'].encode()), dispatch_lf_sha256=source.sha256(table.encode()),
        arm_nv_fetch_rows=len(nv_entries),
        unimplemented_rows=sum('runtime_unimplemented_op(' in node['code'] for node in nodes.values()))


def typed_ranges(keys):
    spans = []
    for mode, width in proof.links.WIDTH.items():
        for pc in sorted(a for a, m in keys if m == mode):
            if spans and spans[-1]['mode'] == mode and spans[-1]['end_exclusive'] == pc:
                spans[-1]['end_exclusive'] += width
            else:
                spans.append(dict(start=pc, end_exclusive=pc+width, mode=mode))
    return spans


def inspect(package, rom, private_root, *, bank_name=None):
    root = proof.links.checked(private_root)
    package = proof.links.checked(package, root)
    if package.parent != root:
        raise ValueError('direct prepared package required')
    manifest = proof._file(package, 'preparation.json')
    before = source.sha256(manifest.read_bytes())
    meta = proof._json(manifest)
    if meta.get('ROM_sha256') != source.ROM_SHA256:
        raise ValueError('prepared ROM identity differs from pinned original')
    banks = meta['extra_banks']
    if len({b['id'] for b in banks}) != len(banks):
        raise ValueError('duplicate preparation bank id')
    selected = [b for b in banks if b.get('cpu') == 0 and b.get('source_kind') == 'owned_rom_overlay'
                and 'overlay_table_index' not in b and b.get('root_evidence_kind') in (None,'registration_only')
                and (bank_name is None or b['id'] == bank_name)]
    if bank_name is not None and not selected:
        raise ValueError('requested bank is not an unrooted old-format ARM9 overlay')
    records, groups = [], {}
    with rom.open('rb') as stream:
        tables = source._read_overlay_tables(stream, proof._file(package, 'boot_header.bin').read_bytes(), source.ROM_SHA256)
        total, header, table, fat = tables
        ranges = metadata_ranges(header, table, fat)
        hashes = source.sha256(table), source.sha256(fat)
        offset, _, load, size = struct.unpack_from('<4I', header, 0x20)
        image_info = meta['images'][0]
        if ((load, size) != (image_info['load'], image_info['bytes']) or image_info.get('cpu',0) != 0
                or source.read_exact(stream, offset, size, total) != proof._file(package,'image0.bin').read_bytes()):
            raise ValueError('prepared ARM9 image differs from bound ROM')
        directory = {}
        for index, fields in enumerate(struct.iter_unpack('<8I', table)):
            coords = fields[0], fields[1], fields[2], fields[6]
            directory.setdefault(coords, []).append(index)
        for bank in selected:
            record = dict(bank=bank['id'], retained_identity={k:bank.get(k) for k in LEGACY})
            records.append(record)
            try:
                row, raw = resolve(stream, tables, hashes, ranges, directory, bank)
                identity, keys, evidence = registration(package, bank, row, raw)
            except (ValueError, OSError, KeyError, TypeError, IndexError) as exc:
                record.update(status='deferred', reason=str(exc))
                if isinstance(exc, MissingEmission):
                    record['missing_emitted_rows'] = exc.missing
                continue
            record.update(status='verified_registration_only', identity=identity, typed_rows=len(keys), **evidence)
            group = groups.setdefault(tuple(identity.values()), dict(identity=identity,banks=[],keys=set()))
            group['banks'].append(bank['id'])
            group['keys'].update(keys)
        if source._source_sha256(stream) != source.ROM_SHA256:
            raise ValueError('ROM changed during inspection')
    if source.sha256(manifest.read_bytes()) != before:
        raise ValueError('prepared manifest changed during inspection')
    return dict(schema='ivalice-legacy-overlay-registration-v1', policy=POLICY, execution='NOT_RUN', added_origins=0,
        preparation_sha256=before, rom_sha256=source.ROM_SHA256, header_sha256=source.sha256(header),
        overlay_table_sha256=hashes[0], fat_table_sha256=hashes[1],
        statuses=dict(Counter(r['status'] for r in records)), banks=records,
        by_identity=[dict(identity=g['identity'], banks=g['banks'], distinct_typed_rows=len(g['keys']),
                          registered_ranges=typed_ranges(g['keys'])) for g in groups.values()])


def registration_view(package, meta, rom, root):
    """Resolve only checked legacy registrations in an in-memory metadata view."""
    before = proof._file(package, 'preparation.json').read_bytes()
    if json.loads(before) != meta:
        raise ValueError('registration view requires the current prepared manifest')
    report = inspect(package, rom, root)
    if report['preparation_sha256'] != source.sha256(before):
        raise ValueError('legacy report belongs to another preparation')
    verified = {r['bank']:r for r in report['banks'] if r['status']=='verified_registration_only'}
    banks = []
    for bank in meta['extra_banks']:
        record = verified.get(bank['id'])
        if record is None:
            banks.append(bank)
            continue
        original = {k:bank[k] for k in LEGACY}
        if (original != {k:record['identity'][k] for k in LEGACY}
                or bank.get('root_evidence_kind') not in (None,'registration_only')):
            raise ValueError('legacy registration coordinates or origin changed')
        banks.append(dict(bank, overlay_table_index=record['identity']['overlay_table_index']))
    if proof._file(package, 'preparation.json').read_bytes() != before:
        raise ValueError('preparation changed while creating registration view')
    summary = {k:report[k] for k in ('policy','preparation_sha256','rom_sha256','header_sha256',
                                    'overlay_table_sha256','fat_table_sha256','statuses','banks')}
    return dict(meta, extra_banks=banks), summary


def validate_unchanged(package, summary):
    if source.sha256(proof._file(package,'preparation.json').read_bytes()) != summary['preparation_sha256']:
        raise ValueError('legacy registration manifest changed during inventory')
    if source.sha256(proof._file(package,'boot_header.bin').read_bytes()) != summary['header_sha256']:
        raise ValueError('legacy registration header changed during inventory')
    for record in summary['banks']:
        if record['status'] != 'verified_registration_only':
            continue
        name = record['bank']
        if source.sha256(proof._file(package,name+'.bin').read_bytes()) != record['identity']['overlay_sha256']:
            raise ValueError('legacy registration payload changed during inventory')
        for suffix, key in (('.toml','config_lf_sha256'),('.c','source_lf_sha256'),
                            ('_dispatch.c','dispatch_lf_sha256')):
            if source.sha256(proof._file(package,name+suffix).read_text().encode()) != record[key]:
                raise ValueError('legacy registration text changed during inventory')


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--rom', type=Path, default=source.OWNED_ROM)
    parser.add_argument('--private-root', type=Path, default=source.PRIVATE_ROOT)
    parser.add_argument('--bank', dest='bank_name')
    print(json.dumps(inspect(**vars(parser.parse_args(argv))), indent=2))


if __name__ == '__main__':
    main()
