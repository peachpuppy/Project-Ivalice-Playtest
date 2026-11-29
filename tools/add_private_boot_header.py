"""Seed the normal DS cartridge-header RAM copy; never run original code.

Read only owned-ROM bytes0..16F. Keep original compiled code/images unchanged,
and make a fresh private profile containing ordinary shared-RAM initial data.
"""
import argparse
from retain_private_dev_boot import DEFAULT_ROOT, activity
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
from add_private_logo_reference import crc16
import ivalice_paths

HEADER_SIZE = 0x170
RAM_ADDRESS = 0x023ffe00
GUEST_ALIAS = 0x027ffe00


def validate_header(header, images, logo):
    if len(header) != HEADER_SIZE or len(images) < 2 or len(logo) != 156:
        raise ValueError('bounded header, two existing CPU images and logo binding required')
    if header[0x12] != 0:
        raise ValueError('this development profile supports an ordinary NDS header')
    if header[0xc0:0x15c] != logo:
        raise ValueError('header logo differs from existing owned-ROM reference')
    if crc16(header[0xc0:0x15c]) != int.from_bytes(header[0x15c:0x15e], 'little'):
        raise ValueError('header logo checksum mismatch')
    if crc16(header[:0x15e]) != int.from_bytes(header[0x15e:0x160], 'little'):
        raise ValueError('cartridge header checksum mismatch')
    for cpu, offset in enumerate((0x20, 0x30)):
        _, entry, load, size = struct.unpack_from('<4I', header, offset)
        image = images[cpu]
        if (entry, load, size) != (image['entry'], image['load'], image['bytes']):
            raise ValueError('header CPU metadata differs from prepared image binding')
    return header


def self_test():
    header = bytearray(HEADER_SIZE)
    images = [dict(entry=0x02008000, load=0x02000000, bytes=0x10000),
              dict(entry=0x02380001, load=0x02380000, bytes=0x2000)]
    for cpu, offset in enumerate((0x20, 0x30)):
        image = images[cpu]
        struct.pack_into('<4I', header, offset, 0x8000 + cpu * 0x10000, image['entry'], image['load'], image['bytes'])
    for i in range(156):
        header[0xc0 + i] = (i * 29 + 7) & 255
    logo = bytes(header[0xc0:0x15c])
    struct.pack_into('<H', header, 0x15c, crc16(logo))
    struct.pack_into('<H', header, 0x15e, crc16(header[:0x15e]))
    assert validate_header(bytes(header), images, logo) == bytes(header)
    bad = bytearray(header);bad[0x44] ^= 1
    for candidate, bound_logo in [(bad, logo), (header[:-1], logo), (header, bytes(156))]:
        try:
            validate_header(candidate, images, bound_logo)
        except ValueError:
            pass
        else:
            raise AssertionError('inconsistent authored input accepted')
    changed = [dict(images[0]), dict(images[1])];changed[0]['load'] += 4
    try:
        validate_header(header, changed, logo)
    except ValueError:
        pass
    else:
        raise AssertionError('different CPU image binding accepted')
    assert RAM_ADDRESS + HEADER_SIZE == 0x023fff70 and GUEST_ALIAS + HEADER_SIZE == 0x027fff70
    print('PASS: authored boot-header size/checksum/logo/CPU bindings and canonical/mirror bounds')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--self-test', action='store_true')
    for name in ('package', 'rom', 'out'):
        parser.add_argument('--' + name, type=Path)
    args = parser.parse_args()
    if args.self_test:
        self_test();return
    if any(getattr(args, key) is None for key in ('package', 'rom', 'out')):
        parser.error('--package, --rom and --out are required')
    with activity(DEFAULT_ROOT, 'prepare'):
        return prepare(args)


def prepare(args):
    root = ivalice_paths.DEVBOOT.resolve()
    if args.package.resolve().parent != root or args.out.resolve().parent != root or args.out.exists():
        raise ValueError('existing private parent and fresh private output required')
    meta = json.loads((args.package / 'preparation.json').read_text())
    if meta.get('boot_header') or not re.fullmatch(r'[0-9a-f]{64}', meta['ROM_sha256']):
        raise ValueError('original owned-ROM binding without a prior header copy required')
    if args.rom.resolve() != Path(meta['logo_reference']['source_file']).resolve():
        raise ValueError('same previously identified owned ROM required')
    with args.rom.open('rb') as source:
        before = os.fstat(source.fileno())
        header = source.read(HEADER_SIZE)
        after = os.fstat(source.fileno())
    if (before.st_size, before.st_mtime_ns, before.st_ino) != (after.st_size, after.st_mtime_ns, after.st_ino):
        raise ValueError('ROM identity changed during bounded read')
    validate_header(header, meta['images'], (args.package / 'logo_reference.bin').read_bytes())
    for offset in (0x40, 0x48):
        start, size = struct.unpack_from('<2I', header, offset)
        if not size or start + size > before.st_size:
            raise ValueError('filesystem metadata range is empty or outside the owned ROM')
    host_bytes = (args.package / 'private_main.c').read_bytes()
    host = host_bytes.decode('utf-8')
    if 'boot_header' in host or host.count('#include "image1.inc"') != 1:
        raise ValueError('unexpected prepared host layout')
    for cpu, index in ((0, 1), (1, 2)):
        if not re.search(r'p\.copy_source_image\[%d\]=%d;' % (cpu, index), host):
            raise ValueError('original CPU-only code-source selection required')
    host = host.replace('#include "image1.inc"', '#include "image1.inc"\n#include "boot_header.inc"', 1)
    host, count = re.subn(r'(static const DevImageSegment images\[\]=\{)(.*?)(\};)',
                         lambda m: m[1] + m[2] + ',{0x023ffe00,3,boot_header,sizeof(boot_header)}' + m[3], host, count=1, flags=re.S)
    if count != 1 or 'p.image_count=sizeof(images)/sizeof(images[0])' not in host:
        raise ValueError('prepared image array/count differs')
    # Diagnostic snapshots remain in their parent packages. Normal continuation
    # uses the same original code with tracing off, not altered pointer values.
    for field in ('memory_trace', 'memory_watch_kind', 'memory_watch_backing', 'memory_watch_offset', 'memory_watch_trigger', 'memory_watch_reads'):
        host = re.sub(r'p\.' + field + r'=(?:0x[0-9a-fA-F]+|[0-9]+)[uUlL]*;', 'p.' + field + '=0;', host)
    files = [f for f in args.package.iterdir() if f.is_file() and
             (f.suffix in ('.c', '.h', '.inc', '.toml', '.bin') or f.name == 'profile.cmake')]
    args.out.mkdir()
    for source in files:
        shutil.copy2(source, args.out / source.name)
    (args.out / 'private_main.before-boot-header.c.txt').write_bytes(host_bytes)
    (args.out / 'private_main.c').write_bytes(host.encode('utf-8'))
    (args.out / 'boot_header.bin').write_bytes(header)
    (args.out / 'boot_header.inc').write_text('static const unsigned char boot_header[] = {' + ','.join(map(str, header)) + '};\n')
    meta['status'] = 'BOOT_HEADER_RAM_DATA_PREPARED_NOT_RUN'
    meta['boot_header'] = dict(source_file=str(args.rom.resolve()), source_offset=0, bytes=len(header),
                               sha256=hashlib.sha256(header).hexdigest(), source_identity_record=meta['ROM_sha256'],
                               whole_rom_rehashed=False, canonical_address=RAM_ADDRESS, guest_alias=GUEST_ALIAS,
                               cpu_mask=3, ordinary_writable_ram=True, compiled_code_source=False,
                               bios_or_firmware_input=False, diagnostics_enabled=False, parent=str(args.package),
                               host_preimage_sha256=hashlib.sha256(host_bytes).hexdigest())
    (args.out / 'preparation.json').write_text(json.dumps(meta, indent=2))
    print('Private normal header RAM data prepared:368 bytes, shared canonical/mirror RAM; NOT RUN.')


if __name__ == '__main__':
    main()
