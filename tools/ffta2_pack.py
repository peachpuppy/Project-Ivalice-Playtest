"""Read and rebuild FFTA2's big packed archive: master/pc.idx + master/pc.bin.

Plain-language summary
----------------------
The cartridge's own file system (NitroFS) holds only 19 named files. Almost
all game data (maps, menus, battle scripts, text, sound, data tables) sits
inside one 86 MB file, ``master/pc.bin``. A small index, ``master/pc.idx``,
says where each inner file starts and how long it is. The game never stores
the inner files' *names*; it stores a 10-bit *hash* of each name (a number
computed from the letters) and looks the name up by recomputing the hash.

Index format (decoded from the game's lookup routine at ARM9 0x0201FA3C,
hash at 0x0201F590, open at 0x0201FC38; verified by the fact that the
decoded entries tile pc.bin exactly, with no gap and no overlap):

* u32 ``slot_count`` (1024), u32 zero.
* ``slot_count`` slots of 9 bytes, read as a 72-bit little-endian number:
  - bit 0: 0 = the slot holds one file directly, 1 = several names share
    this slot and a *collision list* elsewhere in pc.idx tells them apart;
  - bits 1-25: file offset in pc.bin, in 4-byte units (direct slot), or
    the byte position of the collision list inside pc.idx (shared slot);
  - bits 26-48: stored size in 4-byte units;
  - bits 49-63: unused by the game (kept as-is so a rebuild is identical);
  - bits 64-71: unpacked size in 4-byte units when compressed (0 = stored).
  An all-zero slot is empty.
* Collision list: u8 count, then ``count`` items. Item 0 is u32 offset;
  items 1.. are u32 offset, u32 stored size, u32 unpacked size (all in
  4-byte units); item 0 takes its sizes from the slot. Each item ends with
  (character, position) byte pairs and a 0 byte: the item matches a name
  when ``name[position] == character`` for every pair.

Name hash: ``h = name[0]; for c in name[1:]: h = h * 37 + c`` (32-bit,
signed bytes), slot = ``h & (slot_count - 1)``.

The tool only reads the cartridge image. Extracted data belongs in the
private folder, never in the repository.
"""
from __future__ import annotations

import argparse
import json
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import nitrofs_list  # noqa: E402

IDX_PATH = "master/pc.idx"
BIN_PATH = "master/pc.bin"


def name_hash(name: str, slots: int) -> int:
    raw = name.encode("ascii")
    h = raw[0] - 256 if raw[0] >= 128 else raw[0]
    for c in raw[1:]:
        h = (h * 37 + (c - 256 if c >= 128 else c)) & 0xFFFFFFFF
    return h & (slots - 1)


class Entry:
    __slots__ = ("offset", "size", "unpacked", "slot", "item", "conditions")

    def __init__(self, offset, size, unpacked, slot, item, conditions):
        self.offset, self.size, self.unpacked = offset, size, unpacked
        self.slot, self.item, self.conditions = slot, item, conditions

    def matches(self, name: str) -> bool:
        raw = name.encode("ascii")
        return all(pos < len(raw) and raw[pos] == ch for ch, pos in self.conditions)

    def as_dict(self):
        return {"offset": self.offset, "size": self.size, "unpacked": self.unpacked,
                "slot": self.slot, "item": self.item,
                "conditions": [[chr(c), p] for c, p in self.conditions]}


class PackIndex:
    """Parsed pc.idx. Offsets and sizes are in bytes (already times 4)."""

    def __init__(self, data: bytes):
        self.raw = bytes(data)
        self.slot_count, self.word1 = struct.unpack_from("<II", data, 0)
        if self.slot_count == 0 or self.slot_count & (self.slot_count - 1) or 8 + 9 * self.slot_count > len(data):
            raise ValueError("slot count %d is not a power of two that fits" % self.slot_count)
        self.slots = []      # per slot: None | ("direct", entry) | ("list", list_pos, pad_bits, [entries])
        self.entries = []
        for s in range(self.slot_count):
            v = int.from_bytes(data[8 + 9 * s:17 + 9 * s], "little")
            if v == 0:
                self.slots.append(None)
                continue
            a = (v >> 1) & 0x1FFFFFF
            size = (v >> 26) & 0x7FFFFF
            pad = (v >> 49) & 0x7FFF
            unpacked = (v >> 64) & 0xFF
            if not v & 1:
                e = Entry(a * 4, size * 4, unpacked * 4, s, 0, [])
                self.slots.append(("direct", e, pad))
                self.entries.append(e)
                continue
            p = a
            count = data[p]
            p += 1
            items = []
            for i in range(count):
                off = struct.unpack_from("<I", data, p)[0]
                p += 4
                if i:
                    isize, iunp = struct.unpack_from("<II", data, p)
                    p += 8
                else:
                    isize, iunp = size, unpacked
                conds = []
                while data[p]:
                    conds.append((data[p], data[p + 1]))
                    p += 2
                p += 1
                items.append(Entry(off * 4, isize * 4, iunp * 4, s, i, conds))
            self.slots.append(("list", a, pad, items, p))
            self.entries.extend(items)
        self.entries.sort(key=lambda e: (e.offset, e.size))

    def lookup(self, name: str):
        """The entry the game would open for ``name``, or None."""
        slot = self.slots[name_hash(name, self.slot_count)]
        if slot is None:
            return None
        if slot[0] == "direct":
            return slot[1]
        for e in slot[3]:
            if e.matches(name):
                return e
        return None

    def check_tiling(self, bin_size: int) -> list:
        """Problems with the layout (empty list = entries tile pc.bin exactly)."""
        problems, pos = [], 0
        for e in self.entries:
            if e.offset != pos:
                problems.append("gap or overlap before offset %#x" % e.offset)
            pos = e.offset + e.size
        if pos != bin_size:
            problems.append("entries end at %#x, pc.bin is %#x" % (pos, bin_size))
        return problems

    def build(self) -> bytes:
        """Re-encode the index from the parsed entries (offsets/sizes may change)."""
        out = bytearray(self.raw)
        head = bytearray(struct.pack("<II", self.slot_count, self.word1))
        slots = bytearray()
        for s, slot in enumerate(self.slots):
            if slot is None:
                slots += bytes(9)
                continue
            if slot[0] == "direct":
                e, pad = slot[1], slot[2]
                v = _pack_slot(0, e.offset, e.size, e.unpacked, pad)
            else:
                _, pos, pad, items, end = slot
                first = items[0]
                v = _pack_slot(1, pos * 4, first.size, first.unpacked, pad)
                body = bytearray([len(items)])
                for i, e in enumerate(items):
                    body += struct.pack("<I", _units(e.offset))
                    if i:
                        body += struct.pack("<II", _units(e.size), _units(e.unpacked))
                    for ch, p in e.conditions:
                        body += bytes([ch, p])
                    body += b"\0"
                if len(body) != end - pos:
                    raise ValueError("collision list for slot %d changed length" % s)
                out[pos:end] = body
            slots += v.to_bytes(9, "little")
        out[0:8] = head
        out[8:8 + len(slots)] = slots
        return bytes(out)


def _units(n: int) -> int:
    if n % 4:
        raise ValueError("value %#x is not a multiple of 4" % n)
    return n // 4


def _pack_slot(flag, a_bytes, size, unpacked, pad) -> int:
    a, sz, up = _units(a_bytes), _units(size), _units(unpacked)
    if a >= 1 << 25 or sz >= 1 << 23 or up >= 1 << 8:
        raise ValueError("value does not fit the 9-byte slot")
    return flag | a << 1 | sz << 26 | pad << 49 | up << 64


# ------------------------------------------------------------ name recovery
FORMAT = re.compile(r"%(\d*)\.?(\d*)([dxs])")


def strings_in(blob: bytes, minimum: int = 4) -> list:
    """Printable ASCII strings that look like inner file names."""
    out = []
    for m in re.finditer(rb"[\x21-\x7e]{%d,}" % minimum, blob):
        s = m.group().decode("ascii")
        if "/" in s and "." in s and not s.startswith("master/"):
            out.append(s)
    return out


def expand(pattern: str, words: list, limit: int = 10000) -> list:
    """Fill printf-style holes: %d/%x with 0..limit-1, %s with ``words``."""
    holes = list(FORMAT.finditer(pattern))
    if not holes:
        return [pattern]
    results = [""]
    pos = 0
    for h in holes:
        lit = pattern[pos:h.start()]
        width = int(h.group(2) or h.group(1) or 0)
        if h.group(3) == "s":
            fills = words
        else:
            fmt = "%0" + str(width) + h.group(3) if width else "%" + h.group(3)
            fills = [fmt % i for i in range(limit)]
        results = [r + lit + f for r in results for f in fills]
        if len(results) > 2_000_000:
            raise ValueError("pattern %r expands too far" % pattern)
        pos = h.end()
    return [r + pattern[pos:] for r in results]


def resolve_names(index: PackIndex, candidates) -> dict:
    """Map entry offset -> list of candidate names the game would open there.

    A name is *certain* for a shared slot only up to its one-letter test and
    for a direct slot only up to the 10-bit hash, so a candidate that comes
    from a format pattern can be a false match. Literal names from code are
    much more trustworthy; the caller records which kind each one is.
    """
    found = {}
    for name, origin in candidates:
        try:
            e = index.lookup(name)
        except UnicodeEncodeError:
            continue
        if e is not None:
            found.setdefault(e.offset, []).append((name, origin))
    return found


def map_pages(index: PackIndex, bin_rom_offset: int, pages: list) -> list:
    """Which pc.bin entries the logged 512-byte card pages fall in, in first-read order."""
    import bisect
    starts = [e.offset for e in index.entries]
    hits = {}
    for p in pages:
        rel = p["rom"] - bin_rom_offset
        if rel + p["len"] <= 0 or rel >= index.entries[-1].offset + index.entries[-1].size:
            continue
        lo = max(0, bisect.bisect_right(starts, max(rel, 0)) - 1)
        for e in index.entries[lo:]:
            if e.offset >= rel + p["len"]:
                break
            if e.offset + e.size > rel and e.size:
                h = hits.setdefault(e.offset, {"offset": e.offset, "size": e.size, "pages": 0,
                                               "first_n": p["n"]})
                h["pages"] += 1
    return sorted(hits.values(), key=lambda h: h["first_n"])


# ------------------------------------------------------------------- helpers
def open_pack(image_path):
    listing = nitrofs_list.list_image(image_path)
    files = {f["path"]: f for f in listing["files"] if f["path"]}
    idx_file, bin_file = files[IDX_PATH], files[BIN_PATH]
    src = nitrofs_list.Source(image_path)
    try:
        index = PackIndex(src.read(idx_file["rom_offset"], idx_file["size"]))
    finally:
        src.close()
    return listing, index, bin_file


def candidate_names(image_path, listing, words, limit) -> list:
    src = nitrofs_list.Source(image_path)
    names = []
    try:
        blobs = [("arm9", src.read(listing["header"]["arm9_rom_offset"], listing["header"]["arm9_size"]))]
        for f in listing["files"]:
            if f["kind"] == "overlay":
                blobs.append((f["path"], src.read(f["rom_offset"], f["size"])))
    finally:
        src.close()
    seen = set()
    for origin, blob in blobs:
        for s in strings_in(blob):
            kind = "literal" if not FORMAT.search(s) else "pattern"
            for n in expand(s, words, limit):
                if n not in seen:
                    seen.add(n)
                    names.append((n, "%s:%s" % (kind, origin)))
    return names


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="List / extract FFTA2 pc.bin entries (read-only).")
    ap.add_argument("image")
    ap.add_argument("--json", help="write the entry list (with recovered names) here; private folder only. "
                                   "With --pages, an existing list to read the names from")
    ap.add_argument("--extract", nargs=2, metavar=("NAME_OR_OFFSET", "OUT"),
                    help="copy one entry's bytes to OUT (private folder only)")
    ap.add_argument("--words", default="us,fr,es,en,de,it,jp",
                    help="comma-separated fillers for %%s in name patterns")
    ap.add_argument("--limit", type=int, default=1000, help="numbers tried for %%d/%%x holes")
    ap.add_argument("--pages", action="append", default=[],
                    help="runtime stderr log with DEV_CARD_PAGE lines: list the pc.bin entries read")
    ap.add_argument("--pages-json", help="write the page map here (private folder only)")
    args = ap.parse_args(argv)
    listing, index, bin_file = open_pack(args.image)
    if args.pages:
        names = {}
        if args.json and Path(args.json).exists():
            for row in json.loads(Path(args.json).read_text(encoding="utf-8"))["entries"]:
                lit = [n["name"] for n in row["names"] if n["origin"].startswith("literal")]
                names[row["offset"]] = lit or [n["name"] for n in row["names"]][:2]
        report = {}
        for log in args.pages:
            hits = map_pages(index, bin_file["rom_offset"], nitrofs_list.read_page_log(log))
            for h in hits:
                h["names"] = names.get(h["offset"], [])
            report[log] = hits
            print("%s: %d pc.bin entries read" % (log, len(hits)))
        if args.pages_json:
            Path(args.pages_json).write_text(json.dumps(report, indent=1), encoding="utf-8")
        return 0
    problems = index.check_tiling(bin_file["size"])
    print("pc.idx: %d slots, %d entries; tiling %s" % (index.slot_count, len(index.entries),
                                                        "exact" if not problems else problems[:3]))
    print("rebuild identical:", index.build() == index.raw)
    if args.extract:
        key = args.extract[0]
        e = (next((x for x in index.entries if x.offset == int(key, 0)), None)
             if re.fullmatch(r"(0x)?[0-9a-fA-F]+", key) and not index.lookup(key) else index.lookup(key))
        if e is None:
            print("no entry for", key)
            return 1
        src = nitrofs_list.Source(args.image)
        try:
            Path(args.extract[1]).write_bytes(src.read(bin_file["rom_offset"] + e.offset, e.size))
        finally:
            src.close()
        print("wrote %d bytes" % e.size)
    if args.json:
        names = resolve_names(index, candidate_names(args.image, listing, args.words.split(","), args.limit))
        src = nitrofs_list.Source(args.image)
        rows = []
        try:
            for e in index.entries:
                head = src.read(bin_file["rom_offset"] + e.offset, min(16, e.size))
                d = e.as_dict()
                d["format"] = nitrofs_list.guess_format(head, e.size)
                d["head"] = head[:8].hex()
                d["names"] = [{"name": n, "origin": o} for n, o in names.get(e.offset, [])]
                rows.append(d)
        finally:
            src.close()
        named = sum(1 for r in rows if r["names"])
        Path(args.json).write_text(json.dumps({"pc_bin_rom_offset": bin_file["rom_offset"],
                                               "entries": rows}, indent=1), encoding="utf-8")
        print("entries with at least one candidate name: %d of %d" % (named, len(rows)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
