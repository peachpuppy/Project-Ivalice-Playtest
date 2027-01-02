"""FFTA2 battle-map containers: ``map/rom/MapCtrl.bin`` and ``map/rom/MapData.dat``.

Plain-language summary
----------------------
Battle maps are stored in three ``.pak``-style archives inside pc.bin, each
listed by its own ``.idx`` (same member-list format as ``*_rom.idx``, see
``ffta2_pak.py``):

* ``map/rom/MapData.dat`` + ``MapData.idx``: one member per map (geometry,
  tiles, ...);
* ``map/rom/TexData.dat`` + ``TexData.idx``: textures, one member per map;
* ``map/rom/PlttData.dat`` + ``PlttData.idx``: palettes.

``map/rom/MapCtrl.bin`` ties them together (verified on the US cartridge:
89 records for 89 MapData/TexData members, and each record's texture size
equals its TexData member size)::

    "MapCtrl " (8 bytes), u32 version (0x100), u32 file size,
    u8 start of the records, u8 number of records, u16 0
    N x 20-byte record: u16 map_number (the NNNN of Map%04d), u8, u8,
                        u32 texture_bytes, u32 palette_bytes, 8 unknown bytes

Each MapData member is a chunk container (verified: all 89 members end
exactly after their last chunk)::

    "MapData " (8 bytes), u32 version (0x100), u32 member size,
    u8 start of the first chunk (32), u8 number of chunks, 14 zero bytes
    chunks: 4-character tag, u32 chunk size (including these 8 bytes), body
        PRTS  drawn parts: u16 count, u16 0, count x 60 bytes; the outermost
              corners of all parts are the camera limits (parse_parts)
        PANL  battle grid (see parse_panels)
        TEX   texture reference        PLTT  palette reference
        ANIM  moving parts, optional (parse_animations)
        BACK  backdrop numbers, not decoded
        CLIP  rectangles that drawn pictures are cut against (parse_clip)
    (the field meanings named here were read from the game's code on
    2026-12-21 and 2026-12-29; BACK is only named by its tag)

This module only splits and rejoins; it changes nothing by itself.
"""
from __future__ import annotations

import struct

CTRL_MAGIC = b"MapCtrl "
DATA_MAGIC = b"MapData "
CTRL_RECORD = 20


class MapFormatError(ValueError):
    pass


def parse_ctrl(data: bytes) -> dict:
    if data[:8] != CTRL_MAGIC or len(data) < 20:
        raise MapFormatError("not a MapCtrl file")
    version, size, unk = struct.unpack_from("<III", data, 8)
    if size != len(data) or (size - 20) % CTRL_RECORD:
        raise MapFormatError("MapCtrl size does not match its records")
    records = []
    for i in range((size - 20) // CTRL_RECORD):
        rec = data[20 + CTRL_RECORD * i:20 + CTRL_RECORD * (i + 1)]
        num, a, b, tex, pal = struct.unpack_from("<HBBII", rec, 0)
        records.append({"map_number": num, "b02": a, "b03": b, "texture_bytes": tex,
                        "palette_bytes": pal, "tail": rec[12:].hex()})
    return {"version": version, "unknown": unk, "records": records}


def build_ctrl(doc: dict) -> bytes:
    body = bytearray()
    for r in doc["records"]:
        body += struct.pack("<HBBII", r["map_number"], r["b02"], r["b03"], r["texture_bytes"],
                            r["palette_bytes"]) + bytes.fromhex(r["tail"])
    if len(doc["records"]) > 255:
        raise MapFormatError("the game keeps the number of maps in one byte")
    return CTRL_MAGIC + struct.pack("<III", doc["version"], 20 + len(body),
                                    _with_count(doc["unknown"], len(doc["records"]))) + bytes(body)


def _with_count(word: int, count: int) -> int:
    """The header word at +0x10 with its second byte (the count the game loops over) set."""
    return word & ~0xFF00 | count << 8


def parse_map(data: bytes) -> dict:
    if data[:8] != DATA_MAGIC or len(data) < 32:
        raise MapFormatError("not a MapData member")
    version, size, unk = struct.unpack_from("<III", data, 8)
    if size != len(data):
        raise MapFormatError("MapData size field does not match")
    chunks, p = [], 32
    while p < len(data):
        if p + 8 > len(data):
            raise MapFormatError("chunk header runs past the end at %#x" % p)
        tag = data[p:p + 4]
        n = struct.unpack_from("<I", data, p + 4)[0]
        if n < 8 or p + n > len(data):
            raise MapFormatError("bad chunk size at %#x" % p)
        chunks.append((tag.decode("ascii"), data[p + 8:p + n]))
        p += n
    return {"version": version, "unknown": unk, "reserved": data[20:32].hex(), "chunks": chunks}


# Panel flags the game tests, by bit (evidence in docs/MODDING_DATA_TABLES_01.md).
WATER, SLOPE, NO_PANEL = 1, 6, 31
CURSOR_SKIPS = (2, 3)


def parse_panels(panl: bytes) -> dict:
    """PANL chunk body: u8 width, u8 depth, u16 0, then width*depth 12-byte
    panel records, row by row: panel (x, y) is record y*width + x.

    +0 height   +1 lower height (one less than +0 exactly on water)
    +2 u16 edge bits   +4 u32 flags (bit 31 = no panel here)
    +8, +9 outline of the cursor square   +10 u16 0

    Until 2026-12-21 this function took +10 for the flags; that field is
    always 0, so a "no panel" test with it never failed."""
    w, d = panl[0], panl[1]
    if len(panl) != 4 + 12 * w * d:
        raise MapFormatError("PANL size does not match width x depth")
    panels = [panl[4 + 12 * i:16 + 12 * i] for i in range(w * d)]
    return {"width": w, "depth": d, "head": panl[:4].hex(),
            "panels": [{"height": p[0], "height_low": p[1], "edges": struct.unpack_from("<H", p, 2)[0],
                        "flags": struct.unpack_from("<I", p, 4)[0], "raw": p.hex()} for p in panels]}


def build_panels(doc: dict) -> bytes:
    out = bytearray(bytes.fromhex(doc["head"]))
    out[0], out[1] = doc["width"], doc["depth"]
    for p in doc["panels"]:
        rec = bytearray(bytes.fromhex(p["raw"]))
        struct.pack_into("<BBHI", rec, 0, p["height"], p["height_low"], p["edges"], p["flags"])
        out += rec
    return bytes(out)


def panel_at(doc: dict, x: int, y: int):
    """The panel at (x, y), or None outside the grid or where the map has none."""
    if not (0 <= x < doc["width"] and 0 <= y < doc["depth"]):
        return None
    p = doc["panels"][y * doc["width"] + x]
    return None if p["flags"] >> NO_PANEL & 1 else p


def parse_clip(clip: bytes) -> list:
    """CLIP chunk body: u8 count, 3 zero bytes, count x (left, top, right, bottom) as s16."""
    if len(clip) != 4 + 8 * clip[0]:
        raise MapFormatError("CLIP size does not match its count")
    return [struct.unpack_from("<4h", clip, 4 + 8 * i) for i in range(clip[0])]


def part_limits(prts: bytes) -> tuple:
    """(left, top, right, bottom) of all drawn parts, worked out as the game does for its camera."""
    count = struct.unpack_from("<H", prts, 0)[0]
    if len(prts) != 4 + 60 * count:
        raise MapFormatError("PRTS size does not match its count")
    at = lambda i, o: struct.unpack_from("<2h", prts, 4 + 60 * i + o)  # noqa: E731
    firsts, lasts = [at(i, 0) for i in range(count)], [at(i, 0x18) for i in range(count)]
    return (min([0x400] + [x for x, _ in firsts]), min([0x300] + [y for _, y in firsts]),
            max([0] + [x for x, _ in lasts]), max([0] + [y for _, y in lasts]))


PART_SIZE = 60
# Texture kinds as the DS numbers them: 1 and 6 can be partly see-through.
TEXTURE_KINDS = {1: "32 colours, 8 strengths", 2: "4 colours", 3: "16 colours", 4: "256 colours",
                 6: "8 colours, 32 strengths"}


def parse_parts(prts: bytes) -> list:
    """PRTS chunk body: every drawn part, a flat rectangle cut out of a texture.

    Four corners of 12 bytes (top left, bottom left, bottom right, top right), each with screen
    x, y, depth, texture x, y and 0. The bytes at +0x30, +0x36 and +0x38 are not understood."""
    part_limits(prts)       # refuses a wrong size
    parts = []
    for start in range(4, len(prts), PART_SIZE):
        left, top, depth, texture_x, texture_y = struct.unpack_from("<5h", prts, start)
        right, bottom = struct.unpack_from("<2h", prts, start + 0x18)
        texture, palette, strength, depth_rule = struct.unpack_from("<4B", prts, start + 0x32)
        parts.append({"left": left, "top": top, "right": right, "bottom": bottom, "depth": depth,
                      "texture_x": texture_x, "texture_y": texture_y, "texture": texture, "palette": palette,
                      "strength": strength, "depth_rule": depth_rule, "group": prts[start + 0x37]})
    return parts


def parse_textures(tex: bytes) -> list:
    """TEX chunk body: u32 count, u32 0, count x (u16 width, u16 height, u8 kind, 3 bytes, u32 start)."""
    count = struct.unpack_from("<I", tex, 0)[0]
    if len(tex) != 8 + 12 * count:
        raise MapFormatError("TEX size does not match its count")
    fields = [struct.unpack_from("<HHB3xI", tex, 8 + 12 * i) for i in range(count)]
    return [dict(zip(("width", "height", "kind", "start"), values)) for values in fields]


def parse_animations(anim: bytes) -> list:
    """ANIM chunk body: parts that change their place in the texture, frame by frame.

    u8 count, 3 bytes, count x u32 offset (from the chunk's tag, 8 bytes before the body). Each
    animation: u8 number, u8 frames, u16 pictures per frame, u16 pictures to wait first, u16 parts,
    u32 size of a part's record, u32 flags (1 = runs from the start, 2 = again and again), u32 start of the
    records; a record is a u32 part number and one texture x, y for each frame."""
    chunk_head = 8
    animations = []
    for i in range(anim[0]):
        start = struct.unpack_from("<I", anim, 4 + 4 * i)[0] - chunk_head
        number, frames, pictures, wait, count, size, flags, records = struct.unpack_from("<BBHHHIII", anim, start)
        if size != 4 + 4 * frames or start + records + count * size > len(anim):
            raise MapFormatError("animation %d does not fit" % i)
        parts = {}
        for k in range(count):
            at = start + records + k * size
            part = struct.unpack_from("<I", anim, at)[0]
            parts[part] = [struct.unpack_from("<2h", anim, at + 4 + 4 * frame) for frame in range(frames)]
        animations.append({"number": number, "pictures_per_frame": pictures, "wait_pictures": wait,
                           "runs_at_start": bool(flags & 1), "repeats": bool(flags & 2), "parts": parts})
    return animations


def build_map(doc: dict) -> bytes:
    body = b"".join(tag.encode("ascii") + struct.pack("<I", 8 + len(c)) + c for tag, c in doc["chunks"])
    head = DATA_MAGIC + struct.pack("<III", doc["version"], 32 + len(body),
                                   _with_count(doc["unknown"], len(doc["chunks"])))
    return head + bytes.fromhex(doc["reserved"]) + body

# ------------------------------------------------------------- inventory (read-only)
def inventory(ctrl: bytes, map_members) -> dict:
    """Counts for the modding catalogue (no map bytes): MapCtrl records, chunk tags per MapData
    member, battle-grid sizes, "no panel" tiles, and whether each part rebuilds byte-identically."""
    cdoc = parse_ctrl(ctrl)
    out = {"mapctrl_records": len(cdoc["records"]), "mapctrl_rebuild_identical": build_ctrl(cdoc) == ctrl,
           "maps": 0, "maps_rebuild_identical": 0, "panl_rebuild_identical": 0, "chunk_tags": {},
           "grid_sizes": {}, "no_panel_tiles": 0, "panel_tiles": 0,
           "water_tiles": 0, "water_tiles_one_lower": 0, "clip_rects": 0, "part_counts_ok": 0,
           "chunk_counts_ok": 0}
    for data in map_members:
        doc = parse_map(data)
        out["maps"] += 1
        out["maps_rebuild_identical"] += build_map(doc) == data
        out["chunk_counts_ok"] += doc["unknown"] >> 8 & 0xFF == len(doc["chunks"])
        for tag, body in doc["chunks"]:
            out["chunk_tags"][tag] = out["chunk_tags"].get(tag, 0) + 1
            if tag == "PANL":
                pd = parse_panels(body)
                out["panl_rebuild_identical"] += build_panels(pd) == body
                key = "%dx%d" % (pd["width"], pd["depth"])
                out["grid_sizes"][key] = out["grid_sizes"].get(key, 0) + 1
                out["panel_tiles"] += len(pd["panels"])
                out["no_panel_tiles"] += sum(1 for q in pd["panels"] if q["flags"] >> NO_PANEL & 1)
                wet = [q for q in pd["panels"] if q["flags"] >> WATER & 1]
                out["water_tiles"] += len(wet)
                out["water_tiles_one_lower"] += sum(1 for q in wet if q["height_low"] == q["height"] - 1)
            elif tag == "CLIP":
                out["clip_rects"] += len(parse_clip(body))
            elif tag == "PRTS":
                part_limits(body)
                out["part_counts_ok"] += 1
    return out


def main(argv=None) -> int:
    """python -B tools/ffta2_maps.py ROM.nds --inventory OUT.json  (output is private game data)"""
    import argparse
    import json
    import sys
    from pathlib import Path
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import ffta2_pak
    import ffta2_text
    ap = argparse.ArgumentParser(description="Read-only battle-map container inventory.")
    ap.add_argument("image")
    ap.add_argument("--inventory", required=True, help="JSON file to write (private folder)")
    args = ap.parse_args(argv)
    src, get = ffta2_text._open(args.image)
    try:
        pak = ffta2_pak.Pak.from_files(get("map/rom/MapData.idx"), get("map/rom/MapData.dat"))
        inv = inventory(get("map/rom/MapCtrl.bin"), [m.data for m in pak.members if not m.empty])
    finally:
        src.close()
    Path(args.inventory).write_text(json.dumps(inv, indent=1), encoding="utf-8")
    print("MapCtrl records %d (rebuild %s), maps %d, rebuilt identically %d, PANL rebuilt %d, chunk tags %s"
          % (inv["mapctrl_records"], inv["mapctrl_rebuild_identical"], inv["maps"],
             inv["maps_rebuild_identical"], inv["panl_rebuild_identical"], sorted(inv["chunk_tags"])))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
