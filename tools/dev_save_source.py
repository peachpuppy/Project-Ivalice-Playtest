"""Read-only private EEPROM source snapshots for explicitly requested scratch runs."""
import hashlib
from pathlib import Path
from retain_private_dev_boot import checked

SIZE = 65536  # Declared dev_save virtual EEPROM; no format/device guessing.


def prepare_save_source(args, env, root):
    env.pop('IVALICE_DEV_SAVE_SOURCE', None)
    source = getattr(args, 'save_source', None)
    if source is None:
        return None, None
    if not args.save_scratch:
        raise ValueError('--save-source requires --save-scratch')
    root = checked(root)
    output = checked(args.out, root)
    if root not in output.parents or output.exists():
        raise ValueError('save source requires a fresh private output directory')
    source = checked(source, root)
    if root not in source.parents or not source.is_file():
        raise ValueError('save source must be a regular private file')
    with source.open('rb') as handle:
        data = handle.read(SIZE + 1)
    if len(data) != SIZE:
        raise ValueError('save source must contain exactly 65536 bytes')
    return {'path': str(source), 'bytes': SIZE,
            'sha256': hashlib.sha256(data).hexdigest(),
            'snapshot': 'save-source.bin', 'destination': 'save-memory.bin',
            'playable_save_verified': False}, data


def stage_save_source(output, env, data):
    if data is None:
        return
    snapshot = output / 'save-source.bin'
    with snapshot.open('xb') as handle:
        handle.write(data)
    env['IVALICE_DEV_SAVE_SOURCE'] = str(snapshot.resolve())
