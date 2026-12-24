"""Prepare private Clan preview text and title masks from a player's verified US dump."""
import argparse
import hashlib
import os
from pathlib import Path
import struct

from ffta2_pak import Pak, index_name
from ffta2_text import Charset, _open, parse_group
from make_widescreen_assets import FONT_FILES, ROM_SHA256

# The game's own language numbers: English, Spanish, French. The viewer finds a quest by the pixels of its title, so one
# file can hold all of them. No two quests of different languages have the same title and another text.
LANGUAGES = (0, 2, 3)
SPACE = 1
# Drawn as a space, but no line may end there (quest_glyph in runtime/dev_window_clan_quests.hpp). The game itself never
# uses this number for a character.
KEPT_SPACE = 0xff
# Stands where the game writes the clan's name (runtime/dev_clan_name.hpp puts it in). No character has this number
# either.
CLAN_NAME = 0xfe
CLAN_NAME_CODE = b'\xca\x01'  # the same in the game's own texts
# Bits of the first byte of an entry. A quest has neither PRIMER nor RUMOR, a notice has PRIMER alone.
PRIMER, INCOMPLETE, RUMOR = 1, 2, 4
# 3: with the number of each entry, its place in the game's text files (runtime/dev_quest_numbers.hpp)
# 4: with CLAN_NAME
VERSION = 4
CLOSING_MARKS = '!?:;.,)"\uff1e'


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


def closing_codes(charset):
    return bytes(code for code, char in charset.decode_map.items() if char in CLOSING_MARKS)


def keep_marks(body, closing):
    """French writes a space before "!", "?" and ":". Such a mark must not begin a line of its own."""
    out = bytearray(body)
    for i, code in enumerate(body):
        if code != SPACE:
            continue
        end = i + 1
        while end < len(body) and body[end] in closing:
            end += 1
        alone = end == len(body) or body[end] in (0, SPACE)
        if end > i + 1 and alone:
            out[i] = KEPT_SPACE
    return bytes(out)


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
        elif raw[i - 1:i + 1] == CLAN_NAME_CODE:
            i += 1
            out.append(CLAN_NAME)
        else:
            # parse_group strips the final NUL. C1 ends the message. The
            # optional C9:00 immediately before it follows quest signatures.
            complete = raw[i - 1:] in (b'\xc1', b'\xc9\x00\xc1')
            break
    return bytes(out).strip(b'\x00\x01'), complete


def language_records(read, language, image, widths, closing):
    """The entries of one language, and the width of its widest quest title."""
    def archive(name):
        base = 'system/rom/%s_%d' % (name, language)
        return Pak.from_files(read(index_name(base)), read(base + '.pak')).members

    names = archive('JD_message')
    records = []
    max_quest_width = 0
    for group, book, kind in ((6, 'JH_questtext', 0), (10, 'JH_freepapermes', PRIMER),
                              (8, 'JH_uwasatext', PRIMER | RUMOR)):
        titles = parse_group(names[group].data)['records']
        details = archive(book)
        if len(details) != len(titles):
            raise ValueError('title and detail tables do not agree')
        for number, (title, detail) in enumerate(zip(titles, details)):
            title = title['raw'] or b''
            key, width = title_key(title, image, widths)
            if not key or detail.empty:
                continue
            text = parse_group(detail.data[2:])['records']
            body, complete = paragraphs(text[0]['raw'] or b'') if text else (b'', True)
            body = keep_marks(body, closing)
            flags = kind | (0 if complete else INCOMPLETE)
            records.append(struct.pack('<BQHHH', flags, key, number, len(title), len(body)) + title + body)
            if kind == 0:
                max_quest_width = max(max_quest_width, width)
    return records, max_quest_width


def catalogue(read):
    """The whole file, and the width of the widest quest title. `read` returns a file of the cartridge by its name."""
    image, widths = read(FONT_FILES[0]), read(FONT_FILES[2])
    closing = closing_codes(Charset(read(FONT_FILES[1])))
    records = {}  # in order, and each one once: unused entries are the same in all languages
    max_quest_width = 0
    for language in LANGUAGES:
        entries, width = language_records(read, language, image, widths, closing)
        records.update(dict.fromkeys(entries))
        max_quest_width = max(max_quest_width, width)
    return b'IVQC' + struct.pack('<HH', VERSION, len(records)) + b''.join(records), max_quest_width


def build(rom):
    with rom.open('rb') as handle:
        digest = hashlib.sha256()
        for chunk in iter(lambda: handle.read(1024 * 1024), b''):
            digest.update(chunk)
    if digest.hexdigest() != ROM_SHA256:
        raise ValueError('unsupported game dump')
    source, read = _open(str(rom))
    try:
        return catalogue(read)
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
