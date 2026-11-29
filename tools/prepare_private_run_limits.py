"""Prepare a fresh private package with native instruction, wall-clock and optional IPC limits."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil

from extend_private_resident_region import parent_files
from retain_private_dev_boot import DEFAULT_ROOT, activity, checked
from private_dev_host_compat import migrate_success_reporter

BOUNDS = {'instruction_limit': 64_000_000_000, 'wall_seconds': 7200}
IPC_EVENT_LIMIT_MAX = 100_000_000
COMMENTS_AND_STRINGS = re.compile(rb'//[^\r\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', re.S)


def change_limits(source, requested):
    # Mask non-code bytes at identical offsets, so replacements preserve
    # comments, strings, spacing and the parent's exact line endings.
    code = COMMENTS_AND_STRINGS.sub(lambda m: b' ' * len(m[0]), source)
    if not all(hook in code for hook in (b'private_bind_banks(&p);', b'private_release_banks();')):
        raise ValueError('prepared parent bank binding hooks required')
    prior, edits = {}, []
    bounds = dict(BOUNDS)
    if 'ipc_event_limit' in requested:
        bounds['ipc_event_limit'] = IPC_EVENT_LIMIT_MAX
    for name, maximum in bounds.items():
        value = requested[name]
        if type(value) is not int or not 1 <= value <= maximum:
            raise ValueError(f'{name} must be 1..{maximum}')
        # A second use of the field, including a compound assignment, makes
        # the known generated descriptor ambiguous. Reject before copying.
        field = rb'ipc\s*\.\s*event_limit' if name == 'ipc_event_limit' else name.encode()
        uses = list(re.finditer(rb'\bp\s*\.\s*' + field + rb'\b', code))
        if len(uses) != 1:
            raise ValueError('missing or ambiguous descriptor field ' + name)
        match = re.compile(rb'\s*=\s*([1-9][0-9]*)\s*;').match(code, uses[0].end())
        if not match or int(match[1]) > maximum:
            raise ValueError('invalid parent assignment for ' + name)
        prior[name] = int(match[1])
        edits.append((*match.span(1), str(value).encode()))
    if prior == requested:
        raise ValueError('requested limits are unchanged')
    for start, end, replacement in sorted(edits, reverse=True):
        source = source[:start] + replacement + source[end:]
    source = migrate_success_reporter(source)
    return source, prior


def prepare(args):
    root = checked(DEFAULT_ROOT)
    parent, out = checked(args.package, root), checked(args.out, root)
    if parent.parent != root or not parent.is_dir() or out.parent != root or out.exists():
        raise ValueError('prepared private parent and fresh sibling output required')
    manifest = checked(parent / 'preparation.json', root).read_bytes()
    meta = json.loads(manifest)
    if (not isinstance(meta, dict) or not isinstance(meta.get('images'), list) or len(meta['images']) != 2
            or not isinstance(meta.get('extra_banks'), list) or not isinstance(meta.get('status'), str)):
        raise ValueError('prepared CPU images, bank metadata and status required')
    for cpu, image in enumerate(meta['images']):
        if (not isinstance(image, dict) or image.get('cpu', cpu) != cpu or type(image.get('bytes')) is not int
                or image['bytes'] <= 0 or checked(parent / f'image{cpu}.bin', root).stat().st_size != image['bytes']):
            raise ValueError('prepared image identity or size differs')
    names = parent_files(meta) + ['profile.cmake', 'extra_banks.inc']
    for name in names:
        if not checked(parent / name, root).is_file():
            raise ValueError('missing prepared parent input ' + name)
    source = (parent / 'private_main.c').read_bytes()
    if not re.search(rb'(?m)^\s*#include "extra_banks\.inc"[ \t]*\r?$', source):
        raise ValueError('prepared parent bank include required')
    requested = dict(instruction_limit=args.instruction_limit, wall_seconds=args.wall_seconds)
    if getattr(args, 'ipc_event_limit', None) is not None:
        requested['ipc_event_limit'] = args.ipc_event_limit
    updated, prior = change_limits(source, requested)
    out.mkdir()
    for name in names:
        if name == 'private_main.c':
            (out / name).write_bytes(updated)
        else:
            shutil.copyfile(parent / name, out / name)
    meta.update(status='RUN_LIMITS_PREPARED_NOT_RUN', run_limits=dict(
        parent=str(parent), parent_preparation_sha256=hashlib.sha256(manifest).hexdigest(), prior=prior, new=requested))
    (out / 'preparation.json').write_text(json.dumps(meta, indent=2))
    ipc = f", {requested['ipc_event_limit']} IPC operations" if 'ipc_event_limit' in requested else ''
    print(f'Prepared native run limits of {args.instruction_limit} entries, {args.wall_seconds} seconds{ipc}. Compilation and execution pending.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--instruction-limit', type=int, default=2_000_000_000)
    parser.add_argument('--wall-seconds', type=int, default=360)
    parser.add_argument('--ipc-event-limit', type=int, help='set IPC operations to 1..12,000,000; omitted preserves the parent limit')
    args = parser.parse_args()
    with activity(DEFAULT_ROOT, 'prepare'):
        prepare(args)


if __name__ == '__main__':
    main()
