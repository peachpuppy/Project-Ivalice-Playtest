"""Look up a guest ARM9 instruction address or exact name in a private symbol map."""
import argparse
import json
from pathlib import Path
import re


class UnnamedAddress(ValueError):
    """The map has no match for this query."""


class OverlayIdentityRequired(ValueError):
    """The same range of guest addresses can hold different overlays."""


def valid_identifier(value):
    return isinstance(value, str) and re.fullmatch(r'[A-Za-z_][A-Za-z_0-9]*', value) is not None


def full_sha256(value):
    return isinstance(value, str) and re.fullmatch(r'[0-9a-fA-F]{64}', value) is not None


def lookup_field(records, symbol, query):
    """Resolve one named layout shared by the routines that use it."""
    layout_id = symbol.get('object_layout')
    if not valid_identifier(layout_id):
        raise ValueError('symbol has no reviewed object layout')
    layouts = [record['object_layout_definition'] for record in records
               if isinstance(record.get('object_layout_definition'), dict)
               and record['object_layout_definition'].get('name') == layout_id]
    if len(layouts) != 1:
        raise ValueError('object layout definition missing or ambiguous')
    layout = layouts[0]
    size = layout.get('size_bytes')
    fields = layout.get('fields')
    if type(size) is not int or not 0 < size <= 2**32 or not isinstance(fields, list):
        raise ValueError('invalid reviewed object layout')
    by_name, by_offset = {}, {}
    for field in fields:
        if not isinstance(field, dict):
            raise ValueError('invalid reviewed object field')
        name, offset, width = field.get('name'), field.get('offset'), field.get('width_bytes')
        if (not valid_identifier(name) or type(offset) is not int or type(width) is not int
                or not 0 <= offset < offset + width <= size or name in by_name or offset in by_offset):
            raise ValueError('invalid or duplicate reviewed object field')
        by_name[name] = by_offset[offset] = field
    if re.fullmatch(r'0[xX][0-9a-fA-F]+|[0-9]+', query):
        selected = by_offset.get(int(query, 16 if query.lower().startswith('0x') else 10))
    else:
        selected = by_name.get(query)
    if selected is None:
        raise ValueError('no reviewed field at that exact name or starting offset')
    return {'object_layout': layout_id, 'object_size_bytes': size, 'field': selected}


def lookup(records, name=None, pc=None, *, overlay_sha256=None, field=None):
    if overlay_sha256 is not None and not full_sha256(overlay_sha256):
        raise ValueError('overlay lookup requires a full 64-digit payload SHA-256')
    if not isinstance(records, list):
        raise ValueError('expected a list of ARM9 symbol records')
    matches = []
    payload_sizes = {}
    for index, record in enumerate(records):
        if (not isinstance(record, dict) or type(record.get('schema_version')) is not int
                or (record['schema_version'], record.get('module')) not in
                    ((1, 'main_arm9'), (2, 'arm9_overlay')) or record.get('mode') != 'arm'):
            raise ValueError(f'record {index} must be a version 1 main ARM9 or version 2 overlay ARM symbol')
        aliases = record.get('aliases', [])
        if (not valid_identifier(record.get('name')) or not isinstance(aliases, list)
                or not all(valid_identifier(alias) for alias in aliases)):
            raise ValueError(f'invalid name or aliases in record {index}')
        start, size = record.get('runtime_address'), record.get('size')
        if (type(start) is not int or type(size) is not int or start < 0 or size <= 0
                or start % 4 or size % 4 or start + size > 2**32):
            raise ValueError(f'invalid runtime range in record {index}')
        if record['module'] == 'arm9_overlay':
            base, length = record.get('overlay_runtime_start'), record.get('overlay_size')
            payload = record.get('overlay_sha256')
            if (type(record.get('overlay_id')) is not int or not 0 <= record['overlay_id'] < 2**32
                    or not full_sha256(payload) or not full_sha256(record.get('sha256'))
                    or type(base) is not int or type(length) is not int
                    or not 0 <= base < base + length <= 2**32 or base % 4
                    or not base <= start < start + size <= base + length):
                raise ValueError(f'invalid overlay identity or symbol extent in record {index}')
            if payload_sizes.setdefault(payload.lower(), length) != length:
                raise ValueError(f'inconsistent payload size for overlay SHA-256 in record {index}')
            if pc is not None and base <= pc < base + length and overlay_sha256 is None:
                raise OverlayIdentityRequired('PC in an overlay requires --overlay-sha256 with the full payload SHA-256')
            if overlay_sha256 is not None and payload.lower() != overlay_sha256.lower():
                continue
        elif overlay_sha256 is not None:
            continue
        if pc is None:
            if name == record['name'] or name in aliases:
                matches.append(record)
        elif start <= pc < start + size:
            matches.append(record)
    if not matches:
        raise UnnamedAddress('no matching symbol')
    if len(matches) != 1:
        raise ValueError(f'ambiguous lookup ({len(matches)} symbols)')
    record = matches[0]
    address = record['runtime_address'] if pc is None else pc
    result = {'runtime_pc': f'0x{address:08x}',
              'location': f"{record['name']}+0x{address - record['runtime_address']:x}"}
    if field is None:
        result['record'] = record
    else:
        result.update(lookup_field(records, record, field))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('map', type=Path, help='path to symbol-names-private.json')
    query = parser.add_mutually_exclusive_group(required=True)
    query.add_argument('--name', help='exact generated name or reviewed alias')
    query.add_argument('--pc', type=lambda value: int(value, 0), help='guest runtime PC in hex or decimal')
    query.add_argument('--run', type=Path, help='explain a completed native stop and its recent instructions')
    parser.add_argument('--overlay-evidence', type=Path, help='identify_private_overlay.py receipt for that stop')
    parser.add_argument('--overlay-sha256', help='full overlay payload SHA-256, required for overlay PCs')
    parser.add_argument('--field', help='look up a reviewed object field by name or starting byte offset')
    args = parser.parse_args()
    if args.overlay_evidence is not None and args.run is None:
        parser.error('--overlay-evidence requires --run')
    if args.run is not None and (args.overlay_sha256 is not None or args.field is not None):
        parser.error('--run uses the observed overlay receipt and does not take a field query')
    if args.pc is not None and (not 0 <= args.pc < 2**32 or args.pc % 4):
        parser.error('PC must be a word-aligned 32-bit guest ARM address')
    try:
        records = json.loads(args.map.read_bytes())
        if args.run is None:
            result = lookup(records, args.name, args.pc, overlay_sha256=args.overlay_sha256, field=args.field)
        else:
            from arm9_stop_report import explain
            result = explain(records, args.run, args.overlay_evidence)
    except (OSError, ValueError) as error:
        parser.exit(1, f'{parser.prog}: {error}\n')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
