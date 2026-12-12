# SPDX-License-Identifier: GPL-3.0-or-later
"""Build a high-resolution sprite pack (.ivsp) for the internal render scale (runtime/dev_render_scale.hpp).

A pack replaces the battle/field sprite of one unit kind with hand-made art at an integer scale, only in the
scaled picture (IVALICE_DEV_RENDER_SCALE=2..4, IVALICE_DEV_SPRITE_PACK=<file>). The game's own picture, its
instructions and its saves are never affected.

Inputs (all supplied by the player; nothing from the game is stored in this repository):
  --rom       the player's own FFTA2 ROM (read only): the unit's 32 frames (char/rom/pak/UnitCg.pak, each 32x48
              A3I5 texels, LZ10 per frame) are hashed so the runtime can recognise them, and the unit's colours
              (char/rom/pak/UnitSst.pak: two 32-colour palettes, 0 = own side, 1 = enemy) are hashed so a pack
              can apply to one side only.
  --unit      UnitCg entry whose frames are matched (e.g. 38 = Viera Red Mage).
  --palette   0 or 1: only units drawn with that palette are replaced; omit for both sides.
  --manifest  the art's manifest.json ("scale", sets.battle.frames[i].file = one PNG per game frame, in game
              frame order, each 32*scale x 48*scale, transparent background).
The game draws each frame as two textures (rows 0-31 as 32x32, rows 32-47 as 32x16); the pack holds one entry
per part, so both halves are matched and replaced separately.

Usage: python make_sprite_pack.py --rom FFTA2.nds --unit 38 --palette 0 --manifest art/manifest.json --out pack.ivsp
Standard library only. The output contains the art (keep private art private) and hashes, never game data.
"""
import argparse
import json
import struct
import sys
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import ffta2_pack  # noqa: E402
import ffta2_pak  # noqa: E402


def fnv64(data, h=0xcbf29ce484222325):
    for b in data:
        h = ((h ^ b) * 0x100000001b3) & 0xffffffffffffffff
    return h


def unlz10(blob, pos=0):
    if blob[pos] != 0x10:
        raise ValueError('not LZ10')
    size = int.from_bytes(blob[pos + 1:pos + 4], 'little'); pos += 4
    out = bytearray()
    while len(out) < size:
        flags = blob[pos]; pos += 1
        for shift in range(7, -1, -1):
            if len(out) >= size:
                break
            if flags & (1 << shift):
                w = blob[pos] << 8 | blob[pos + 1]; pos += 2
                dist = (w & 0xfff) + 1
                for _ in range((w >> 12) + 3):
                    out.append(out[-dist])
            else:
                out.append(blob[pos]); pos += 1
    return bytes(out), pos


def read_png(path):
    """8-bit RGB/RGBA, non-interlaced PNG -> (w, h, rows of (r, g, b, a))."""
    d = Path(path).read_bytes()
    if d[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError('%s: not a PNG' % path)
    pos, idat, plte, trns = 8, b'', None, None
    while pos < len(d):
        n = struct.unpack('>I', d[pos:pos + 4])[0]; kind = d[pos + 4:pos + 8]; body = d[pos + 8:pos + 8 + n]
        if kind == b'IHDR':
            w, h, depth, ctype, _, _, interlace = struct.unpack('>IIBBBBB', body)
            if depth != 8 or interlace or ctype not in (2, 3, 6):
                raise ValueError('%s: only 8-bit RGB/RGBA/indexed non-interlaced PNGs' % path)
        elif kind == b'PLTE':
            plte = body
        elif kind == b'tRNS':
            trns = body
        elif kind == b'IDAT':
            idat += body
        pos += 12 + n
    bpp = {2: 3, 3: 1, 6: 4}[ctype]
    raw = zlib.decompress(idat); stride = w * bpp; prev = bytearray(stride); i = 0; rows = []
    for _ in range(h):
        f = raw[i]; line = bytearray(raw[i + 1:i + 1 + stride]); i += 1 + stride
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0; b = prev[x]; c = prev[x - bpp] if x >= bpp else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + b) & 255
            elif f == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c; pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        if ctype == 3:
            rows.append([tuple(plte[3 * v:3 * v + 3]) + ((trns[v] if trns and v < len(trns) else 255),) for v in line])
        else:
            rows.append([tuple(line[x:x + bpp]) + ((255,) if bpp == 3 else ()) for x in range(0, stride, bpp)])
        prev = line
    return w, h, rows


def ds_colour(r, g, b, a):
    """RGBA8 -> DS direct-colour texel: bit 15 opaque, BGR555 (binary alpha: the DS has no partial alpha here)."""
    if a < 128:
        return 0
    c5 = lambda v: (v * 31 + 127) // 255
    return 0x8000 | c5(r) | c5(g) << 5 | c5(b) << 10


def rom_unit(rom):
    data = Path(rom).read_bytes()
    _, index, pk = ffta2_pack.open_pack(rom)
    def entry(name):
        e = index.lookup(name)
        if e is None:
            raise KeyError(name)
        return data[pk['rom_offset'] + e.offset: pk['rom_offset'] + e.offset + e.size]
    def pak(base):
        return ffta2_pak.Pak.from_files(entry(ffta2_pak.index_name(base)), entry(base + '.pak'))
    return pak('char/rom/pak/UnitCg'), pak('char/rom/pak/UnitSst')


def unit_frames(cg, unit):
    d = cg.members[unit].data; pos = 0; out = []
    while pos < len(d) and d[pos] == 0x10:
        frame, end = unlz10(d, pos); pos = (end + 3) & ~3
        out.append(frame)
    return out


def unit_palettes(sst, unit):
    """The LZ10 block of 64-byte palettes whose colour 0 is the 0x4a33 placeholder."""
    d = sst.members[unit].data
    for s in range(len(d)):
        if d[s] != 0x10 or int.from_bytes(d[s + 1:s + 4], 'little') % 64:
            continue
        try:
            out, _ = unlz10(d, s)
        except (ValueError, IndexError):
            continue
        if len(out) >= 64 and out[:2] == b'\x33\x4a':
            return [out[i:i + 64] for i in range(0, len(out) - 63, 64)]
    raise ValueError('unit %d: palettes not found' % unit)


def build(rom, unit, palette, manifest_path):
    manifest = json.loads(Path(manifest_path).read_text())
    scale = int(manifest['scale'])
    if not 1 <= scale <= 4:
        raise ValueError('manifest scale must be 1..4')
    battle = manifest['sets']['battle']
    cg, sst = rom_unit(rom)
    frames = unit_frames(cg, unit)
    pal_hash = 0 if palette is None else fnv64(unit_palettes(sst, unit)[palette])
    entries, skipped = [], []
    for item in battle['frames']:
        i = int(item['index'])
        if i >= len(frames) or len(frames[i]) != 32 * 48:
            skipped.append(i)  # this unit has no such frame (another unit's art drawn in its place, for tests)
            continue
        w, h, rows = read_png(Path(manifest_path).parent / item['file'])
        if (w, h) != (32 * scale, 48 * scale):
            raise ValueError('%s: %dx%d, expected %dx%d' % (item['file'], w, h, 32 * scale, 48 * scale))
        for top, height in ((0, 32), (32, 16)):
            texels = frames[i][top * 32:(top + height) * 32]
            art = [ds_colour(*rows[y][x]) for y in range(top * scale, (top + height) * scale) for x in range(w)]
            entries.append((fnv64(texels), pal_hash, 32, height, scale, art))
    if skipped:
        print('note: unit %d has no 32x48 frame(s) %s; their art is not used' % (unit, skipped))
    return entries


def write(entries, out):
    blob = bytearray(b'IVSP' + struct.pack('<II', 1, len(entries)))
    for texels, pal, w, h, scale, art in entries:
        blob += struct.pack('<QQHHHH', texels, pal, w, h, scale, 0) + struct.pack('<%dH' % len(art), *art)
    Path(out).write_bytes(bytes(blob))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--rom', required=True)
    ap.add_argument('--unit', type=int, required=True)
    ap.add_argument('--palette', type=int, choices=(0, 1))
    ap.add_argument('--manifest', required=True)
    ap.add_argument('--out', required=True)
    a = ap.parse_args(argv)
    entries = build(a.rom, a.unit, a.palette, a.manifest)
    write(entries, a.out)
    print('wrote %s: %d entries (unit %d, palette %s, scale %d)' % (a.out, len(entries), a.unit,
          'any' if a.palette is None else a.palette, entries[0][4]))


if __name__ == '__main__':
    main()
