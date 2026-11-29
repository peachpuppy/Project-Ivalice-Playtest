"""Reference model of the planned mod loader: a "virtual cartridge" with file replacements.

Plain-language summary
----------------------
Every byte the game reads from its cartridge goes through one function in
the runtime: the card model asks its *source* for bytes at a cartridge
offset (``DevCardSource.read`` in ``runtime/dev_card.h``). The mod loader
will wrap that source. At startup it reads a mods folder, works out which
cartridge byte ranges each replacement file covers, and from then on any
read of those ranges returns the mod's bytes instead of the original ones.
Nothing is written to the ROM file.

This Python module is the *reference model* of that loader: it builds the
same patch plan the runtime will use and answers reads the same way, so the
plan can be unit-tested on hand-made images before any runtime code exists.
Design: ``docs/DESIGN_MOD_LOADER_01.md``.

Mods folder layout::

    MODS_DIR/<mod name>/nitrofs/<NitroFS path>     e.g. .../nitrofs/strm/bgm18.bin
    MODS_DIR/<mod name>/pc/<pc.bin inner path>     e.g. .../pc/system/rom/sysdata.pak

Mods are applied in name order; two mods replacing the same file is an
error. Replacing game code (ARM9/ARM7 binaries, overlays), the header, the
FNT/FAT or pc.idx directly is refused: the loader rewrites FAT and pc.idx
entries itself, and code must match the recompiled native banks.
"""
from __future__ import annotations

import bisect
import hashlib
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ffta2_pack  # noqa: E402
import nitrofs_list  # noqa: E402

FILE_ALIGN = 0x200      # where relocated files start (cartridge page size)
REFUSED_NITROFS = {ffta2_pack.IDX_PATH}


class ModError(ValueError):
    pass


class Plan:
    """Byte patches over a base image, plus the virtual image size."""

    def __init__(self, base_size: int, capacity: int):
        self.base_size = base_size
        self.capacity = capacity
        self.patches = []          # (start, bytes, label), non-overlapping
        self.free = None           # next free offset for relocated data
        self.virtual_size = base_size

    def add(self, start: int, data: bytes, label: str):
        end = start + len(data)
        if end > self.capacity:
            raise ModError("%s does not fit in the cartridge capacity" % label)
        for s, d, l in self.patches:
            if start < s + len(d) and s < end:
                raise ModError("%s overlaps %s" % (label, l))
        self.patches.append((start, bytes(data), label))
        self.patches.sort(key=lambda p: p[0])
        self.virtual_size = max(self.virtual_size, end)

    def allocate(self, size: int) -> int:
        start = self.free
        self.free = _align(start + size, FILE_ALIGN)
        if self.free > self.capacity:
            raise ModError("relocated mod files exceed the cartridge capacity")
        return start

    def describe(self) -> dict:
        return {"virtual_size": self.virtual_size,
                "patches": [{"rom_offset": s, "length": len(d), "label": l,
                             "sha256": hashlib.sha256(d).hexdigest()} for s, d, l in self.patches]}


def _align(n: int, a: int) -> int:
    return (n + a - 1) // a * a


class VirtualCard:
    """Answers reads exactly like the runtime source wrapper will."""

    def __init__(self, base: bytes, plan: Plan):
        self.base, self.plan = base, plan
        self.starts = [p[0] for p in plan.patches]

    @property
    def size(self):
        return self.plan.virtual_size

    def read(self, offset: int, size: int) -> bytes:
        if offset < 0 or offset + size > self.size:
            raise ValueError("read outside the virtual cartridge")
        out = bytearray(self.base[offset:offset + size])
        # Between the original file end and relocated data: erased flash.
        if len(out) < size:
            out += b"\xff" * (size - len(out))
        i = max(0, bisect.bisect_right(self.starts, offset) - 1)
        for start, data, _ in self.plan.patches[i:]:
            if start >= offset + size:
                break
            lo, hi = max(start, offset), min(start + len(data), offset + size)
            if lo < hi:
                out[lo - offset:hi - offset] = data[lo - start:hi - start]
        return bytes(out)


def collect(mods_dir) -> list:
    """[(kind, path, file)] for every replacement, mods in name order."""
    root = Path(mods_dir)
    seen, out = {}, []
    if not root.is_dir():
        return out
    for mod in sorted(p for p in root.iterdir() if p.is_dir()):
        for kind in ("nitrofs", "pc"):
            base = mod / kind
            if not base.is_dir():
                continue
            for f in sorted(base.rglob("*")):
                if not f.is_file():
                    continue
                rel = f.relative_to(base).as_posix()
                key = (kind, rel)
                if key in seen:
                    raise ModError("%s/%s is replaced by both %s and %s" % (kind, rel, seen[key], mod.name))
                seen[key] = mod.name
                out.append((kind, rel, f))
    return out


def build_plan(image: bytes, mods_dir) -> Plan:
    listing = nitrofs_list.list_image(image)
    header = listing["header"]
    capacity = header["capacity_bytes"] or len(image)
    plan = Plan(len(image), capacity)
    # Free space starts after the last used byte. A dumped image is often
    # padded to the chip size; that padding (all 0xFF or all 0x00) counts as
    # free, anything else after the used size does not.
    used = _align(header["used_rom_size"], FILE_ALIGN)
    tail = image[used:]
    padded = used <= len(image) and (not tail or tail.count(tail[:1]) == len(tail)) and tail[:1] in (b"", b"\xff", b"\0")
    plan.free = used if padded else _align(len(image), FILE_ALIGN)
    replacements = collect(mods_dir)
    if not replacements:
        return plan
    files = {f["path"]: f for f in listing["files"] if f["path"]}
    fat_offset = header["fat_offset"]
    fat_patch = {}                       # file id -> (start, end)

    def set_fat(f, start, end):
        fat_patch[f["id"]] = (start, end)

    # NitroFS-level replacements.
    for kind, rel, path in replacements:
        if kind != "nitrofs":
            continue
        f = files.get(rel)
        if f is None or f["kind"] != "file":
            raise ModError("nitrofs/%s is not a replaceable NitroFS file" % rel)
        if rel in REFUSED_NITROFS or rel == ffta2_pack.BIN_PATH:
            raise ModError("nitrofs/%s cannot be replaced whole; use pc/<inner path>" % rel)
        data = path.read_bytes()
        if len(data) <= f["size"]:
            start = f["rom_offset"]
        else:
            start = plan.allocate(len(data))
        plan.add(start, data, "nitrofs/" + rel)
        set_fat(f, start, start + len(data))

    # pc.bin inner replacements.
    inner = [(rel, path) for kind, rel, path in replacements if kind == "pc"]
    if inner:
        idx_file, bin_file = files.get(ffta2_pack.IDX_PATH), files.get(ffta2_pack.BIN_PATH)
        if idx_file is None or bin_file is None:
            raise ModError("this image has no master/pc.idx + master/pc.bin")
        idx_raw = image[idx_file["rom_offset"]:idx_file["rom_offset"] + idx_file["size"]]
        index = ffta2_pack.PackIndex(idx_raw)
        bin_start, bin_end = bin_file["rom_offset"], bin_file["rom_offset"] + bin_file["size"]
        for rel, path in inner:
            e = index.lookup(rel)
            if e is None:
                raise ModError("pc/%s is not a pc.bin entry" % rel)
            if e.unpacked:
                raise ModError("pc/%s is stored compressed; not supported yet" % rel)
            data = path.read_bytes()
            data += b"\0" * (-len(data) % 4)            # sizes are counted in 4-byte units
            if len(data) <= e.size:
                start = bin_start + e.offset
            else:
                start = plan.allocate(len(data))
                e.offset = start - bin_start
                bin_end = max(bin_end, start + len(data))
            e.size = len(data)
            plan.add(start, data, "pc/" + rel)
        new_idx = index.build()
        if len(new_idx) != len(idx_raw):
            raise AssertionError("pc.idx changed length")
        changed = [i for i in range(len(new_idx)) if new_idx[i] != idx_raw[i]]
        if changed:
            lo, hi = changed[0], changed[-1] + 1
            plan.add(idx_file["rom_offset"] + lo, new_idx[lo:hi], "pc.idx entries")
        if bin_end != bin_file["rom_offset"] + bin_file["size"]:
            # pc.bin grows past its old end so the file system lets the game seek there.
            set_fat(bin_file, bin_start, bin_end)

    for fid, (start, end) in sorted(fat_patch.items()):
        plan.add(fat_offset + 8 * fid, struct.pack("<II", start, end), "FAT entry %d" % fid)
    return plan


PLAN_NAME = "ivalice-mods.plan"      # runtime/dev_mods.h DEV_MODS_PLAN_NAME
FNV_SEED = 0xCBF29CE484222325


def fnv64(data: bytes, h: int = FNV_SEED) -> int:
    for b in data:
        h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def _fnv64_fast(data: bytes, h: int = FNV_SEED) -> int:
    # Same result as fnv64, in chunks (plans can hold a few MB).
    for i in range(0, len(data), 1 << 16):
        h = fnv64(data[i:i + (1 << 16)], h)
    return h


def modset_id(mods_dir) -> int:
    """A stable number for the set of mod files (names and contents)."""
    h = FNV_SEED
    for kind, rel, path in collect(mods_dir):
        h = fnv64(("%s/%s\0" % (kind, rel)).encode("utf-8"), h)
        h = _fnv64_fast(path.read_bytes(), h)
    return h


def _kind(label: str) -> int:
    return 1 if label.startswith("FAT") else 2 if label.startswith("pc.idx") else 0


def encode_plan(image: bytes, plan: Plan, set_id: int) -> bytes:
    """The binary plan file the runtime applies (layout in runtime/dev_mods.h)."""
    fat_off, fat_size = struct.unpack_from("<II", image, 0x48)
    head = b"IVMODPL1" + struct.pack("<II", 1, len(plan.patches))
    head += struct.pack("<QQQQQ", plan.base_size, plan.virtual_size, _fnv64_fast(image[:0x200]),
                        _fnv64_fast(image[fat_off:fat_off + fat_size]), set_id)
    table = b"".join(struct.pack("<QII", s, len(d), _kind(l)) for s, d, l in plan.patches)
    body = head + table + b"".join(d for _, d, _ in plan.patches)
    return body + struct.pack("<Q", _fnv64_fast(body))


def write_plan(image: bytes, mods_dir) -> Path:
    plan = build_plan(image, mods_dir)
    out = Path(mods_dir) / PLAN_NAME
    out.write_bytes(encode_plan(image, plan, modset_id(mods_dir)))
    return out


def main(argv=None) -> int:
    import argparse
    ap = argparse.ArgumentParser(description="Plan a mods folder for the runtime (reads the ROM only).")
    ap.add_argument("image")
    ap.add_argument("mods_dir")
    ap.add_argument("--json", help="write the plan summary here (offsets, lengths, hashes; no game data)")
    ap.add_argument("--write", action="store_true",
                    help="write MODS_DIR/%s for IVALICE_MODS_DIR=MODS_DIR" % PLAN_NAME)
    args = ap.parse_args(argv)
    image = Path(args.image).read_bytes()
    Path(args.mods_dir).mkdir(parents=True, exist_ok=True) if args.write else None
    plan = build_plan(image, args.mods_dir)
    desc = plan.describe()
    desc["modset_id"] = "%016x" % modset_id(args.mods_dir)
    for p in desc["patches"]:
        print("%08x %8d  %s" % (p["rom_offset"], p["length"], p["label"]))
    print("virtual size %#x (base %#x); mod set %s" % (plan.virtual_size, plan.base_size, desc["modset_id"]))
    if args.json:
        Path(args.json).write_text(json.dumps(desc, indent=1), encoding="utf-8")
    if args.write:
        out = Path(args.mods_dir) / PLAN_NAME
        out.write_bytes(encode_plan(image, plan, modset_id(args.mods_dir)))
        print("wrote", out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
