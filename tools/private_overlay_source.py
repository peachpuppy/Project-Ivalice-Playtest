"""Read one metadata-bound, uncompressed owned-ROM overlay for native preparation.

The returned bytes are a compiler input only. This module never constructs a
boot image, writes guest memory, runs the game, or supplies an interpreter.
"""
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import ivalice_paths

PRIVATE_ROOT = ivalice_paths.DEVBOOT
OWNED_ROM = ivalice_paths.ROM
ROM_SHA256 = '3b5d469aae5d351de31a89cf2bf592c98cb5b68cb4efc30b34426a119fee2372'
MAX_OVERLAY_BYTES = 73728  # 72 KiB main RAM; ITCM's complete extent remains <=32 KiB.
STOP = re.compile(r'DEV_BOOT_STOP reason=(?:missing native code|changed or unmapped compiled code|changed or unmapped native dependency) cpu=(\d+) pc=([0-9a-f]+) mode=(ARM|Thumb)')


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def fnv32(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return value


def frontier_prefix(stderr):
    stop = STOP.search(stderr)
    hashes = re.search(r'native copy prefix hashes=([0-9a-f]+),([0-9a-f]+),([0-9a-f]+)', stderr)
    extent = re.search(r'native copy mapping unresolved available=(\d+)', stderr)
    if not stop or int(stop[1]) != 0 or not hashes or not extent or not 8 <= int(extent[1]) <= 256:
        raise ValueError('bounded CPU0 live frontier prefix required')
    return dict(pc=int(stop[2], 16), thumb=int(stop[3] == 'Thumb'), size=int(extent[1]),
                hashes=[int(hashes[i], 16) for i in (1, 2, 3)])


def observed_prefix(package, run):
    """Reconstruct only the observed compiler-input bytes when a loader-image prefix matched."""
    stderr = (run / 'stderr.log').read_text()
    if 'native copy mapping unresolved available=' in stderr:
        return frontier_prefix(stderr)
    stop = STOP.search(stderr)
    copy = json.loads((run / 'native-copy.json').read_text())
    if not stop or int(stop[1]) != 0:
        raise ValueError('completed CPU0 frontier required for source observation')
    pc, thumb = int(stop[2], 16), int(stop[3] == 'Thumb')
    if (copy['cpu'], copy['pc'], copy['thumb'], copy['runtime_start']) != (0, pc, thumb, pc):
        raise ValueError('retained copy and stopped frontier differ')
    size = copy['size']
    image = json.loads((package / 'preparation.json').read_text())['images'][0]
    raw = (package / 'image0.bin').read_bytes()
    off = copy['source_start'] - image['load']
    if len(raw) != image['bytes'] or not 8 <= size <= 16384 or not 0 <= off <= len(raw)-size:
        raise ValueError('copy observation outside identified initial image')
    config = (package / 'cpu0.toml').read_text()
    if re.findall(r'(?m)^sha1="([0-9a-fA-F]{40})"$', config) != [hashlib.sha1(raw).hexdigest()]:
        raise ValueError('initial-image compiler identity differs')
    window = raw[off:off+min(256, size)]
    return dict(pc=pc, thumb=thumb, size=len(window), hashes=[fnv32(window[:4]),fnv32(window[:8]),fnv32(window)],
                matched_copy_sha256=sha256(window))


def read_exact(source, offset, size, total):
    if not isinstance(offset, int) or not isinstance(size, int) or offset < 0 or size <= 0 or offset + size > total:
        raise ValueError('overlay input range outside ROM')
    source.seek(offset)
    data = source.read(size)
    if len(data) != size:
        raise ValueError('short overlay input read')
    return data


def _source_sha256(source):
    source.seek(0)
    digest = hashlib.sha256()
    for block in iter(lambda: source.read(1024 * 1024), b''):
        digest.update(block)
    return digest.hexdigest()


def _read_overlay_tables(source, expected_header, expected_rom_sha):
    """Bind the complete source/header and read bounded FAT/ARM9 metadata once."""
    source.seek(0, 2)
    total = source.tell()
    if not 0x200 <= total <= 512 * 1024 * 1024:
        raise ValueError('ROM size outside bounded source range')
    if _source_sha256(source) != expected_rom_sha:
        raise ValueError('overlay ROM identity differs')
    header = read_exact(source, 0, 0x170, total)
    if len(expected_header) != 0x170 or header != expected_header:
        raise ValueError('overlay header binding differs')
    if header[0x12] != 0:
        raise ValueError('ordinary NDS CPU0 overlay required')
    fat_offset, fat_size, table_offset, table_size = struct.unpack_from('<4I', header, 0x48)
    if not fat_size or fat_size % 8 or fat_size > 1024 * 1024 or not table_size or table_size % 32 or table_size > 1024 * 1024:
        raise ValueError('invalid bounded overlay/FAT table sizes')
    table = read_exact(source, table_offset, table_size, total)
    fat = read_exact(source, fat_offset, fat_size, total)
    return total, header, table, fat


def _read_overlay_payload(source, total, header, table, fat, index, table_hashes=None):
    table_size, fat_size = len(table), len(fat)
    if not isinstance(index, int) or not 0 <= index < table_size // 32:
        raise ValueError('overlay table index outside header table')
    fields = struct.unpack_from('<8I', table, index * 32)
    overlay_id, address, size, bss, init_start, init_end, file_id, flags_size = fields
    if flags_size or not 8 <= size <= MAX_OVERLAY_BYTES:
        raise ValueError('only bounded uncompressed initialized overlays are supported')
    extent = size + bss
    itcm = 0x01000000 <= address < address + extent <= 0x02000000 and (address & 32767) + extent <= 32768
    main_ram = 0x02000000 <= address < address + extent <= 0x02400000
    if address & 3 or not (itcm or main_ram):
        raise ValueError('overlay initialized/BSS span outside bounded ITCM/main RAM')
    if file_id >= fat_size // 8:
        raise ValueError('overlay file index outside FAT')
    start, end = struct.unpack_from('<2I', fat, file_id * 8)
    if end - start != size:
        raise ValueError('overlay initialized size differs from FAT file size')
    raw = read_exact(source, start, size, total)
    for off in (0x20, 0x30):
        image_start, _, _, image_size = struct.unpack_from('<4I', header, off)
        if start < image_start + image_size and image_start < end:
            raise ValueError('overlay unexpectedly overlaps an initial CPU image')
    table_hashes = table_hashes or (sha256(table), sha256(fat))
    actual = dict(cpu=0, runtime_start=address, source_rom_offset=start, size=size,
                  overlay_id=overlay_id, file_id=file_id, overlay_table_index=index,
                  overlay_sha256=sha256(raw), overlay_table_sha256=table_hashes[0],
                  fat_table_sha256=table_hashes[1])
    return actual, raw, bss, init_start, init_end


def read_overlay(source, evidence, expected_header, expected_rom_sha):
    """Pure file-reader boundary, also tested with a completely authored ROM."""
    total, header, table, fat = _read_overlay_tables(source, expected_header, expected_rom_sha)
    if evidence.get('ROM_sha256') != expected_rom_sha or evidence.get('ROM_size') != total:
        raise ValueError('overlay ROM identity differs')
    if evidence.get('header_sha256') != sha256(header):
        raise ValueError('overlay header binding differs')
    if evidence.get('cpu') != 0:
        raise ValueError('ordinary NDS CPU0 overlay required')
    actual, raw, bss, _, _ = _read_overlay_payload(source, total, header, table, fat, evidence.get('overlay_table_index'))
    if any(evidence.get(key) != value for key, value in actual.items()):
        raise ValueError('overlay coordinates or table/content identity differs')
    start, address = actual['source_rom_offset'], actual['runtime_start']
    end = start + len(raw)
    window_start = evidence.get('matched_window_rom_start', -1)
    window_size = evidence.get('matched_window_size', 0)
    if not isinstance(window_start, int) or not isinstance(window_size, int) or not 8 <= window_size <= 4096 or not start <= window_start < window_start + window_size <= end:
        raise ValueError('observed overlay window outside source file')
    offset = window_start - start
    window = raw[offset:offset + window_size]
    if (evidence.get('observed_transform') != 'identity_copy' or
        evidence.get('matched_window_runtime_start') != address + offset or
        evidence.get('matched_window_sha256') != sha256(window) or not evidence.get('matched_window_unique')):
        raise ValueError('overlay identity-copy observation differs')
    if evidence.get('observation_kind') == 'live_frontier_prefix':
        if evidence.get('matched_prefix_hashes') != [fnv32(window[:4]), fnv32(window[:8]), fnv32(window)]:
            raise ValueError('live frontier prefix differs from ROM overlay')
    elif evidence.get('matched_card_words') != window_size // 4 or evidence.get('matched_itcm_writes') != window_size // 4:
        raise ValueError('direct card-to-ITCM observation differs')
    actual['bss_bytes'] = bss
    return actual, raw


def read_overlay_initializer_roots(source, expected_header, expected_rom_sha):
    """Report static candidate roots from bound uncompressed CPU0 overlays.

    No live observation is required or implied. Each root retains overlay table
    identity; matching addresses in different overlays are never merged. This
    does not decode instructions, admit compiler input, load or execute a bank.
    """
    total, header, table, fat = _read_overlay_tables(source, expected_header, expected_rom_sha)
    fat_start, _, table_start, _ = struct.unpack_from('<4I', header, 0x48)
    metadata = ((0, 0x170), (fat_start, fat_start+len(fat)), (table_start, table_start+len(table)))
    if any(lo < other_hi and other_lo < hi
           for index, (lo, hi) in enumerate(metadata) for other_lo, other_hi in metadata[index+1:]):
        raise ValueError('overlay/FAT metadata overlaps header or another table')
    report = dict(schema='ivalice-overlay-initializer-candidates-v1', cpu=0,
                  ROM_sha256=expected_rom_sha, header_sha256=sha256(header),
                  overlay_table_sha256=sha256(table), fat_table_sha256=sha256(fat),
                  overlays=[], roots=[])
    table_hashes = (report['overlay_table_sha256'], report['fat_table_sha256'])
    for index in range(len(table)//32):
        fields = struct.unpack_from('<8I', table, index*32)
        row = dict(overlay_table_index=index, overlay_id=fields[0], file_id=fields[6],
                   initializer_start=fields[4], initializer_end=fields[5])
        report['overlays'].append(row)
        try:
            identity, raw, _, begin, end = _read_overlay_payload(source, total, header, table, fat, index, table_hashes)
            row.update(identity)
            start = identity['source_rom_offset']
            if any(start < hi and lo < start+len(raw) for lo, hi in metadata):
                raise ValueError('overlay payload overlaps ROM metadata')
            base, limit = identity['runtime_start'], identity['runtime_start']+len(raw)
            if (begin, end) == (0, 0):
                row['status'] = 'no_initializer_array'
                continue
            if begin & 3 or end & 3 or not base <= begin <= end <= limit:
                raise ValueError('initializer array must be aligned and inside initialized overlay bytes')
            if begin == end:
                row['status'] = 'no_initializer_array'
                continue
            roots = {}
            row['rejected_slots'] = []
            for slot in range(begin, end, 4):
                pointer, = struct.unpack_from('<I', raw, slot-base)
                thumb = pointer & 1
                address, width = pointer & ~1, 2 if thumb else 4
                if address % width or not base <= address < address+width <= limit:
                    reason = 'unaligned or external target'
                elif address < end and begin < address+width:
                    reason = 'target overlaps initializer array'
                else:
                    key = (address, 'Thumb' if thumb else 'ARM')
                    if key not in roots:
                        roots[key] = dict(overlay_id=identity['overlay_id'], overlay_table_index=index,
                                          file_id=identity['file_id'], overlay_sha256=identity['overlay_sha256'],
                                          address=key[0], mode=key[1], initializer_slots=[])
                    roots[key]['initializer_slots'].append(slot)
                    continue
                row['rejected_slots'].append(dict(slot=slot, pointer=pointer, reason=reason))
            row['status'] = 'candidate_roots' if roots else 'no_local_roots'
            report['roots'].extend(roots.values())
        except ValueError as error:
            row.update(status='rejected', reason=str(error))
    if _source_sha256(source) != expected_rom_sha:
        raise ValueError('ROM changed while discovering initializer candidates')
    return report


def load_overlay(package, run, evidence_path):
    package, run, evidence_path = package.resolve(), run.resolve(), evidence_path.resolve()
    root = PRIVATE_ROOT.resolve()
    if package.parent != root or run.parent != package or evidence_path.parent.parent != root:
        raise ValueError('private overlay package/evidence paths required')
    evidence = json.loads(evidence_path.read_text())
    if evidence.get('schema') not in ('ivalice-owned-rom-overlay-evidence-v1', 'ivalice-owned-rom-overlay-frontier-v1'):
        raise ValueError('explicit direct overlay evidence required')
    if evidence.get('observation_kind') == 'live_frontier_prefix':
        origin = Path(evidence.get('origin_run', '')).resolve()
        if origin.parent.parent != root:
            raise ValueError('private frontier observation required')
        process_origin = json.loads((origin / 'process.json').read_text())
        prefix = observed_prefix(origin.parent, origin)
        if process_origin.get('status') != 'RETURNED' or process_origin.get('exit') != 86 or prefix != evidence.get('frontier_prefix'):
            raise ValueError('retained frontier observation differs')
        if (prefix['pc'] != evidence.get('matched_window_runtime_start') or prefix['size'] != evidence.get('matched_window_size') or
            prefix['hashes'] != evidence.get('matched_prefix_hashes') or
            ('matched_copy_sha256' in prefix and prefix['matched_copy_sha256'] != evidence.get('matched_window_sha256'))):
            raise ValueError('frontier observation coordinates differ')
    process = json.loads((run / 'process.json').read_text())
    stop = STOP.search((run / 'stderr.log').read_text())
    if process.get('status') != 'RETURNED' or process.get('exit') != 86 or not stop or int(stop[1]) != 0:
        raise ValueError('completed CPU0 native frontier required')
    meta = json.loads((package / 'preparation.json').read_text())
    if meta.get('ROM_sha256') != ROM_SHA256 or Path(evidence.get('ROM_path', '')).resolve() != OWNED_ROM.resolve():
        raise ValueError('same previously identified owned ROM required')
    with OWNED_ROM.open('rb') as source:
        before = os.fstat(source.fileno())
        coordinates, raw = read_overlay(source, evidence, (package / 'boot_header.bin').read_bytes(), ROM_SHA256)
        after = os.fstat(source.fileno())
        if (before.st_dev, before.st_ino, before.st_size, before.st_mtime_ns) != (after.st_dev, after.st_ino, after.st_size, after.st_mtime_ns):
            raise ValueError('ROM changed while reading overlay')
    pc, thumb = int(stop[2], 16), int(stop[3] == 'Thumb')
    if pc & (1 if thumb else 3) or not coordinates['runtime_start'] <= pc < pc + (2 if thumb else 4) <= coordinates['runtime_start'] + coordinates['size']:
        raise ValueError('current native frontier outside observed overlay mapping')
    coordinates.update(pc=pc, thumb=thumb, source_start=coordinates['source_rom_offset'],
                       source_kind='owned_rom_overlay', evidence=str(evidence_path))
    return coordinates, raw
