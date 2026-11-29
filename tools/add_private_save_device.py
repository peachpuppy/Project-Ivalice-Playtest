"""Enable a fresh virtual64KiB EEPROM in a new private development profile.

The supervisor supplies an exclusive per-run output file. No existing save or
ROM is modified, and native code/data images remain unchanged.
"""
import argparse
from retain_private_dev_boot import DEFAULT_ROOT, activity
import json
from pathlib import Path
import re
import shutil
import ivalice_paths


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    with activity(DEFAULT_ROOT, 'prepare'):
        return prepare(args)


def prepare(args):
    root = ivalice_paths.DEVBOOT.resolve()
    if args.package.resolve().parent != root or args.out.resolve().parent != root or args.out.exists():
        raise ValueError('existing private parent and fresh private output required')
    meta = json.loads((args.package / 'preparation.json').read_text())
    if meta.get('save_device') or not meta.get('card_source') or (args.package / 'boot_header.bin').read_bytes()[12:16] != b'A6FE':
        raise ValueError('same known cartridge profile without a save device required')
    before = (args.package / 'private_main.c').read_bytes()
    host = before.decode('utf-8')
    if 'dev_save_' in host or host.count('dev_boot_run(&p,') != 1:
        raise ValueError('unexpected private host layout')
    host = host.replace('#include "dev_rom.h"', '#include "dev_rom.h"\n#include "dev_save.h"', 1)
    binding = 'DevSave* private_save=dev_save_create_run();if(!private_save)dev_fail("fresh private save storage unavailable");p.card_backup=dev_save_interface(private_save);'
    host = host.replace('dev_boot_run(&p,', binding + 'dev_boot_run(&p,', 1)
    host = host.replace('dev_boot_shutdown();', 'dev_boot_shutdown();dev_save_destroy(private_save);', 1)
    for field in ('memory_trace', 'memory_watch_kind', 'memory_watch_backing', 'memory_watch_offset', 'memory_watch_trigger', 'memory_watch_reads'):
        host = re.sub(r'p\.' + field + r'=(?:0x[0-9a-fA-F]+|[0-9]+)[uUlL]*;', 'p.' + field + '=0;', host)
    args.out.mkdir()
    for source in args.package.iterdir():
        if source.is_file() and (source.suffix in ('.c', '.h', '.inc', '.toml', '.bin') or source.name == 'profile.cmake'):
            shutil.copy2(source, args.out / source.name)
    (args.out / 'private_main.before-save.c.txt').write_bytes(before)
    (args.out / 'private_main.c').write_bytes(host.encode('utf-8'))
    meta['status'] = 'FRESH_VIRTUAL_EEPROM_PREPARED_NOT_RUN'
    meta['save_device'] = dict(type='regular-EEPROM', bytes=65536, initial='erased-FF', page_bytes=128,
                               write_cycle='coarse1ms', existing_user_save_imported=False,
                               storage='exclusive per-run private save-memory.bin', parent=str(args.package))
    (args.out / 'preparation.json').write_text(json.dumps(meta, indent=2))
    print('Fresh private EEPROM profile prepared:64KiB, no user save imported; NOT RUN.')


if __name__ == '__main__':
    main()
