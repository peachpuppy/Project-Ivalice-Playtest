"""Make the widescreen viewer's private asset file on the player's own PC (pure Python, no extra packages).

Plain-language summary
----------------------
Some widescreen panels show things the game only keeps in memory for a moment: the names of the battle laws
("Forbidden: Ranged Weapons", "Privilege: Power+1") are loaded to draw the DS upper screen once and then freed. So the
viewer cannot read them later from the game's memory. This tool reads them from the player's own verified cartridge
dump instead and writes them to a small file next to the built game. The viewer loads that file (or the file named by
IVALICE_DEV_WIDE_ASSETS); without it the panels fall back to what they showed before.

Nothing taken from the game is stored in the repository or the download: only this code. The file it writes is
private game data: keep it out of git (build folders are already outside the repository).

Where the data is (verified on the US cartridge, sha256 below):
* master/pc.bin + master/pc.idx: the game's packed archive (tools/ffta2_pack.py).
* system/rom/JD_message_0.pak + system/rom/JD_message_rom_0.idx: the 55 English message groups (member list format:
  see the "_rom.idx" notes in read_members below). Group 14 = the Forbidden law names (72), group 15 = the Privilege
  names (65). The battle keeps the current law's numbers at 0x0212D9A6 (forbidden) and 0x0212D9A5 (privilege, 0 = none).
* menu/icon_rom/itemicon00.pak and itemicon01.pak: the item icons drawn in shops and on Unit Info, 256 each, 16x16
  pixels, 4 bits per pixel (one byte = two pixels, low half first), 128 bytes each. Item n uses icon n of the first
  sheet for n < 256 and icon n - 256 of the second otherwise (checked against the shop and Unit Info screens).
  menu/icon_rom/itemicon.plt: their three 16-colour palettes (DS BGR555; colour 0 is transparent).
* menu/nc_rom/us/nc.pak (stored uncompressed, 639616 bytes): the Unit Info page's sprites. The game loads 512
  sprite tiles (8x8, 4 bits per pixel) from offset 0x50DA0 and its 16 sprite palettes from 0x4EF2C into the upper
  screen's sprite memory unchanged (checked tile by tile against that memory on Luso's and Adelle's pages): the
  A/R/P ability tags (tiles 188/192/196), the EQUIPMENT and ABILITIES header lettering (35/39, 43/47), the empty
  slot disc (67) and the portrait silhouette (200), among others.
* menu/font/UseMoji_image.bin, UseMoji_table.bin, FontWidthTable.bin: the game's text font, as the Judge card
  draws its text (checked letter by letter against the DS law header). The table is the UTF-8 character list
  (after a byte-order mark: space, A-Z, a-z, accented letters, digits, marks, arrows); the width table is a u16
  count then one width byte per character; the image is a u16 count, one u32 offset per character, then for each
  character a 4-byte header (byte 1: top row in the 16-row cell in the high nibble) and one u32 per pixel row,
  2 bits per pixel from the low bits (1 outline, 2 shadow, 3 ink).
* The same nc.pak holds the Unit Info page's background layer (v0.4.3, owner: "add the decorations"): the big
  rings, the emblem disc behind the race head and the faint figure behind the stats. The game copies its 16 palettes
  from offset 283788, its tiles from 284336 (tile 0; the page's map uses tiles 0..1000) and its 32x32 map from 319216
  into the upper screen's background memory unchanged (checked byte for byte against that memory, Luso, jobsaccept
  frames 21330 and 21425; the map uses palette banks 3, 9, 10 and 12, the figure is bank 12).
  The figure is the MVP monument; the plate under it (26x8 at 98, 176) reads MVP. menu/nc_rom/es and menu/nc_rom/fr
  hold the same page in Spanish and French 32 bytes further on, with AS on the plate (v0.4.7).
* The same nc.pak holds the Judge (the knight beside the law on the upper screen): 20 sprite tiles (32x40) at
  offset 47892 and their 16-colour palette at 37676 (checked against the upper screen's sprite memory).
* JD_message_2 and JD_message_3 are the Spanish and French messages: the same groups and entry numbers (v0.4.7).
* Message group 18 (200 entries), entries 117..199: the game's equipment effect lines, e.g. "Absorb: (fire) Fire",
  "Immune: Stone", "Equip: Reraise once". An item's effect number (item record +0x12, 1..83; 0 = none) is line
  116 + number (Aegis Shield 52 = "Immune: Stone", as the shop's item text shows). The group is in memory in shops
  but not on the Unit Info menu, so the viewer takes it from this file.
* Strings stay in the game's own encoding (the viewer decodes them with the game's character list, including its
  inline icon codes such as CB 11 = the fire icon).

File format ("IVWA" version 1, little-endian):
  'IVWA', u16 version, u16 section count, then sections: 4-byte tag, u32 length, payload.
  'LAWF' / 'LAWP': u16 count, then count x (u16 length, bytes).
  'ICON': the two icon sheets as stored (65536 bytes). 'ICPL': the palettes as stored (96 bytes).
  'UIOB': the Unit Info page's 512 sprite tiles (16384 bytes). 'UIOP': its 16 sprite palettes (512 bytes).
  'UIBT' / 'UIBM' / 'UIBP' (optional, v0.4.3): the page's background tiles (1024 x 32 bytes), its 32x32 map (2048
  bytes, the game's 16-bit map entries) and its 16 palettes (512 bytes). Older files have none (no decorations).
  'WOOD' (optional, v0.4.11): 256 BGR555 colours followed by 256 x 192 palette indices, row by row.
  'EQFX': the 83 equipment effect lines, the same layout as 'LAWF'.
  'LAF2' / 'LAP2' / 'EQF2' / 'LBL2' (optional, v0.4.7): the same three lists in Spanish, and the law header's two
  labels; 'LAF3' / 'LAP3' / 'EQF3' / 'LBL3' in French. The digit is the game's own language number (RAM 0x02125A1E),
  which also numbers its message files. The labels are capitals in Windows-1252 bytes (the viewer's panel text). The
  viewer uses the lists of the language the game is in; a viewer or a file without them stays with the English ones.
  'MVP2' / 'MVP3' (optional, v0.4.7): the plate under the MVP monument in Spanish and French, 26x8 bytes, each a colour
  of 'UIBP'. The English one is part of 'UIBT' / 'UIBM'.
  'UIW2' / 'UIW3' (optional, v0.4.7): the page's two headings and the passive ability's badge in Spanish and French, 20
  sprite tiles (640 bytes) that take the places of the English ones, 35..50 and 196..199, in 'UIOB'.
  'WRD2' / 'WRD3' (optional, v0.4.7): the fixed words of the viewer's own pages in Spanish and French, the same layout
  as 'LAWF'. Each entry is u16 group, u16 number and the word in Windows-1252 bytes.
  'FNTI' / 'FNTC' / 'FNTW': the font image, character table and width table as stored.
  'JDGB' / 'JDGP': the Judge's 20 sprite tiles (640 bytes) and palette (32 bytes).
  'FACE': private Jobs portraits. Count, then origin x/y on the stock lower screen,
  width and height (all u16), the 256-colour palette and trimmed indexed pixels.

usage: python tools/make_widescreen_assets.py --rom ROM --out FILE
Exit codes: 0 written, 1 bad input (nothing written).
"""
import argparse
import hashlib
import os
from pathlib import Path
import struct
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import ffta2_pack  # noqa: E402

ROM_SHA256 = '3b5d469aae5d351de31a89cf2bf592c98cb5b68cb4efc30b34426a119fee2372'
MESSAGES = ('system/rom/JD_message_0.pak', 'system/rom/JD_message_rom_0.idx')
FORBIDDEN_GROUP, PRIVILEGE_GROUP = 14, 15
FORBIDDEN_COUNT, PRIVILEGE_COUNT = 72, 65
EFFECT_GROUP, EFFECT_GROUP_COUNT, EFFECT_FIRST, EFFECT_COUNT = 18, 200, 117, 83
# The other languages this US cartridge offers (Language in the title menu), by the game's own number.
LANGUAGES = {2: 'Spanish', 3: 'French'}
# The DS draws the header's two labels as pictures (menu/nc_rom/<language>/nc.pak, member 8). The same words are in the
# messages: 9/156 is the first label; 17/76 is the second in the plural (a final S more). Compared by eye, Dec 22.
LABEL_FORBIDDEN, LABEL_PRIVILEGES = (9, 156), (17, 76)
# The fixed words of the viewer's own pages: the group and number of each word that `places` in
# runtime/dev_game_words.hpp takes from the messages. tests/test_make_widescreen_assets_languages.py compares the two.
PAGE_WORD_PLACES = [
    *((7, number) for number in range(128, 138)),
    *((9, number) for number in (19, 27, 28, 29, 30, 32, 113, 125)),
    *((9, number) for number in range(129, 139)),
    *((9, number) for number in (151, 155, 158, 171, 183)),
    (16, 6), (17, 61),
    *((17, number) for number in range(71, 78)),
    (18, 14), (24, 0),
    *((24, number) for number in range(107, 111))]
PAGE_WORD_ROOM = 39  # letters: viewer_words::Store::cap without the closing zero
ICON_SHEETS = ('menu/icon_rom/itemicon00.pak', 'menu/icon_rom/itemicon01.pak')
ICON_PALETTES = 'menu/icon_rom/itemicon.plt'
ICON_SHEET_BYTES, ICON_PALETTE_BYTES = 256 * 128, 3 * 32
PAGE_ART = 'menu/nc_rom/us/nc.pak'
PAGE_ART_SIZE, PAGE_TILES_AT, PAGE_PALETTES_AT = 639616, 0x50DA0, 0x4EF2C
PAGE_TILE_BYTES, PAGE_PALETTE_BYTES = 512 * 32, 16 * 32
FONT_FILES = ('menu/font/UseMoji_image.bin', 'menu/font/UseMoji_table.bin', 'menu/font/FontWidthTable.bin')
JUDGE_TILES_AT, JUDGE_TILE_BYTES, JUDGE_PALETTE_AT = 47892, 20 * 32, 37676
PAGE_BG_PALETTES_AT, PAGE_BG_TILES_AT, PAGE_BG_MAP_AT = 283788, 284336, 319216
PAGE_BG_TILE_BYTES, PAGE_BG_MAP_BYTES, PAGE_BG_PALETTE_BYTES = 1024 * 32, 32 * 32 * 2, 16 * 32
# The page in the other languages: the file, and how much further on the same parts are than in PAGE_ART.
PAGE_ART_OTHER, PAGE_ART_SHIFT = {2: 'menu/nc_rom/es/nc.pak', 3: 'menu/nc_rom/fr/nc.pak'}, 32
MVP_PLATE = (98, 176, 26, 8)
# The page's words that are sprites: two headings of 8 tiles, then the passive ability's badge (4). For each language how
# much further on its sprite tiles are than in PAGE_ART, and the tiles themselves. French has them in another order.
PAGE_WORDS_US = [*range(35, 51), *range(196, 200)]
PAGE_WORDS = {2: (0x48, PAGE_WORDS_US), 3: (0xAC, [*range(7, 11), *range(3, 7), *range(51, 59), *range(196, 200)])}
# The game's character list starts with space, A-Z, a-z (codes 1..53).
HEAD = ' ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz'


def unlz10(blob):
    """The DS BIOS LZ77 format (type 0x10); data that is not LZ10 is returned unchanged."""
    if len(blob) < 5 or blob[0] != 0x10:
        return blob
    size = int.from_bytes(blob[1:4], 'little')
    out = bytearray()
    pos = 4
    while len(out) < size:
        flags = blob[pos]
        pos += 1
        for shift in range(7, -1, -1):
            if len(out) >= size:
                break
            if flags & (1 << shift):
                word = blob[pos] << 8 | blob[pos + 1]
                pos += 2
                distance = (word & 0xFFF) + 1
                for _ in range((word >> 12) + 3):
                    out.append(out[-distance])
            else:
                out.append(blob[pos])
                pos += 1
    return bytes(out[:size])


def member_bounds(index, offset):
    record = int.from_bytes(index[offset:offset + 6], 'little')
    kind = record & 7
    start = ((record >> 3) & 0xFFFFFF) * 4
    size = (record >> 27) * 4
    return kind, start, size


def read_members(pak, idx):
    """Members of a .pak: the _rom.idx is u32 0, then 6-byte records (bits 0-2 kind, 0 = present, 7 = end;
    bits 3-26 start / 4; bits 27-47 size / 4)."""
    members = []
    pos = 4
    while pos + 6 <= len(idx):
        kind, start, size = member_bounds(idx, pos)
        pos += 6
        if kind == 7:
            break
        members.append(unlz10(pak[start:start + size]) if kind == 0 else b'')
    return members


def group_strings(group):
    """A message group: u16 count, count x {u32 length, u32 offset, u16 flags}, strings (0-terminated)."""
    count = struct.unpack_from('<H', group, 0)[0]
    out = []
    for k in range(count):
        length, offset = struct.unpack_from('<II', group, 2 + 10 * k)
        raw = group[offset:offset + length]
        out.append(raw.split(b'\0', 1)[0])
    return out


def job_portraits(entry):
    """Assemble the face archive pieces at their original offsets and pixel size."""
    pak = entry('menu/face_rom/face.pak')
    index = entry('menu/face_rom/face_rom.idx')
    # Unlike the message archive, this index has an empty slot before its first face.
    portraits = {}
    for offset in range(4, len(index) - 5, 6):
        record = int.from_bytes(index[offset:offset + 6], 'little')
        kind = record & 7
        if kind == 7:
            continue
        if kind != 0:
            raise ValueError('unexpected portrait archive member kind')
        start, size = ((record >> 3) & 0xffffff) * 4, (record >> 27) * 4
        if size < 8 or start + size > len(pak):
            raise ValueError('portrait outside archive')
        face = pak[start:start + size]
        fmt, sw, sh, mode, pieces = struct.unpack_from('<HHHBB', face)
        data = 8 + 16 * pieces
        if fmt != 0x200 or mode != 2 or not pieces or data + sw * sh + 512 != len(face):
            raise ValueError('unexpected portrait format')
        source = list(struct.iter_unpack('<4H', face[8:8 + 8 * pieces]))
        target = list(struct.iter_unpack('<4H', face[8 + 8 * pieces:data]))
        width = max(x + w for x, up, w, h in target)
        height = max(up for x, up, w, h in target)
        if not (0 < width <= 256 and 0 < height <= 188):
            raise ValueError('unexpected portrait dimensions')
        pixels = bytearray(width * height)
        for (sx, sy, w, h), (x, up, tw, th) in zip(source, target):
            if (w, h) != (tw, th) or sx + w > sw or sy + h > sh or up < h:
                raise ValueError('invalid portrait piece')
            for row in range(h):
                src = data + (sy + row) * sw + sx
                dst = (height - up + row) * width + x
                for col, colour in enumerate(face[src:src + w]):
                    if colour:
                        pixels[dst + col] = colour
        used = [i for i, value in enumerate(pixels) if value]
        if not used:
            continue
        left, right = min(i % width for i in used), max(i % width for i in used) + 1
        top, bottom = used[0] // width, used[-1] // width + 1
        header = struct.pack('<4H', left, 188 - height + top, right - left, bottom - top)
        cropped = b''.join(pixels[y * width + left:y * width + right] for y in range(top, bottom))
        portraits[header + face[-512:] + cropped] = None
    if not portraits:
        raise ValueError('empty portrait archive')
    return struct.pack('<H', len(portraits)) + b''.join(portraits)


def encode(text):
    return bytes(HEAD.index(c) + 1 for c in text)


def optional(what, make):
    """A section the viewer can do without (v0.4 Unit Info page): None, with a note, when its checks fail,
    so the laws and item icons are still written."""
    try:
        return make()
    except (ValueError, IndexError, struct.error) as error:
        print('widescreen assets: %s left out (%s)' % (what, error), file=sys.stderr)
        return None


def effect_lines(groups):
    effect_group = group_strings(groups[EFFECT_GROUP])
    if len(effect_group) != EFFECT_GROUP_COUNT:
        raise ValueError('effect lines have an unexpected size')
    effects = effect_group[EFFECT_FIRST:EFFECT_FIRST + EFFECT_COUNT]
    # Checks: line 1 is an Absorb line, line 52 (the Aegis Shield's) is "Immune: Stone", line 64 is the Reraise line.
    if not effects[0].startswith(encode('Absorb')) or not (effects[51].startswith(encode('Immune')) and encode('Stone') in effects[51]) or \
            encode('Reraise') not in effects[63]:
        raise ValueError('effect lines do not hold the expected text')
    return effects


def panel_word(raw, table):
    """A plain message (no control codes) as text, by the game's character list (code 1 = first character)."""
    chars = table[3:].decode('utf-8')
    if not raw or any(b >= 0xC0 or not 1 <= b <= len(chars) for b in raw):
        raise ValueError('a label is not plain text')
    return ''.join(chars[b - 1] for b in raw)


def fixed_words(groups, table):
    """The words of PAGE_WORD_PLACES in one language, each behind its group and number. A picture of a button before a
    word, or of a coin beside it, is a control code of two bytes: the pages draw their own."""
    chars = table[3:].decode('utf-8')
    out = []
    for number, k in PAGE_WORD_PLACES:
        raw = group_strings(groups[number])[k]
        while raw and raw[0] >= 0xC0:
            raw = raw[2:]
        while len(raw) > 1 and raw[-2] >= 0xC0:
            raw = raw[:-2]
        if not raw or any(not 1 <= b <= len(chars) for b in raw):
            continue  # not a plain word: the viewer keeps its English one
        word = ''.join(chars[b - 1] for b in raw).rstrip(' ').encode('cp1252')
        if 0 < len(word) <= PAGE_WORD_ROOM:
            out.append(struct.pack('<HH', number, k) + word)
    if len(out) != len(PAGE_WORD_PLACES):
        print('widescreen assets: %d fixed words left out' % (len(PAGE_WORD_PLACES) - len(out)), file=sys.stderr)
    return out


def translated_lists(groups, table, forbidden, privilege, effects):
    """One other language's law lists, effect lines and header labels: the same entries as the English ones."""
    laws = group_strings(groups[FORBIDDEN_GROUP])
    grants = group_strings(groups[PRIVILEGE_GROUP])
    lines = group_strings(groups[EFFECT_GROUP])
    if len(laws) != FORBIDDEN_COUNT or len(grants) != PRIVILEGE_COUNT or len(lines) != EFFECT_GROUP_COUNT:
        raise ValueError('lists have unexpected sizes')
    lines = lines[EFFECT_FIRST:EFFECT_FIRST + EFFECT_COUNT]
    # Checks: no line is empty where the English one is not, and the lists are not the English ones again.
    for mine, english in ((laws, forbidden), (grants, privilege), (lines, effects or [])):
        if any(e and not m for m, e in zip(mine, english)) or mine == english:
            raise ValueError('lists do not hold the expected lines')
    labels = [panel_word(group_strings(groups[g])[k], table).upper() for g, k in (LABEL_FORBIDDEN, LABEL_PRIVILEGES)]
    if not labels[1].endswith('S'):
        raise ValueError('labels do not hold the expected words')
    labels[1] = labels[1][:-1]
    return laws, grants, lines, [label.encode('cp1252') for label in labels]


def unit_info_page_art(entry):
    art = entry(PAGE_ART)
    if len(art) != PAGE_ART_SIZE:
        raise ValueError('Unit Info page art has an unexpected size')
    page_tiles = art[PAGE_TILES_AT:PAGE_TILES_AT + PAGE_TILE_BYTES]
    page_palettes = art[PAGE_PALETTES_AT:PAGE_PALETTES_AT + PAGE_PALETTE_BYTES]
    # Checks: the A tag (tile 188) is drawn, and its palette (14) is mostly green (the tag's colour).
    tag_a = page_tiles[188 * 32:192 * 32]
    used = {(b >> s) & 15 for b in tag_a for s in (0, 4)} - {0}
    greens = sum(1 for v in used if (lambda c: ((c >> 5) & 31) > (c & 31))(struct.unpack_from('<H', page_palettes, 14 * 32 + 2 * v)[0]))
    if not any(tag_a) or greens * 2 < len(used):
        raise ValueError('Unit Info page art does not hold the expected pictures')
    return page_tiles, page_palettes


def map_member(entry, name, number):
    """Maps use the message index format. Each member is raw, even if its first colour starts with 10h."""
    base = 'map/rom/' + name
    index = entry(base + '.idx')
    header_bytes, record_bytes = 4, 6
    offset = header_bytes + number * record_bytes
    if offset + record_bytes > len(index):
        raise ValueError('missing map index record')
    kind, start, size = member_bounds(index, offset)
    archive = entry(base + '.dat')
    if kind != 0 or not size or start + size > len(archive):
        raise ValueError('invalid ' + name + ' member')
    return archive[start:start + size]


def menu_wood(entry):
    """Clan Home is map 6003. Its six rectangles meet behind the list, which the game adds separately."""
    # MapCtrl record 85. MapData and TexData use that record number; the palettes have their own index.
    map_number, palette_number = 85, 134
    layout = map_member(entry, 'MapData', map_number)
    texture = map_member(entry, 'TexData', map_number)
    palette = map_member(entry, 'PlttData', palette_number)
    if len(palette) != 256 * 2 or layout[:8] != b'MapData ':
        raise ValueError('unexpected Clan map or palette')
    # PRTS is the first chunk after the 32-byte map header. See ffta2_maps.parse_parts.
    parts, part_bytes = 32, 60
    tag, length, count = struct.unpack_from('<4sIH', layout, parts)
    if tag != b'PRTS' or count != 6 or length != 12 + count * part_bytes:
        raise ValueError('unexpected Clan map parts')
    return palette + wood_indices(layout[parts + 12:parts + length], texture)


def wood_indices(parts, texture):
    """Draw only the 256 x 192 viewport. The map extends 16 columns past its left edge."""
    width, height = 256, 192
    left, top = 400, 160  # the game centres the camera on map point (528, 256)
    stride = 256          # the map's TEX chunk: one 256-colour texture
    rows = [bytearray(width) for _ in range(height)]
    filled = [0] * height
    # Each part has four 12-byte corners then 12 bytes of drawing attributes.
    part_bytes = 60
    positions = range(0, len(parts), part_bytes)
    # The game stores the right edge second. Draw left to right so a gap or overlap is easy to spot.
    for start in sorted(positions, key=lambda offset: struct.unpack_from('<h', parts, offset)[0]):
        x, y, _, source_x, source_y = struct.unpack_from('<5h', parts, start)
        right, bottom = struct.unpack_from('<2h', parts, start + 24)
        source_x += max(left - x, 0)
        first = max(x - left, 0)
        last = right - left
        if not (0 <= first < last <= width and top <= y < bottom <= top + height):
            raise ValueError('unexpected Clan rectangle')
        last_row = source_y + bottom - y
        if not (0 <= source_x <= stride - (last - first) and 0 <= source_y < last_row <= len(texture) // stride):
            raise ValueError('Clan rectangle outside texture')
        for row in range(y - top, bottom - top):
            if filled[row] != first:
                raise ValueError('gap or overlap in Clan map')
            offset = source_y * stride + source_x
            rows[row][first:last] = texture[offset:offset + last - first]
            source_y += 1
            filled[row] = last
    if any(end != width for end in filled):
        raise ValueError('incomplete Clan map')
    return b''.join(rows)


def unit_info_background(entry):
    art = entry(PAGE_ART)
    if len(art) != PAGE_ART_SIZE:
        raise ValueError('Unit Info background has an unexpected size')
    tiles = art[PAGE_BG_TILES_AT:PAGE_BG_TILES_AT + PAGE_BG_TILE_BYTES]
    tile_map = art[PAGE_BG_MAP_AT:PAGE_BG_MAP_AT + PAGE_BG_MAP_BYTES]
    palettes = art[PAGE_BG_PALETTES_AT:PAGE_BG_PALETTES_AT + PAGE_BG_PALETTE_BYTES]
    # Checks: the visible 24 map rows use tiles 0..1000 and palette banks 3, 9, 10 and 12 only; the figure's
    # colour (bank 12, colour 12) is the page's dark blue 0x3D20; the emblem disc's fill (bank 10, colour 7) 0x55A0.
    entries = struct.unpack_from('<%dH' % (32 * 24), tile_map, 0)
    if any((e & 1023) > 1000 or (e >> 12) not in (3, 9, 10, 12) for e in entries):
        raise ValueError('Unit Info background map does not have the expected layout')
    colour = lambda bank, index: struct.unpack_from('<H', palettes, bank * 32 + index * 2)[0] & 0x7FFF
    if colour(12, 12) != 0x3D20 or colour(10, 7) != 0x55A0 or not any(tiles[48 * 32:49 * 32]):
        raise ValueError('Unit Info background does not hold the expected pictures')
    return tiles, tile_map, palettes


def mvp_plate(entry, number):
    """The plate under the MVP monument in language `number`: palette bank * 16 + colour for each of its pixels."""
    art, english = entry(PAGE_ART_OTHER[number]), entry(PAGE_ART)
    if not PAGE_ART_SIZE < len(art) < PAGE_ART_SIZE + 4096:
        raise ValueError('MVP plate: the page has an unexpected size')

    def pixel(page, shift, x, y):
        cell = struct.unpack_from('<H', page, PAGE_BG_MAP_AT + shift + 2 * (y // 8 * 32 + x // 8))[0]
        column, row = 7 - x % 8 if cell & 0x400 else x % 8, 7 - y % 8 if cell & 0x800 else y % 8
        pair = page[PAGE_BG_TILES_AT + shift + (cell & 1023) * 32 + row * 4 + column // 2]
        return (cell >> 12) * 16 + (pair >> 4 if column & 1 else pair & 15)

    left, top, width, height = MVP_PLATE
    places = [(left + x, top + y) for y in range(height) for x in range(width)]
    plate, other = ([pixel(page, shift, x, y) for x, y in places] for page, shift in
                    ((art, PAGE_ART_SHIFT), (english, 0)))
    # Checks: the English plate's rim and colours around other letters.
    rim = [i for i in range(len(places)) if i < width or i >= width * (height - 1) or i % width in (0, width - 1)]
    if set(plate) != set(other) or any(plate[i] != other[i] for i in rim) or plate == other:
        raise ValueError('MVP plate does not hold the expected picture')
    colours = [page[PAGE_BG_PALETTES_AT + shift + 2 * k:][:2] for page, shift in ((art, PAGE_ART_SHIFT), (english, 0))
               for k in sorted(set(plate))]
    if colours[:len(colours) // 2] != colours[len(colours) // 2:]:
        raise ValueError('MVP plate does not have the expected colours')
    return bytes(plate)


def page_words(entry, number):
    """The Unit Info page's headings and passive badge in language `number`: 20 tiles, for the English ones' places."""
    art, english = entry(PAGE_ART_OTHER[number]), entry(PAGE_ART)
    if not PAGE_ART_SIZE < len(art) < PAGE_ART_SIZE + 4096:
        raise ValueError('page words: the page has an unexpected size')
    shift, places = PAGE_WORDS[number]

    def tiles(page, first, ids):
        return [page[first + 32 * k:first + 32 * k + 32] for k in ids]

    def colours(part):
        return {k for tile in part for b in tile for k in (b & 15, b >> 4)}

    other, own = tiles(art, PAGE_TILES_AT + shift, places), tiles(english, PAGE_TILES_AT, PAGE_WORDS_US)
    # Checks: the A and R badges (188..195) stand where they must and are the English ones, the palettes too; and each
    # of the three pictures has the English one's colours but is another picture.
    badges = range(188, 196)
    if tiles(art, PAGE_TILES_AT + shift, badges) != tiles(english, PAGE_TILES_AT, badges) or \
            art[PAGE_PALETTES_AT + PAGE_ART_SHIFT:][:PAGE_PALETTE_BYTES] != english[PAGE_PALETTES_AT:][:PAGE_PALETTE_BYTES]:
        raise ValueError('page words: the page does not have the expected layout')
    for part in (slice(0, 8), slice(8, 16), slice(16, 20)):
        if colours(other[part]) != colours(own[part]) or other[part] == own[part]:
            raise ValueError('page words do not hold the expected pictures')
    return b''.join(other)


def font(entry):
    image, table, widths = (entry(name) for name in FONT_FILES)
    count = struct.unpack_from('<H', image, 0)[0]
    chars = table[3:].decode('utf-8') if table[:3] == bytes((0xEF, 0xBB, 0xBF)) else ''
    # Checks: 168 characters, the list starts with space and the alphabet, 'A' is 10 rows tall and 5 wide.
    if count != 168 or struct.unpack_from('<H', widths, 0)[0] != count or not chars.startswith(HEAD):
        raise ValueError('font does not have the expected layout')
    a = struct.unpack_from('<I', image, 2 + 4)[0]
    if image[a] != 4 + 4 * 10 or widths[2 + 1] != 5:
        raise ValueError('font does not hold the expected letters')
    return image, table, widths


def judge_art(entry):
    art = entry(PAGE_ART)
    if len(art) != PAGE_ART_SIZE:
        raise ValueError('Judge art has an unexpected size')
    tiles = art[JUDGE_TILES_AT:JUDGE_TILES_AT + JUDGE_TILE_BYTES]
    palette = art[JUDGE_PALETTE_AT:JUDGE_PALETTE_AT + 32]
    # Checks: the sword's tip (top tile row, column 3) is drawn; colour 2 is the palette's white.
    if not any(tiles[3 * 32:4 * 32]) or struct.unpack_from('<H', palette, 4)[0] & 0x7FFF != 0x77FF:
        raise ValueError('Judge art does not hold the expected picture')
    return tiles, palette


def build(rom_path):
    data = rom_path.read_bytes()
    if hashlib.sha256(data).hexdigest() != ROM_SHA256:
        raise ValueError('not the verified US cartridge dump (sha256 differs)')
    files, index, pack_file = ffta2_pack.open_pack(rom_path)
    pack = data[pack_file['rom_offset']:pack_file['rom_offset'] + pack_file['size']]

    def entry(name):
        e = index.lookup(name)
        if e is None:
            raise ValueError('archive entry not found: ' + name)
        return unlz10(pack[e.offset:e.offset + e.size])

    groups = read_members(entry(MESSAGES[0]), entry(MESSAGES[1]))
    forbidden = group_strings(groups[FORBIDDEN_GROUP])
    privilege = group_strings(groups[PRIVILEGE_GROUP])
    # Checks that these are the lists the battle's numbers point into.
    if len(forbidden) != FORBIDDEN_COUNT or len(privilege) != PRIVILEGE_COUNT:
        raise ValueError('law lists have unexpected sizes')
    if forbidden[10] != encode('Ranged Weapons') or forbidden[46] != encode('Debuffs') or \
            not privilege[1].startswith(encode('Power')):
        raise ValueError('law lists do not hold the expected names')
    effects = optional('equipment effect lines', lambda: effect_lines(groups))
    sheets = [entry(name) for name in ICON_SHEETS]
    palettes = entry(ICON_PALETTES)
    if any(len(sheet) != ICON_SHEET_BYTES for sheet in sheets) or len(palettes) != ICON_PALETTE_BYTES:
        raise ValueError('item icons have unexpected sizes')
    # Checks: every palette has the icons' white highlight (colour 3) and the Khukuri's icon (item 3) is drawn.
    if any(struct.unpack_from('<H', palettes, 32 * k + 6)[0] & 0x7FFF != 0x77FF for k in range(3)) or             not any(sheets[0][3 * 128:4 * 128]):
        raise ValueError('item icons do not hold the expected pictures')
    page_art = optional('Unit Info page art', lambda: unit_info_page_art(entry))
    font_files = optional('the game font', lambda: font(entry))
    judge = optional('Judge art', lambda: judge_art(entry))
    background = optional('Unit Info background', lambda: unit_info_background(entry))
    portraits = optional('Job portraits', lambda: job_portraits(entry))
    sections = []
    binary = [(b'ICON', sheets[0] + sheets[1]), (b'ICPL', palettes)]
    wood = optional('menu wood', lambda: menu_wood(entry))
    if wood:
        binary.append((b'WOOD', wood))
    if page_art:
        binary += [(b'UIOB', page_art[0]), (b'UIOP', page_art[1])]
        for number, name in sorted(LANGUAGES.items()):
            words = optional(name + ' page words', lambda: page_words(entry, number))
            if words:
                binary.append((b'UIW%d' % number, words))
    if background:
        binary += [(b'UIBT', background[0]), (b'UIBM', background[1]), (b'UIBP', background[2])]
        for number, name in sorted(LANGUAGES.items()):
            plate = optional(name + ' MVP plate', lambda: mvp_plate(entry, number))
            if plate:
                binary.append((b'MVP%d' % number, plate))
    if font_files:
        binary += [(b'FNTI', font_files[0]), (b'FNTC', font_files[1]), (b'FNTW', font_files[2])]
    if judge:
        binary += [(b'JDGB', judge[0]), (b'JDGP', judge[1])]
    if portraits:
        binary.append((b'FACE', portraits))
    for tag, body in binary:
        sections.append(tag + struct.pack('<I', len(body)) + body)
    lists = [(b'LAWF', forbidden), (b'LAWP', privilege)] + ([(b'EQFX', effects)] if effects else [])
    for number, name in sorted(LANGUAGES.items()):
        other = optional(name + ' lines', lambda: translated_lists(
            read_members(*(entry(part.replace('_0.', '_%d.' % number)) for part in MESSAGES)),
            entry(FONT_FILES[1]), forbidden, privilege, effects))
        if other:
            lists += [(tag + b'%d' % number, names) for tag, names in zip((b'LAF', b'LAP', b'EQF', b'LBL'), other)]
        words = optional(name + ' page words', lambda: fixed_words(
            read_members(*(entry(part.replace('_0.', '_%d.' % number)) for part in MESSAGES)), entry(FONT_FILES[1])))
        if words:
            lists.append((b'WRD%d' % number, words))
    for tag, names in lists:
        body = struct.pack('<H', len(names)) + b''.join(struct.pack('<H', len(n)) + n for n in names)
        sections.append(tag + struct.pack('<I', len(body)) + body)
    return b'IVWA' + struct.pack('<HH', 1, len(sections)) + b''.join(sections)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--rom', type=Path, required=True)
    ap.add_argument('--out', type=Path, required=True)
    a = ap.parse_args(argv)
    repo = HERE.parent
    out = a.out.resolve()
    if out == repo or repo in out.parents:
        print('--out must be outside the repository (game-derived files never go into git)', file=sys.stderr)
        return 1
    try:
        blob = build(a.rom.resolve())
    except (OSError, ValueError, IndexError, struct.error) as error:
        print('widescreen assets not written:', error, file=sys.stderr)
        return 1
    out.parent.mkdir(parents=True, exist_ok=True)
    tmp = out.with_suffix(out.suffix + '.tmp')
    tmp.write_bytes(blob)
    os.replace(tmp, out)
    print('widescreen assets written:', out, len(blob), 'bytes')
    return 0


if __name__ == '__main__':
    sys.exit(main())
