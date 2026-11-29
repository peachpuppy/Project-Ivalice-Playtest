"""Identify an uncompressed CPU0 overlay from metadata and a stopped live prefix.

Reads only the same owned ROM. Writes private coordinates/hashes, never guest
memory or an executable bank; execution still validates actual live bytes.
"""
import argparse
import json
import os
from pathlib import Path
import struct
from private_overlay_source import (PRIVATE_ROOT, OWNED_ROM, ROM_SHA256, observed_prefix,
                                    fnv32, read_exact, read_overlay, sha256, MAX_OVERLAY_BYTES)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('package', 'run', 'out'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    package, run, out = args.package.resolve(), args.run.resolve(), args.out.resolve()
    if package.parent != PRIVATE_ROOT.resolve() or run.parent != package or out.parent != package or out.exists():
        raise ValueError('private parent/run and fresh evidence file required')
    process = json.loads((run / 'process.json').read_text())
    meta = json.loads((package / 'preparation.json').read_text())
    if process.get('status') != 'RETURNED' or process.get('exit') != 86 or meta.get('ROM_sha256') != ROM_SHA256:
        raise ValueError('completed same-ROM native stop required')
    prefix = observed_prefix(package, run)
    header = (package / 'boot_header.bin').read_bytes()
    with OWNED_ROM.open('rb') as source:
        before = os.fstat(source.fileno());total = before.st_size
        if read_exact(source, 0, 0x170, total) != header:
            raise ValueError('owned-ROM header differs')
        fat_offset, fat_size, table_offset, table_size = struct.unpack_from('<4I', header, 0x48)
        if not fat_size or fat_size % 8 or fat_size > 1024*1024 or not table_size or table_size % 32 or table_size > 1024*1024:
            raise ValueError('bounded FAT/overlay metadata required')
        fat = read_exact(source, fat_offset, fat_size, total)
        table = read_exact(source, table_offset, table_size, total)
        found = []
        for index in range(table_size // 32):
            ident, base, size, bss, _, _, file_id, flags = struct.unpack_from('<8I', table, index*32)
            if flags or not 8 <= size <= MAX_OVERLAY_BYTES or file_id >= fat_size//8 or not base <= prefix['pc'] < prefix['pc']+prefix['size'] <= base+size:
                continue
            start, end = struct.unpack_from('<2I', fat, file_id*8)
            if end-start != size:
                continue
            raw = read_exact(source, start, size, total);offset = prefix['pc']-base
            window = raw[offset:offset+prefix['size']]
            if ([fnv32(window[:4]), fnv32(window[:8]), fnv32(window)] != prefix['hashes'] or
                ('matched_copy_sha256' in prefix and sha256(window) != prefix['matched_copy_sha256'])):
                continue
            found.append(dict(schema='ivalice-owned-rom-overlay-frontier-v1', cpu=0,
                              ROM_path=str(OWNED_ROM), ROM_sha256=ROM_SHA256, ROM_size=total,
                              header_sha256=sha256(header), overlay_table_sha256=sha256(table), fat_table_sha256=sha256(fat),
                              runtime_start=base, source_rom_offset=start, size=size, overlay_id=ident, file_id=file_id,
                              overlay_table_index=index, overlay_sha256=sha256(raw), observed_transform='identity_copy',
                              observation_kind='live_frontier_prefix', origin_run=str(run), frontier_prefix=prefix,
                              matched_window_runtime_start=prefix['pc'], matched_window_rom_start=start+offset,
                              matched_window_size=prefix['size'], matched_window_sha256=sha256(window),
                              matched_prefix_hashes=prefix['hashes'], matched_window_unique=True))
        if len(found) != 1:
            raise ValueError('live frontier does not uniquely identify a bounded uncompressed overlay')
        read_overlay(source, found[0], header, ROM_SHA256)
        after = os.fstat(source.fileno())
        if (before.st_size, before.st_mtime_ns, before.st_ino) != (after.st_size, after.st_mtime_ns, after.st_ino):
            raise ValueError('ROM changed during overlay identification')
    with out.open('x') as result:
        json.dump(found[0], result, indent=2)
    print('One bounded uncompressed overlay matches live prefix; source coordinates retained privately. NOT COMPILED/NOT RUN.')


if __name__ == '__main__':
    main()
