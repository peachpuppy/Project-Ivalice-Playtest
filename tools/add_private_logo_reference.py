"""Expose only an owned DS header's 156-byte logo as CPU0 read-only data.

No BIOS file, executable mapping or other ROM source area is read. Output stays
in a fresh private development package; the original native handshake is kept.
"""
import argparse
from retain_private_dev_boot import DEFAULT_ROOT, activity
import hashlib
import json
from pathlib import Path
import re
import shutil
import ivalice_paths


def crc16(data):
    value = 0xffff
    for byte in data:
        value ^= byte
        for _ in range(8):
            value = (value >> 1) ^ (0xa001 if value & 1 else 0)
    return value


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('package', 'rom', 'out'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    with activity(DEFAULT_ROOT, 'prepare'):
        return prepare(args)


def prepare(args):
    root = ivalice_paths.DEVBOOT.resolve()
    if args.package.resolve().parent != root or args.out.resolve().parent != root or args.out.exists():
        raise ValueError('existing private parent and fresh private output required')
    meta = json.loads((args.package / 'preparation.json').read_text())
    if 'logo_reference' in meta:
        raise ValueError('logo reference already supplied')
    # The source identity claim remains the original preparation's ROM binding.
    # Deliberately do not reread/hash unrelated ROM regions here.
    if not re.fullmatch(r'[0-9a-f]{64}', meta['ROM_sha256']):
        raise ValueError('original ROM identity record required')
    with args.rom.open('rb') as source:
        source.seek(0xc0)
        header_range = source.read(0x9e)  # logo plus its two-byte header CRC
    logo = header_range[:0x9c]
    if len(header_range) != 0x9e or int.from_bytes(header_range[0x9c:], 'little') != 0xcf56 or crc16(logo) != 0xcf56:
        raise ValueError('documented DS header logo CRC mismatch')
    host = (args.package / 'private_main.c').read_text()
    if 'logo_reference' in host:
        raise ValueError('host already has logo data')
    host = host.replace('#include "image1.inc"', '#include "image1.inc"\n#include "logo_reference.inc"', 1)
    host, regions = re.subn(r'(static const DevRamRegion regions\[\]=\{)(.*?)(\};)',
                           lambda m: m[1] + m[2] + ',{0xffff0020,156,1,DEV_R}' + m[3], host, count=1, flags=re.S)
    host, images = re.subn(r'(static const DevImageSegment images\[\]=\{)(.*?)(\};)',
                          lambda m: m[1] + m[2] + ',{0xffff0020,1,logo_reference,sizeof(logo_reference)}' + m[3], host, count=1, flags=re.S)
    host, ram_count = re.subn(r'p\.ram_count=\d+', 'p.ram_count=sizeof(regions)/sizeof(regions[0])', host, count=1)
    host, image_count = re.subn(r'p\.image_count=\d+', 'p.image_count=sizeof(images)/sizeof(images[0])', host, count=1)
    if (regions, images, ram_count, image_count) != (1, 1, 1, 1) or '#include "logo_reference.inc"' not in host:
        raise ValueError('prepared host layout differs; no output created')
    files = ['image0.bin', 'image1.bin', 'image0.inc', 'image1.inc', 'cpu0_identity.c', 'cpu1_identity.c',
             'abi_globals.inc', 'authored_cpu0.c', 'authored_cpu0_dispatch.c', 'authored_cpu0.h',
             'authored_cpu1.c', 'authored_cpu1_dispatch.c', 'authored_cpu1.h', 'cpu0.toml', 'cpu1.toml', 'profile.cmake']
    for bank in meta.get('extra_banks', []):
        if not re.fullmatch(r'(?:wram|copy)_cpu[01]_\d+', bank['id']):
            raise ValueError('invalid native bank identifier')
        files.extend(bank['id'] + suffix for suffix in ('.bin', '.toml', '.c', '_dispatch.c', '.h', '_identity.c'))
    if meta.get('extra_banks'):
        files.append('extra_banks.inc')
    if not all((args.package / name).is_file() for name in files):
        raise ValueError('parent package is incomplete')
    args.out.mkdir()
    for name in files:
        shutil.copyfile(args.package / name, args.out / name)
    (args.out / 'logo_reference.bin').write_bytes(logo)
    (args.out / 'logo_reference.inc').write_text('static const unsigned char logo_reference[] = {' + ','.join(map(str, logo)) + '};\n')
    (args.out / 'private_main.c').write_text(host)
    meta['status'] = 'OWNED_HEADER_LOGO_ALIAS_GENERATED_NOT_RUN'
    meta['logo_reference'] = dict(source_file=str(args.rom.resolve()), source_offset=0xc0, bytes=len(logo),
                                  source_identity_record=meta['ROM_sha256'], whole_rom_rehashed=False,
                                  sha256=hashlib.sha256(logo).hexdigest(), header_crc16=0xcf56,
                                  cpu=0, address=0xffff0020, permissions='read-only, non-executable',
                                  bios_input=False, parent=str(args.package))
    (args.out / 'preparation.json').write_text(json.dumps(meta, indent=2))
    print('Private owned-header data alias prepared:156 bytes, CPU0 read-only/non-executable; NOT RUN.')


if __name__ == '__main__':
    main()
