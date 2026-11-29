"""Dump and repack FFTA2 message files (menu text, names, descriptions).

Plain-language summary
----------------------
FFTA2 does not use the common BMG text format. Its text lives in *message
groups*: small files inside ``.pak`` archives such as
``system/rom/JD_message_<lang>.pak`` (names, descriptions, menu text),
``system/rom/JH_questtext_<lang>.pak`` and ``event/rom/ev_msg<lang>.pak``.

Message group layout (little-endian)::

    u16 count
    count x { u32 length, u32 offset, u16 flags }   10 bytes each
    the strings, back to back; each one's ``length`` bytes include its
    terminating 0 byte; ``offset`` counts from the start of the group.

Characters are single bytes, numbered by the game's own character list
``menu/font/UseMoji_table.bin`` (a UTF-8 string): byte 0x01 is that
list's first character (a space), 0x02 the second ('A'), and so on.
Bytes 0x00 and 0xC0-0xFF are control codes. 0xC0-0xFF always take one
argument byte (0xC0 0x00 = new line, 0xC1 0x00 = end of message box,
0xC2 0x00 = wait for a button; others insert names, icons or numbers;
these meanings are inferred from where they appear, not yet proven).
A message usually ends with 0xC1 whose argument *is* the closing 0 byte;
the dump writes that as ``{C1}`` at the very end.

Editable form: each string becomes text in which every character the table
knows is written normally and everything else is a tag in braces, for
example ``{C2:00}`` (control code with argument) or ``{X:9A}`` (a byte the
table does not cover). ``{`` itself is written ``{{``. Decoding then
encoding gives back exactly the original bytes, so an unedited dump repacks
to an identical file.

The character list is game data: the tool reads it from the cartridge at
run time and never stores it.
"""
from __future__ import annotations

import argparse
import json
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

CONTROL_MIN = 0xC0
TAG = re.compile(r"\{\{|\{([0-9A-F]{2}):([0-9A-F]{2})\}|\{X:([0-9A-F]{2})\}|\{([0-9A-F]{2})\}")


class Charset:
    def __init__(self, table_bytes: bytes):
        text = table_bytes.decode("utf-8-sig").rstrip("\0")
        self.decode_map = {}
        for i, ch in enumerate(text):
            code = i + 1
            if code >= CONTROL_MIN:
                break
            self.decode_map[code] = ch
        self.encode_map = {}
        for code, ch in self.decode_map.items():
            self.encode_map.setdefault(ch, code)   # first wins if a glyph repeats
        # A character that appears twice could not round-trip; force a tag.
        seen = {}
        for code, ch in self.decode_map.items():
            seen.setdefault(ch, []).append(code)
        self.ambiguous = {c for codes in seen.values() if len(codes) > 1 for c in codes}
        if "{" in self.encode_map:
            self.ambiguous.add(self.encode_map["{"])

    def decode(self, raw: bytes) -> str:
        """String bytes (without the final 0) to editable text."""
        out, i = [], 0
        while i < len(raw):
            b = raw[i]
            if b >= CONTROL_MIN:
                arg = raw[i + 1] if i + 1 < len(raw) else None
                if arg is None:
                    # Last byte: its argument is the string's closing 0.
                    out.append("{%02X}" % b)
                    i += 1
                    continue
                out.append("{%02X:%02X}" % (b, arg))
                i += 2
            elif b in self.decode_map and b not in self.ambiguous:
                out.append(self.decode_map[b])
                i += 1
            else:
                out.append("{X:%02X}" % b)
                i += 1
        return "".join(out)

    def encode(self, text: str) -> bytes:
        out, i = bytearray(), 0
        while i < len(text):
            if text[i] == "{":
                m = TAG.match(text, i)
                if not m:
                    raise ValueError("bad tag at %r" % text[i:i + 12])
                if m.group(0) == "{{":
                    out.append(self.encode_map["{"])
                elif m.group(3):
                    out.append(int(m.group(3), 16))
                elif m.group(4):
                    if m.end() != len(text):
                        raise ValueError("a control code without argument must end the message")
                    out.append(int(m.group(4), 16))
                else:
                    out += bytes([int(m.group(1), 16), int(m.group(2), 16)])
                i = m.end()
                continue
            ch = text[i]
            if ch not in self.encode_map:
                raise ValueError("character %r is not in the game's font table" % ch)
            out.append(self.encode_map[ch])
            i += 1
        return bytes(out)


def parse_group(data: bytes) -> dict:
    """Split one message group into its records and string bytes."""
    if len(data) < 2:
        raise ValueError("message group too small")
    count = struct.unpack_from("<H", data, 0)[0]
    table_end = 2 + 10 * count
    if table_end > len(data):
        raise ValueError("message table runs past the group")
    records = []
    expected = table_end
    for k in range(count):
        length, offset, flags = struct.unpack_from("<IIH", data, 2 + 10 * k)
        if offset + length > len(data) or (length and data[offset + length - 1] != 0):
            raise ValueError("message %d is out of range or not 0-terminated" % k)
        if offset != expected:
            raise ValueError("message %d does not follow the previous one" % k)
        expected = offset + length
        records.append({"flags": flags, "raw": data[offset:offset + length - 1] if length else None,
                        "offset": offset, "length": length})
    # Only up to 3 bytes of zero padding may follow the last string.
    if len(data) - expected > 3 or any(data[expected:]):
        raise ValueError("bytes after the last message: not a plain message group")
    return {"count": count, "records": records, "size": len(data)}


def build_group(strings: list, flags: list, size_hint: int = 0, layout: list = None) -> bytes:
    """Build a message group from raw strings (bytes without the final 0).

    ``layout`` (the original offsets/lengths) is reused when every string
    still fits exactly, so an unchanged group is byte-identical; otherwise
    strings are packed back to back after the table. ``size_hint`` pads the
    result with zeros to the original size when the content still fits.
    """
    count = len(strings)
    head = bytearray(struct.pack("<H", count))
    body = bytearray()
    pos = 2 + 10 * count
    same = layout is not None and all(
        (s is None and l["length"] == 0) or (s is not None and len(s) + 1 == l["length"])
        for s, l in zip(strings, layout))
    if same:
        image = bytearray(max(size_hint, max((l["offset"] + l["length"] for l in layout), default=pos)))
        for s, f, l in zip(strings, flags, layout):
            head += struct.pack("<IIH", l["length"], l["offset"], f)
            if s is not None:
                image[l["offset"]:l["offset"] + l["length"]] = s + b"\0"
        image[0:len(head)] = head
        return bytes(image)
    for s, f in zip(strings, flags):
        if s is None:
            head += struct.pack("<IIH", 0, pos, f)
            continue
        head += struct.pack("<IIH", len(s) + 1, pos + len(body), f)
        body += s + b"\0"
    out = head + body
    # Re-laid-out groups are padded to a multiple of 4, as the originals are.
    out += bytes(-len(out) % 4)
    return bytes(out)


def dump_group(data: bytes, charset: Charset) -> dict:
    """Decode a message group. Quest/rumor text (``JH_*``) puts a 2-byte
    prefix before an ordinary group; that prefix is kept as hex."""
    try:
        g, prefix = parse_group(data), b""
    except ValueError:
        if len(data) < 4:
            raise
        g, prefix = parse_group(data[2:]), data[:2]
    return {"size": g["size"], "prefix": prefix.hex(),
            "messages": [{"id": k, "flags": r["flags"],
                          "text": None if r["raw"] is None else charset.decode(r["raw"]),
                          "offset": r["offset"], "length": r["length"]}
                         for k, r in enumerate(g["records"])]}


def pack_group(doc: dict, charset: Charset) -> bytes:
    msgs = doc["messages"]
    strings = [None if m["text"] is None else charset.encode(m["text"]) for m in msgs]
    layout = [{"offset": m["offset"], "length": m["length"]} for m in msgs]
    return bytes.fromhex(doc.get("prefix", "")) + build_group(strings, [m["flags"] for m in msgs],
                                                              doc.get("size", 0), layout)


# ------------------------------------------------------------------ CLI
def _open(image):
    import ffta2_pack as fp
    import nitrofs_list as nl
    listing, index, bin_file = fp.open_pack(image)
    src = nl.Source(image)

    def get(name):
        e = index.lookup(name)
        if e is None:
            raise KeyError(name)
        return src.read(bin_file["rom_offset"] + e.offset, e.size)
    return src, get


def main(argv=None) -> int:
    import ffta2_pak
    ap = argparse.ArgumentParser(description="Dump/repack FFTA2 message groups (private output only).")
    ap.add_argument("image")
    ap.add_argument("pak", help="e.g. system/rom/JD_message_0 (without .pak / _rom.idx)")
    ap.add_argument("--out", required=True, help="JSON file to write (private folder)")
    ap.add_argument("--check", action="store_true", help="also repack every group and compare")
    args = ap.parse_args(argv)
    src, get = _open(args.image)
    try:
        charset = Charset(get("menu/font/UseMoji_table.bin"))
        pak = ffta2_pak.Pak.from_files(get(ffta2_pak.index_name(args.pak)), get(args.pak + ".pak"))
    finally:
        pass
    groups, identical, total = [], 0, 0
    for i, member in enumerate(pak.members):
        if member.empty:
            groups.append({"member": i, "empty": True})
            continue
        try:
            doc = dump_group(member.data, charset)
        except ValueError as exc:
            groups.append({"member": i, "not_text": str(exc)})
            continue
        doc["member"] = i
        groups.append(doc)
        if args.check:
            total += 1
            identical += pack_group(doc, charset) == member.data
    Path(args.out).write_text(json.dumps({"pak": args.pak, "groups": groups}, ensure_ascii=False, indent=1),
                              encoding="utf-8")
    src.close()
    if args.check:
        print("groups repacked identically: %d of %d" % (identical, total))
    return 0


if __name__ == "__main__":
    sys.exit(main())
