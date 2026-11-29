"""List every file inside a DS cartridge image (NitroFS).

Plain-language summary
----------------------
A DS cartridge is one big block of bytes. Near the start is a *header*
that says where everything else lives. Two tables describe the files:

* the **FNT** (File Name Table) holds the folder tree and the file names;
* the **FAT** (File Allocation Table) holds, for every file number, the
  byte range [start, end) where that file's bytes sit in the cartridge.

Files numbered below the FNT's first named file are *overlays*: extra
pieces of game code that the ARM9 or ARM7 CPU loads on demand. They are
listed in two overlay tables (ARM9 and ARM7) instead of the FNT.

This tool only reads. It never writes into the cartridge image, and it
prints only the *layout* (names, offsets, sizes, a format guess from the
first bytes). The listing of a real game still describes private data, so
save it in the private folder, never in the repository.

Usage::

    python -B tools/nitrofs_list.py ROM.nds                    # table to stdout
    python -B tools/nitrofs_list.py ROM.nds --json OUT.json    # full listing
    python -B tools/nitrofs_list.py ROM.nds --pages stderr.log [--pages more.log] --pages-json OUT.json

``--pages`` reads ``DEV_CARD_PAGE n=.. rom=.. dest=..`` lines logged by the
runtime (``IVALICE_DEV_CARD_PAGES=1``) and says which file each 512-byte
cartridge page belongs to.

Format reference (public, no game data): GBATEK "DS Cartridge Header" and
"DS Cartridge NitroROM and NitroARC File Systems".
"""
from __future__ import annotations

import argparse
import bisect
import json
import re
import struct
import sys
from pathlib import Path

HEADER_SIZE = 0x200
OVERLAY_ENTRY = 32
FAT_ENTRY = 8

# Header fields we use (offset, name). All are little-endian u32.
HEADER_FIELDS = {
    "arm9_rom_offset": 0x20, "arm9_entry": 0x24, "arm9_ram_address": 0x28, "arm9_size": 0x2C,
    "arm7_rom_offset": 0x30, "arm7_entry": 0x34, "arm7_ram_address": 0x38, "arm7_size": 0x3C,
    "fnt_offset": 0x40, "fnt_size": 0x44, "fat_offset": 0x48, "fat_size": 0x4C,
    "arm9_overlay_offset": 0x50, "arm9_overlay_size": 0x54,
    "arm7_overlay_offset": 0x58, "arm7_overlay_size": 0x5C,
    "banner_offset": 0x68, "used_rom_size": 0x80, "header_size": 0x84,
}

# First-bytes signatures. Nitro container formats store their 4-character
# tag *reversed* in the file ("RGCN" is an NCGR tile graphics file).
MAGIC = [
    (b"NARC", "NARC"),      # archive of more files (its own small FNT/FAT)
    (b"SDAT", "SDAT"),      # sound data archive
    (b"RGCN", "NCGR"),      # tile graphics
    (b"RLCN", "NCLR"),      # palette
    (b"RCSN", "NSCR"),      # screen (tile map)
    (b"RECN", "NCER"),      # sprite cells
    (b"RNAN", "NANR"),      # sprite animation
    (b"RCMN", "NMCR"),      # multi-cell
    (b"RNMN", "NMAR"),      # multi-cell animation
    (b"BMD0", "NSBMD"),     # 3D model
    (b"BTX0", "NSBTX"),     # 3D texture
    (b"BCA0", "NSBCA"),     # 3D skeletal animation
    (b"BTP0", "NSBTP"),     # 3D texture pattern animation
    (b"BTA0", "NSBTA"),     # 3D texture SRT animation
    (b"BMA0", "NSBMA"),     # 3D material animation
    (b"BVA0", "NSBVA"),     # 3D visibility animation
    (b"SSEQ", "SSEQ"), (b"SBNK", "SBNK"), (b"SWAR", "SWAR"), (b"STRM", "STRM"),
    (b"SWAV", "SWAV"), (b"SSAR", "SSAR"),
    (b"MESGbmg1", "BMG"),   # BMG message (text) file
    (b"RTFN", "NFTR"),      # font
    (b"RMDH", "MODS"),      # Mobiclip video ("MODS" files)
    (b"MODS", "MODS"),
    (b"\x89PNG", "PNG"),
    # Seen inside FFTA2's pc.bin (meaning inferred from file names only):
    (b"EFX0", "EFX"),       # effect files (*.efx, effect/...)
    (b"DSL\0", "DSL"),      # map texture / palette data (map/rom/...)
]


def u16(data, offset):
    return struct.unpack_from("<H", data, offset)[0]


def u32(data, offset):
    return struct.unpack_from("<I", data, offset)[0]


def guess_format(head: bytes, size: int) -> str:
    """Guess a file's format from its first bytes. Returns a short tag."""
    if size == 0:
        return "empty"
    for magic, name in MAGIC:
        if head.startswith(magic):
            return name
    if len(head) >= 4 and head[0] in (0x10, 0x11):
        # DS LZ77 (type 0x10) / LZ11 (0x11): byte 0 is the type,
        # bytes 1..3 the decompressed size. Only plausible sizes count.
        out = head[1] | head[2] << 8 | head[3] << 16
        if 0 < out <= 0x800000 and out >= size // 2:
            inner = guess_format(head[4:], size) if len(head) > 8 else "?"
            return "LZ%02X" % head[0] + ("(%s)" % inner if inner not in ("unknown", "?") else "")
    if len(head) >= 4 and head[0] == 0x40 and (head[1] | head[2] << 8 | head[3] << 16) > 0:
        return "HUFF?"
    if len(head) >= 4 and head[0] == 0x30:
        return "RLE?"
    return "unknown"


class Source:
    """Random-access reader over a file path or a bytes object."""

    def __init__(self, data_or_path):
        if isinstance(data_or_path, (bytes, bytearray, memoryview)):
            self._data = bytes(data_or_path)
            self._file = None
            self.size = len(self._data)
        else:
            self._data = None
            self._file = open(data_or_path, "rb")
            self._file.seek(0, 2)
            self.size = self._file.tell()

    def read(self, offset: int, size: int) -> bytes:
        if offset < 0 or size < 0 or offset > self.size:
            raise ValueError("read outside image: %#x+%#x" % (offset, size))
        size = min(size, self.size - offset)
        if self._data is not None:
            return self._data[offset:offset + size]
        self._file.seek(offset)
        return self._file.read(size)

    def close(self):
        if self._file:
            self._file.close()


def parse_header(header: bytes) -> dict:
    if len(header) < HEADER_SIZE:
        raise ValueError("image too small for a DS header")
    out = {name: u32(header, off) for name, off in HEADER_FIELDS.items()}
    out["title"] = header[0:12].rstrip(b"\0").decode("ascii", "replace")
    out["game_code"] = header[12:16].decode("ascii", "replace")
    out["capacity_bytes"] = 0x20000 << header[0x14] if header[0x14] < 16 else None
    return out


def parse_fat(fat: bytes) -> list:
    if len(fat) % FAT_ENTRY:
        raise ValueError("FAT size is not a multiple of 8")
    entries = []
    for i in range(len(fat) // FAT_ENTRY):
        start, end = struct.unpack_from("<II", fat, i * FAT_ENTRY)
        if end < start:
            raise ValueError("FAT entry %d ends before it starts" % i)
        entries.append((start, end))
    return entries


def parse_fnt(fnt: bytes) -> dict:
    """Return {file_id: path} and the folder list from a File Name Table.

    Main table: one 8-byte record per folder (folder 0 is the root):
    u32 offset of the folder's name list (from the FNT start), u16 id of the
    folder's first file, u16 parent folder id (for the root: folder count).
    Name list: a length/type byte, then the name. 0x01-0x7F = file with that
    name length; 0x81-0xFF = sub-folder (length - 0x80) followed by its u16
    id (0xF000 | index); 0x00 = end of list. Files in a folder get
    consecutive ids starting from the folder's first file id.
    """
    if len(fnt) < 8:
        raise ValueError("FNT too small")
    count = u16(fnt, 6)
    if count == 0 or count > 0x1000 or count * 8 > len(fnt):
        raise ValueError("FNT folder count %d is not plausible" % count)
    dirs = []
    for i in range(count):
        off, first, parent = struct.unpack_from("<IHH", fnt, i * 8)
        dirs.append({"offset": off, "first_file": first, "parent": parent})
    names = {}
    dir_names = {0: ""}
    dir_children = {}
    for i, d in enumerate(dirs):
        pos, fid = d["offset"], d["first_file"]
        children = []
        while True:
            if pos >= len(fnt):
                raise ValueError("FNT name list for folder %d runs past the table" % i)
            t = fnt[pos]
            pos += 1
            if t == 0:
                break
            n = t & 0x7F
            if n == 0:
                raise ValueError("reserved FNT type byte 0x80")
            name = fnt[pos:pos + n].decode("shift_jis", "replace")
            pos += n
            if t & 0x80:
                sub = u16(fnt, pos)
                pos += 2
                if sub & 0xF000 != 0xF000 or (sub & 0xFFF) >= count:
                    raise ValueError("bad sub-folder id %#x" % sub)
                children.append((sub & 0xFFF, name))
            else:
                names[fid] = (i, name)
                fid += 1
        dir_children[i] = children
    # Resolve folder paths breadth-first from the root.
    queue = [0]
    while queue:
        d = queue.pop(0)
        for sub, name in dir_children.get(d, []):
            if sub in dir_names:
                raise ValueError("folder %d reached twice" % sub)
            dir_names[sub] = (dir_names[d] + "/" + name) if dir_names[d] else name
            queue.append(sub)
    paths = {}
    for fid, (d, name) in names.items():
        prefix = dir_names.get(d)
        if prefix is None:
            raise ValueError("folder %d is not reachable from the root" % d)
        paths[fid] = (prefix + "/" + name) if prefix else name
    first_named = min(d["first_file"] for d in dirs)
    return {"paths": paths, "folders": [dir_names.get(i, "?") for i in range(count)],
            "first_named_file": first_named}


def parse_overlays(table: bytes, cpu: str) -> list:
    out = []
    for i in range(len(table) // OVERLAY_ENTRY):
        f = struct.unpack_from("<8I", table, i * OVERLAY_ENTRY)
        out.append({"cpu": cpu, "overlay_id": f[0], "ram_address": f[1], "ram_size": f[2],
                    "bss_size": f[3], "sinit_start": f[4], "sinit_end": f[5], "file_id": f[6],
                    "compressed_size": f[7] & 0xFFFFFF, "flags": f[7] >> 24})
    return out


def list_image(data_or_path, head_bytes: int = 16) -> dict:
    """Parse a cartridge image and return the full listing as a dict."""
    src = Source(data_or_path)
    try:
        h = parse_header(src.read(0, HEADER_SIZE))
        for key in ("fnt", "fat", "arm9_overlay", "arm7_overlay"):
            off, size = h[key + "_offset"], h[key + "_size"]
            if size and off + size > src.size:
                raise ValueError("%s [%#x, +%#x) is outside the image" % (key, off, size))
        fnt = parse_fnt(src.read(h["fnt_offset"], h["fnt_size"]))
        fat = parse_fat(src.read(h["fat_offset"], h["fat_size"]))
        overlays = (parse_overlays(src.read(h["arm9_overlay_offset"], h["arm9_overlay_size"]), "arm9") +
                    parse_overlays(src.read(h["arm7_overlay_offset"], h["arm7_overlay_size"]), "arm7"))
        by_overlay_file = {o["file_id"]: o for o in overlays}
        files = []
        for fid, (start, end) in enumerate(fat):
            size = end - start
            if start == end == 0:
                kind, path = "unused", None
            elif fid in fnt["paths"]:
                kind, path = "file", fnt["paths"][fid]
            elif fid in by_overlay_file:
                o = by_overlay_file[fid]
                kind, path = "overlay", "<%s overlay %d>" % (o["cpu"], o["overlay_id"])
            else:
                kind, path = "unnamed", None
            if end > src.size:
                raise ValueError("file %d [%#x, %#x) is outside the image" % (fid, start, end))
            head = src.read(start, min(size, head_bytes)) if size else b""
            entry = {"id": fid, "kind": kind, "path": path, "rom_offset": start, "size": size,
                     "format": guess_format(head, size) if kind in ("file", "unnamed") else kind}
            if kind == "overlay":
                o = by_overlay_file[fid]
                entry.update({"cpu": o["cpu"], "overlay_id": o["overlay_id"],
                              "ram_address": o["ram_address"],
                              "compressed": bool(o["flags"] & 1)})
            if kind == "file":
                entry["extension"] = Path(path).suffix.lower()
            files.append(entry)
        regions = [
            {"name": "header", "rom_offset": 0, "size": HEADER_SIZE},
            {"name": "arm9", "rom_offset": h["arm9_rom_offset"], "size": h["arm9_size"]},
            {"name": "arm7", "rom_offset": h["arm7_rom_offset"], "size": h["arm7_size"]},
            {"name": "fnt", "rom_offset": h["fnt_offset"], "size": h["fnt_size"]},
            {"name": "fat", "rom_offset": h["fat_offset"], "size": h["fat_size"]},
            {"name": "arm9_overlay_table", "rom_offset": h["arm9_overlay_offset"], "size": h["arm9_overlay_size"]},
            {"name": "arm7_overlay_table", "rom_offset": h["arm7_overlay_offset"], "size": h["arm7_overlay_size"]},
        ]
        if h["banner_offset"]:
            regions.append({"name": "banner", "rom_offset": h["banner_offset"], "size": 0x840})
        regions = [r for r in regions if r["size"]]
        return {"image_size": src.size, "header": h, "folders": fnt["folders"],
                "first_named_file": fnt["first_named_file"], "regions": regions,
                "overlays": overlays, "files": files, "summary": summarize(files)}
    finally:
        src.close()


def summarize(files: list) -> dict:
    formats, extensions, sizes = {}, {}, {}
    for f in files:
        formats[f["format"]] = formats.get(f["format"], 0) + 1
        sizes[f["format"]] = sizes.get(f["format"], 0) + f["size"]
        if f.get("extension") is not None:
            extensions[f["extension"]] = extensions.get(f["extension"], 0) + 1
    kinds = {}
    for f in files:
        kinds[f["kind"]] = kinds.get(f["kind"], 0) + 1
    return {"total": len(files), "kinds": kinds, "formats": formats, "bytes_by_format": sizes,
            "extensions": extensions}


# ----------------------------------------------------------------- card pages
PAGE_LINE = re.compile(r"DEV_CARD_PAGE n=(\d+) rom=([0-9a-fA-F]+) dest=([0-9a-fA-F]+) len=(\d+)")


def read_page_log(path) -> list:
    pages = []
    with open(path, "r", encoding="utf-8", errors="replace") as handle:
        for line in handle:
            m = PAGE_LINE.search(line)
            if m:
                pages.append({"n": int(m.group(1)), "rom": int(m.group(2), 16),
                              "dest": int(m.group(3), 16), "len": int(m.group(4))})
    return pages


class RangeIndex:
    """Find which listed file or region covers a cartridge byte offset."""

    def __init__(self, listing: dict):
        spans = []
        for f in listing["files"]:
            if f["size"]:
                label = f["path"] or ("<unnamed file %d>" % f["id"])
                spans.append((f["rom_offset"], f["rom_offset"] + f["size"], label, f["id"]))
        for r in listing["regions"]:
            spans.append((r["rom_offset"], r["rom_offset"] + r["size"], "<%s>" % r["name"], None))
        spans.sort()
        self.spans = spans
        self.starts = [s[0] for s in spans]

    def covering(self, start: int, end: int) -> list:
        """Every span that overlaps [start, end)."""
        out = []
        i = max(0, bisect.bisect_right(self.starts, start) - 1)
        # Back up over long spans that started earlier (regions may nest).
        while i > 0 and self.spans[i - 1][1] > start:
            i -= 1
        for s in self.spans[i:]:
            if s[0] >= end:
                break
            if s[1] > start:
                out.append(s)
        return out


def map_pages(listing: dict, page_logs: list) -> dict:
    index = RangeIndex(listing)
    result = {}
    for log in page_logs:
        pages = read_page_log(log)
        per_file = {}
        gaps = 0
        for p in pages:
            hits = index.covering(p["rom"], p["rom"] + p["len"])
            if not hits:
                gaps += 1
                hits = [(None, None, "<padding or unlisted>", None)]
            for s in hits:
                e = per_file.setdefault(s[2], {"path": s[2], "file_id": s[3], "pages": 0,
                                                "first_n": p["n"], "last_n": p["n"]})
                e["pages"] += 1
                e["last_n"] = p["n"]
        ordered = sorted(per_file.values(), key=lambda e: e["first_n"])
        result[str(log)] = {"pages": len(pages), "unlisted_pages": gaps, "files": ordered}
    return result


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("image", help="DS cartridge image (.nds)")
    ap.add_argument("--json", help="write the full listing here (use a private folder)")
    ap.add_argument("--pages", action="append", default=[], help="runtime stderr log with DEV_CARD_PAGE lines")
    ap.add_argument("--pages-json", help="write the page-to-file map here (use a private folder)")
    ap.add_argument("--quiet", action="store_true", help="print only the summary")
    args = ap.parse_args(argv)
    listing = list_image(args.image)
    if args.json:
        Path(args.json).write_text(json.dumps(listing, indent=1), encoding="utf-8")
    if not args.quiet:
        for f in listing["files"]:
            print("%5d %-8s %08x %9d %-10s %s" % (f["id"], f["kind"], f["rom_offset"], f["size"],
                                                  f["format"], f["path"] or ""))
    print(json.dumps(listing["summary"], indent=1))
    if args.pages:
        pages = map_pages(listing, args.pages)
        if args.pages_json:
            Path(args.pages_json).write_text(json.dumps(pages, indent=1), encoding="utf-8")
        for log, info in pages.items():
            print("%s: %d pages, %d outside any file" % (log, info["pages"], info["unlisted_pages"]))
            for e in info["files"]:
                print("  %6d pages  first n=%-6d %s" % (e["pages"], e["first_n"], e["path"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
