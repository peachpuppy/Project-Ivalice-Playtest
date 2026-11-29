"""Verify a relocated cartridge file and change only its compiler-mirror path."""
import hashlib
import json
import os
from pathlib import Path, PureWindowsPath
import re


ROM_PATH_MIGRATION = 'verified_rom_path_v1'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def identity(info):
    return info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns


def verify_rom_source(prepared, meta, candidate):
    """Read only an explicitly supplied file, bound to this prepared cartridge."""
    card, boot = meta.get('card_source'), meta.get('boot_header')
    sha = meta.get('ROM_sha256')
    if (not isinstance(card, dict) or not isinstance(boot, dict)
            or not isinstance(sha, str) or not re.fullmatch(r'[0-9a-f]{64}', sha)
            or card.get('source_identity_record') != sha or boot.get('source_identity_record') != sha
            or card.get('read_only') is not True or card.get('compiled_code_source') is not False
            or not isinstance(card.get('source_file'), str)
            or card.get('source_file') != boot.get('source_file')
            or type(card.get('file_size')) is not int or not 0 < card['file_size'] <= 0x100000000):
        raise ValueError('existing read-only cartridge and boot-header identity required')
    header = prepared.get('boot_header.bin', b'')
    if (len(header) != 0x170 or boot.get('bytes') != len(header) or boot.get('source_offset') != 0
            or boot.get('sha256') != digest(header)):
        raise ValueError('prepared boot header differs from its recorded identity')
    expected = ('static const unsigned char boot_header[] = {' + ','.join(map(str, header)) + '};\n').encode()
    if prepared.get('boot_header.inc', b'').replace(b'\r\n', b'\n') != expected:
        raise ValueError('compiled boot header differs from the prepared bytes')
    path = Path(candidate).resolve(strict=True)
    if not path.is_file():
        raise ValueError('explicit cartridge source must be a regular file')
    before = identity(path.stat())
    if before[2] != card['file_size']:
        raise ValueError('relocated cartridge size differs')
    value = hashlib.sha256()
    total = 0
    with path.open('rb') as stream:
        if identity(os.fstat(stream.fileno())) != before or stream.read(len(header)) != header:
            raise ValueError('relocated cartridge header or file identity differs')
        stream.seek(0)
        while True:
            block = stream.read(1024 * 1024)
            if not block:
                break
            total += len(block)
            if total > card['file_size']:
                raise ValueError('relocated cartridge grew while checking')
            value.update(block)
        if identity(os.fstat(stream.fileno())) != before or identity(path.stat()) != before:
            raise ValueError('relocated cartridge changed while checking')
    if total != card['file_size'] or value.hexdigest() != sha:
        raise ValueError('relocated cartridge digest differs')
    return dict(source_file=path.as_posix(), original_source_file=card['source_file'],
                bytes=total, sha256=sha, header_sha256=digest(header), read_only=True)


def migrate_rom_binding(host, prepared, meta, candidate):
    record = verify_rom_source(prepared, meta, candidate)
    original = record['original_source_file']
    if re.match(r'^[A-Za-z]:[\\/]', original):
        original = PureWindowsPath(original).as_posix()
    elif not original.startswith('/'):
        raise ValueError('prepared cartridge path must be absolute')
    suffix = ',boot_header,sizeof(boot_header),%dull);' % record['bytes']
    old = ('DevRom* card_rom=dev_rom_open(' + json.dumps(original) + suffix).encode()
    # Match the complete original generated binding, not arbitrary path strings.
    if host.count(old) != 1 or host.count(b'dev_rom_open(') != 1:
        raise ValueError('one exact original generated cartridge binding required')
    new = ('DevRom* card_rom=dev_rom_open(' + json.dumps(record['source_file']) + suffix).encode()
    changed = host.replace(old, new, 1)
    record.update(migration=ROM_PATH_MIGRATION, path_changed=old != new,
                  original_binding_sha256=digest(old), compiled_binding_sha256=digest(new))
    return changed, record
