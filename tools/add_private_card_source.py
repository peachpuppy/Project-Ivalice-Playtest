"""Bind normal-mode read-only card data and matching boot identity in a fresh profile.

Never generate code from ROM data or execute the resulting profile.
"""
import argparse
from retain_private_dev_boot import DEFAULT_ROOT, activity
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import ivalice_paths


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
    if meta.get('card_source') or args.rom.resolve() != Path(meta['boot_header']['source_file']).resolve():
        raise ValueError('same owned ROM with prepared ordinary header required')
    header = (args.package / 'boot_header.bin').read_bytes()
    before = args.rom.stat()
    with args.rom.open('rb') as source:
        if source.read(len(header)) != header:
            raise ValueError('ROM header differs from prepared binding')
    after = args.rom.stat()
    if (before.st_size, before.st_mtime_ns, before.st_ino) != (after.st_size, after.st_mtime_ns, after.st_ino):
        raise ValueError('ROM identity changed during binding')
    capacity = 0x20000 << header[0x14]
    if not 0 < before.st_size <= capacity <= 0x100000000:
        raise ValueError('unsupported cartridge capacity or file size')
    chip_id = 0xc2 | ((max(1, capacity >> 20) - 1) << 8)
    boot = struct.pack('<IIHH', chip_id, chip_id, int.from_bytes(header[0x15e:0x160], 'little'),
                       int.from_bytes(header[0x6c:0x6e], 'little')) + b'\x01\x00'
    original = (args.package / 'private_main.c').read_bytes()
    host = original.decode('utf-8')
    for cpu, index in ((0, 1), (1, 2)):
        if not re.search(r'p\.copy_source_image\[%d\]=%d;' % (cpu, index), host):
            raise ValueError('existing initial CPU-only code-source selection required')
    host = host.replace('#include "boot_header.inc"', '#include "boot_header.inc"\n#include "card_boot.inc"\n#include "dev_rom.h"\n#include "dev_video.h"', 1)
    host, count = re.subn(r'(static const DevImageSegment images\[\]=\{)(.*?)(\};)',
                         lambda m: m[1] + m[2] + ',{0x023ff800,3,card_boot,12},{0x023ffc00,3,card_boot,12},{0x023ffc40,3,card_boot+12,2}' + m[3], host, count=1, flags=re.S)
    if count != 1 or host.count('dev_boot_run(&p,') != 1:
        raise ValueError('unexpected private host layout')
    # Use the existing run call boundary. The file callback is DATA only.
    binding = 'DevRom* card_rom=dev_rom_open(%s,boot_header,sizeof(boot_header),%dull);if(!card_rom)dev_fail("owned cartridge source binding failed");p.card_source=(DevCardSource){dev_rom_read,card_rom,%dull,%dull};' % (json.dumps(args.rom.resolve().as_posix()), before.st_size, before.st_size, capacity)
    host = host.replace('dev_boot_run(&p,', binding + 'dev_boot_run(&p,', 1)
    # Normal return cleanup; fatal exit still closes the read-only handle via OS.
    host = host.replace('dev_boot_shutdown();', 'dev_boot_shutdown();dev_rom_close(card_rom);')
    args.out.mkdir()
    for source in args.package.iterdir():
        if source.is_file() and (source.suffix in ('.c', '.h', '.inc', '.toml', '.bin') or source.name == 'profile.cmake'):
            shutil.copy2(source, args.out / source.name)
    (args.out / 'private_main.before-card.c.txt').write_bytes(original)
    (args.out / 'private_main.c').write_bytes(host.encode('utf-8'))
    (args.out / 'card_boot.bin').write_bytes(boot)
    (args.out / 'card_boot.inc').write_text('static const unsigned char card_boot[]={' + ','.join(map(str, boot)) + '};\n')
    meta['status'] = 'READ_ONLY_CARD_DATA_PREPARED_NOT_RUN'
    meta['card_source'] = dict(source_file=str(args.rom.resolve()), file_size=before.st_size, capacity=capacity,
                               source_identity_record=meta['ROM_sha256'], whole_rom_rehashed=False,
                               boot_data_sha256=hashlib.sha256(boot).hexdigest(), parent=str(args.package),
                               protocol='normal-postloader', identity='virtual-MROM-capacity-derived',
                               compiled_code_source=False, read_only=True, bios_or_firmware_input=False)
    (args.out / 'preparation.json').write_text(json.dumps(meta, indent=2))
    print('Private read-only card source and matching boot identity prepared; NOT RUN.')


if __name__ == '__main__':
    main()
