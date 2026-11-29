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

    "MapCtrl " (8 bytes), u32 version (0x100), u32 file size, u32 unknown
    N x 20-byte record: u16 map_number (the NNNN of Map%04d), u8, u8,
                        u32 texture_bytes, u32 palette_bytes, 8 unknown bytes

Each MapData member is a chunk container (verified: all 89 members end
exactly after their last chunk)::

    "MapData " (8 bytes), u32 version (0x100), u32 member size, u32 unknown,
    12 zero bytes
    chunks: 4-character tag, u32 chunk size (including these 8 bytes), body
        PRTS  geometry parts           PANL  battle-grid panels (tiles)
        TEX   texture reference        PLTT  palette reference
        ANIM  animation (optional)     BACK  background
        CLIP  clipping/camera (optional)
    (chunk meanings are guesses from the tags; bodies are not decoded yet)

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
    return CTRL_MAGIC + struct.pack("<III", doc["version"], 20 + len(body), doc["unknown"]) + bytes(body)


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


def parse_panels(panl: bytes) -> dict:
    """PANL chunk body: u8 width, u8 depth, u16 0, then width*depth 12-byte
    panel records, row by row (verified on all 89 maps: the size is exactly
    4 + 12*width*depth). In each record bytes 0 and 1 look like the two
    corner heights (equal on flat panels), and bit 15 of the u16 at +10
    marks "no panel" (no battle unit or deploy tile was ever on one)."""
    w, d = panl[0], panl[1]
    if len(panl) != 4 + 12 * w * d:
        raise MapFormatError("PANL size does not match width x depth")
    panels = [panl[4 + 12 * i:16 + 12 * i] for i in range(w * d)]
    return {"width": w, "depth": d, "head": panl[:4].hex(),
            "panels": [{"height_a": p[0], "height_b": p[1], "flags": struct.unpack_from("<H", p, 10)[0],
                        "raw": p.hex()} for p in panels]}


def build_panels(doc: dict) -> bytes:
    out = bytearray(bytes.fromhex(doc["head"]))
    out[0], out[1] = doc["width"], doc["depth"]
    for p in doc["panels"]:
        rec = bytearray(bytes.fromhex(p["raw"]))
        rec[0], rec[1] = p["height_a"], p["height_b"]
        struct.pack_into("<H", rec, 10, p["flags"])
        out += rec
    return bytes(out)


def build_map(doc: dict) -> bytes:
    body = b"".join(tag.encode("ascii") + struct.pack("<I", 8 + len(c)) + c for tag, c in doc["chunks"])
    head = DATA_MAGIC + struct.pack("<III", doc["version"], 32 + len(body), doc["unknown"])
    return head + bytes.fromhex(doc["reserved"]) + body
