"""Split FFTA2 ``.sbn`` battle scripts into instructions and join them back.

Plain-language summary
----------------------
Files named ``battle/*.sbn`` (battle flow, damage formulas in
``battle/calc/*_calc.sbn``, AI in ``battle/ai/ai*.sbn``, ability animations
in ``battle/abtanim/*.sbn``) are programs for a small virtual machine inside
the game. This tool does not know yet what each instruction *does*; it
knows where each instruction starts and ends, which is what a modder needs
to read, compare and later patch them safely.

Layout (verified: all 83 top-level .sbn files in pc.bin walk to their exact
end, and rebuild byte-identically)::

    u16 entry_count, u16 unknown, u32 code_start, u32 file_size,
    u32 default start offset (0 = none)
    entry_count x { u16 id, u16 start/16, u16 left, u16 right }   8 bytes each
        (left/right are other entry numbers or 0xFFFF: a binary search
         tree over the ids, searched by ARM9 0x0203A9C4; a function starts
         at file offset start*16; code_start = 16 + 8 * entry_count)
    instructions from code_start to the end of the file:
        u8 opcode, u8 total length in bytes (including these two), operands
        opcode 0x22 (a switch) is 4 + 8*count bytes long, count = u16 at +2:
        u16 count, then count x { u32 case, u32 target }; its length byte
        holds that size modulo 256
    Strings appear inside instructions (Shift-JIS or ASCII, 0-terminated,
    zero padded), e.g. the name of another .sbn file to call.

The game data stays private: dump listings to the private folder only.
"""
from __future__ import annotations

import struct

SWITCH = 0x22

# Opcode meanings, read from the game's interpreter (ARM9 0x0203AAB4: the
# opcode byte is read signed, +1, and dispatched through a 55-entry jump
# table; the shared tail at 0x0203B644 advances by the length byte, or by
# 4 + 8*count for 0x22). A stack machine with 8-byte stack slots.
# Confidence: "jump"/"call"/"switch" targets verified (every target in all
# 83 files lands on an instruction start); the other names come from reading
# each handler once and are medium confidence.
OPCODES = {
    0x00: "push", 0x01: "push", 0x02: "push", 0x03: "push", 0x04: "push", 0x05: "push",
    0x17: "unary_op", 0x1A: "store3", 0x1B: "end_statement", 0x1C: "frame_adjust",
    0x1D: "frame_save", 0x1E: "frame_restore", 0x1F: "jump_if_false", 0x20: "jump_if_true",
    0x21: "jump", 0x22: "switch", 0x23: "loop_set", 0x24: "loop_next", 0x25: "loop_push",
    0x26: "loop_pop", 0x27: "frame_push", 0x28: "frame_pop", 0x29: "set_result_int",
    0x2A: "set_result_b", 0x2B: "push_result_int", 0x2C: "push_result_b", 0x2D: "return",
    0x2E: "push_converted", 0x2F: "push_converted_b", 0x30: "call", 0x31: "native",
    0x32: "store_local", 0x33: "push_local", 0x34: "push_global_ref", 0x35: "push_string",
    0xFF: "nop",
}
for _op in range(0x06, 0x17):
    OPCODES[_op] = "binary_op"
OPCODES[0x18] = OPCODES[0x19] = "binary_op"


def targets(data: bytes, doc: dict) -> list:
    """(instruction offset, kind, target file offset) for every control transfer.

    Jumps (0x1F-0x21, 0x24) add the s16 at +2 to their own offset; calls
    (0x30) add the s32 at +4; switch cases add the s32 at +8+8*i. Entry
    values times 16 are function starts (file offsets); header +0x0C is the
    default start.
    """
    out = []
    p = code_start(doc)
    for ins in doc["instructions"]:
        op = ins[0]
        if op in (0x1F, 0x20, 0x21, 0x24):
            out.append((p, OPCODES[op], p + struct.unpack_from("<h", ins, 2)[0]))
        elif op == 0x30:
            out.append((p, "call", p + struct.unpack_from("<i", ins, 4)[0]))
        elif op == SWITCH:
            for i in range(struct.unpack_from("<H", ins, 2)[0]):
                out.append((p, "case", p + struct.unpack_from("<i", ins, 8 + 8 * i)[0]))
        p += len(ins)
    for e in doc["entries"]:
        out.append((None, "entry %d" % e[0], e[1] * 16))
    return out


class SbnError(ValueError):
    pass


def instruction_length(data: bytes, p: int) -> int:
    if p + 2 > len(data):
        raise SbnError("instruction header runs past the end at %#x" % p)
    op, ln = data[p], data[p + 1]
    if op == SWITCH:
        if p + 4 > len(data):
            raise SbnError("switch runs past the end at %#x" % p)
        ln = 4 + 8 * struct.unpack_from("<H", data, p + 2)[0]
    if ln < 2 or ln % 2 or p + ln > len(data):
        raise SbnError("bad instruction length %d at %#x" % (ln, p))
    return ln


def parse(data: bytes) -> dict:
    if len(data) < 16:
        raise SbnError("too small for an .sbn header")
    count, unk1, code, size, unk2 = struct.unpack_from("<HHIII", data, 0)
    table_end = 16 + 8 * count
    # Battle-event scripts (btscr_all.pak) pad the entry table to 16 bytes.
    if size != len(data) or code not in (table_end, table_end + (-table_end % 16)) or any(data[table_end:code]):
        raise SbnError("header does not match the file")
    entries = [list(struct.unpack_from("<HHHH", data, 16 + 8 * i)) for i in range(count)]
    instructions, p = [], code
    while p < len(data):
        ln = instruction_length(data, p)
        instructions.append(data[p:p + ln])
        p += ln
    return {"unk1": unk1, "unk2": unk2, "entries": entries, "instructions": instructions,
            "pad16": code != table_end}


def code_start(doc: dict) -> int:
    n = 16 + 8 * len(doc["entries"])
    return n + (-n % 16) if doc.get("pad16") else n


def build(doc: dict) -> bytes:
    entries = doc["entries"]
    code = code_start(doc)
    body = b"".join(bytes(i) for i in doc["instructions"])
    out = bytearray(struct.pack("<HHIII", len(entries), doc["unk1"], code, code + len(body), doc["unk2"]))
    for e in entries:
        out += struct.pack("<HHHH", *e)
    out += bytes(code - len(out))
    out += body
    # Re-check: every instruction must still be self-consistent.
    parse(bytes(out))
    return bytes(out)


def listing(doc: dict) -> str:
    """Readable text: one instruction per line as offset, opcode, length, operand bytes."""
    lines = ["; entries: id value left right"]
    for e in doc["entries"]:
        lines.append("entry %d %d %d %d" % tuple(e))
    lines.append("; offset op len operands")
    p = code_start(doc)
    for ins in doc["instructions"]:
        lines.append("%06x %02x %3d %s ; %s" % (p, ins[0], len(ins), ins[2:].hex(" "),
                                                 OPCODES.get(ins[0], "?")))
        p += len(ins)
    lines.append("unk %d %d %d" % (doc["unk1"], doc["unk2"], 1 if doc.get("pad16") else 0))
    return "\n".join(lines) + "\n"


def from_listing(text: str) -> dict:
    entries, instructions, unk = [], [], (0, 0, 0)
    for line in text.splitlines():
        if not line or line.startswith(";"):
            continue
        parts = line.split()
        if parts[0] == "entry":
            entries.append([int(x) for x in parts[1:5]])
        elif parts[0] == "unk":
            unk = (int(parts[1]), int(parts[2]), int(parts[3]) if len(parts) > 3 else 0)
        else:
            op = int(parts[1], 16)
            hexpart = line.split(";", 1)[0].split()[3:]
            operands = bytes.fromhex("".join(hexpart))
            length = 2 + len(operands)
            instructions.append(bytes([op, length & 0xFF]) + operands)
    return {"unk1": unk[0], "unk2": unk[1], "entries": entries, "instructions": instructions, "pad16": bool(unk[2])}

# ------------------------------------------------------------- inventory (read-only)
def inventory(items) -> dict:
    """Counts for the modding catalogue: which of the (label, bytes) items are .sbn scripts.

    Only numbers and labels come back (no script bytes): files, functions, instructions,
    opcode and native-command-ID histograms, and whether each file rebuilds byte-identically
    directly and through the text listing, and whether every jump/call/switch target lands on
    an instruction start.
    """
    out = {"files": 0, "functions": 0, "instructions": 0, "bytes": 0, "rebuild_identical": 0,
           "listing_round_trip_identical": 0, "targets": 0, "targets_on_instruction_start": 0,
           "opcodes": {}, "native_ids": {}, "per_file": []}
    for label, data in items:
        try:
            doc = parse(data)
        except SbnError:
            continue
        if not doc["instructions"]:
            continue
        starts, p = set(), code_start(doc)
        for ins in doc["instructions"]:
            starts.add(p)
            p += len(ins)
            key = "%02x" % ins[0]
            out["opcodes"][key] = out["opcodes"].get(key, 0) + 1
            if ins[0] == 0x31 and len(ins) >= 4:
                nid = str(struct.unpack_from("<H", ins, 2)[0])
                out["native_ids"][nid] = out["native_ids"].get(nid, 0) + 1
        hits = [t for _, _, t in targets(data, doc)]
        out["files"] += 1
        out["functions"] += len(doc["entries"])
        out["instructions"] += len(doc["instructions"])
        out["bytes"] += len(data)
        out["rebuild_identical"] += build(doc) == data
        out["listing_round_trip_identical"] += build(from_listing(listing(doc))) == data
        out["targets"] += len(hits)
        out["targets_on_instruction_start"] += sum(t in starts for t in hits)
        out["per_file"].append({"label": label, "bytes": len(data), "functions": len(doc["entries"]),
                                "instructions": len(doc["instructions"])})
    return out


def main(argv=None) -> int:
    """python -B tools/ffta2_sbn.py ROM.nds --inventory OUT.json  (output is private game data)"""
    import argparse
    import json
    import sys
    from pathlib import Path
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import ffta2_pack
    import nitrofs_list
    ap = argparse.ArgumentParser(description="Read-only .sbn inventory of every pc.bin entry.")
    ap.add_argument("image")
    ap.add_argument("--inventory", required=True, help="JSON file to write (private folder)")
    args = ap.parse_args(argv)
    _, index, bin_file = ffta2_pack.open_pack(args.image)
    src = nitrofs_list.Source(args.image)
    try:
        items = (("pc.bin+%#x" % e.offset, src.read(bin_file["rom_offset"] + e.offset, e.size))
                 for e in index.entries if e.size >= 16)
        inv = inventory(items)
    finally:
        src.close()
    Path(args.inventory).write_text(json.dumps(inv, indent=1), encoding="utf-8")
    print("sbn files %d, functions %d, instructions %d, rebuilt identically %d, listing round trip %d, "
          "targets on instruction starts %d of %d, opcodes %d, native command IDs %d"
          % (inv["files"], inv["functions"], inv["instructions"], inv["rebuild_identical"],
             inv["listing_round_trip_identical"], inv["targets_on_instruction_start"], inv["targets"],
             len(inv["opcodes"]), len(inv["native_ids"])))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
