"""Prepare private Clan preview text and title masks from a player's verified US dump."""
import argparse
import hashlib
import os
from pathlib import Path
import struct

from ffta2_pak import Pak, index_name
from ffta2_text import _open, parse_group
from make_widescreen_assets import FONT_FILES, ROM_SHA256


def title_key(title, image, widths):
    """Hash ink only. The selection slides horizontally, so trim blank columns."""
    pixels = set()
    advance = 0
    for code in title:
        if not 1 <= code < 192:
            return 0, 0
        pos = struct.unpack_from('<I', image, 2 + 4 * (code - 1))[0]
        length, top = image[pos], image[pos + 1] >> 4
        for row in range((length - 4) // 4):
            line = struct.unpack_from('<I', image, pos + 4 + row * 4)[0]
            for x in range(16):
                if (line >> (2 * x)) & 3 == 3:
                    pixels.add((advance + x, row + top))
        advance += widths[code + 1]
    if not pixels:
        return 0, 0
    first = min(x for x, y in pixels)
    last = max(x for x, y in pixels)
    key = 14695981039346656037
    for y in range(16):
        for x in range(first, last + 1):
            key = ((key ^ int((x, y) in pixels)) * 1099511628211) & 0xffffffffffffffff
    return key, advance


def paragraphs(raw):
    # Single line breaks reflow. Keep paragraph breaks and the client's signature.
    # Unknown inline substitutions end the excerpt: never guess a character or a value.
    out = bytearray()
    i = 0
    complete = True
    while i < len(raw):
        code = raw[i]
        i += 1
        if 0 < code < 192:
            out.append(code)
        elif code == 192 and i < len(raw) and raw[i] == 0:
            i += 1
            blank = raw[i:i+2] == b'\xc0\0'
            indent = raw[i:i+2] == b'\x01\x01'
            out.append(0 if blank or indent else 1)
            if blank:
                i += 2
        else:
            # parse_group strips the final NUL. C1 ends the message. The
            # optional C9:00 immediately before it follows quest signatures.
            complete = raw[i - 1:] in (b'\xc1', b'\xc9\x00\xc1')
            break
    return bytes(out).strip(b'\x00\x01'), complete


def build(rom):
    with rom.open('rb') as handle:
        digest = hashlib.sha256()
        for chunk in iter(lambda: handle.read(1024 * 1024), b''):
            digest.update(chunk)
    if digest.hexdigest() != ROM_SHA256:
        raise ValueError('unsupported game dump')
    source, read = _open(str(rom))
    try:
        def archive(name):
            base = 'system/rom/' + name + '_0'
            return Pak.from_files(read(index_name(base)), read(base + '.pak')).members

        names = archive('JD_message')
        image, widths = read(FONT_FILES[0]), read(FONT_FILES[2])
        records = []
        max_quest_width = 0
        for group, book, kind in ((6, 'JH_questtext', 0), (10, 'JH_freepapermes', 1),
                                  (8, 'JH_uwasatext', 1)):
            titles = parse_group(names[group].data)['records']
            details = archive(book)
            if len(details) != len(titles):
                raise ValueError('title and detail tables do not agree')
            for title, detail in zip(titles, details):
                title = title['raw'] or b''
                key, width = title_key(title, image, widths)
                if not key or detail.empty:
                    continue
                text = parse_group(detail.data[2:])['records']
                body, complete = paragraphs(text[0]['raw'] or b'') if text else (b'', True)
                flags = kind | (0 if complete else 2)
                records.append(struct.pack('<BQHH', flags, key, len(title), len(body)) + title + body)
                if kind == 0:
                    max_quest_width = max(max_quest_width, width)
        return b'IVQC' + struct.pack('<HH', 2, len(records)) + b''.join(records), max_quest_width
    finally:
        source.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--rom', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    out = args.out.resolve()
    if Path(__file__).resolve().parents[1] in (out,) + tuple(out.parents):
        parser.error('game-derived files belong outside the checkout')
    data, width = build(args.rom)
    out.parent.mkdir(parents=True, exist_ok=True)
    tmp = out.with_suffix('.tmp')
    tmp.write_bytes(data)
    os.replace(tmp, out)
    print('Clan preview catalogue ready. Widest quest title advance:', width, 'native pixels.')


if __name__ == '__main__':
    main()
