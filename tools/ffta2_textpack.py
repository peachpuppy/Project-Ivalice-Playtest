"""Check edited FFTA2 text and write it as mods-ready files.

Plain-language summary
----------------------
``ffta2_text.py`` writes a text archive as an editable JSON file. This tool
takes that JSON back, compares it with the cartridge, checks every changed
message against the limits the game has, and writes ``X.pak`` plus its member
list into a mod folder. The cartridge file is only read.

Longer text is safe as far as storage goes: each group is laid out again, the
offsets are recomputed, and the game asks for memory by the size in the member
list. What can go wrong is a line that is too long for the game's fixed work
buffers, so these are errors and nothing is written:

* more than 61 characters in one line (62-byte buffers without a check at ARM9
  0x0204D770 and 0x0204C124; an icon counts as two);
* a line wider than 255 pixels (the width is kept in one byte);
* more than 16 special codes in one box;
* a changed ending, or changed choice codes (the game counts on them).

These are warnings, because the exact limit of a screen is not known: a line
wider than the widest shipped one of its group in any of the four languages, a
box with more lines than before, other inserted values than before, and a
group larger than its largest shipped language version.

An inserted value ({CA:nn}, for example a name) adds its own characters when
the game shows it. The tool cannot know that length and says so.

usage:
  python -B tools/ffta2_textpack.py ROM.nds EDITED.json MODS/<mod>/pc [--check-only]
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ffta2_pak  # noqa: E402
import ffta2_text as ft  # noqa: E402

MAX_LINE_CHARS = 61
MAX_LINE_PIXELS = 255
MAX_BOX_CODES = 16
NEW_LINE, END_BOX, CHOICES, CHOICE_END, INSERT, ICON = 0xC0, 0xC1, 0xC7, 0xC8, 0xCA, 0xCB
PLACED = {0xC6, 0xC9, 0xCC, 0xCD, 0xCE, 0xCF}      # codes the game stores per box


def measure(raw: bytes, widths: bytes) -> list:
    """The boxes of one message: [{"lines": [(characters, pixels)], "codes": n}]."""
    boxes, lines, chars, pixels, codes, i = [], [], 0, 0, 0, 0

    def end_line():
        nonlocal chars, pixels
        lines.append((chars, pixels))
        chars = pixels = 0
    while i < len(raw):
        b = raw[i]
        if b < 0xC0:
            chars += 1
            pixels += widths[b + 1] if b + 1 < len(widths) else 0
            i += 1
            continue
        i += 2
        if b in (NEW_LINE, CHOICE_END):
            end_line()
        elif b == END_BOX:
            end_line()
            boxes.append({"lines": lines, "codes": codes})
            lines, codes = [], 0
        elif b == ICON:
            chars += 2
        codes += b in PLACED
    if chars or lines or codes:
        end_line()
        boxes.append({"lines": lines, "codes": codes})
    return boxes


def codes_of(raw: bytes, wanted) -> list:
    out, i = [], 0
    while i < len(raw):
        if raw[i] >= 0xC0:
            if raw[i] in wanted:
                out.append((raw[i], raw[i + 1] if i + 1 < len(raw) else 0))
            i += 2
        else:
            i += 1
    return out


def widest(boxes) -> int:
    return max((p for b in boxes for _, p in b["lines"]), default=0)


def check_message(old: bytes, new: bytes, widths: bytes, group_widest: int) -> tuple:
    """(errors, warnings) for one changed message, in plain words."""
    errors, warnings = [], []
    boxes, before = measure(new, widths), measure(old, widths)
    for n, box in enumerate(boxes):
        for k, (chars, pixels) in enumerate(box["lines"]):
            where = "box %d line %d" % (n + 1, k + 1)
            if chars > MAX_LINE_CHARS:
                errors.append("%s has %d characters, the limit is %d" % (where, chars, MAX_LINE_CHARS))
            if pixels > MAX_LINE_PIXELS:
                errors.append("%s is %d pixels wide, the limit is %d" % (where, pixels, MAX_LINE_PIXELS))
            elif pixels > group_widest:
                warnings.append("%s is %d pixels wide; the widest shipped line of this group is %d" % (
                    where, pixels, group_widest))
        if box["codes"] > MAX_BOX_CODES:
            errors.append("box %d has %d special codes, the limit is %d" % (n + 1, box["codes"], MAX_BOX_CODES))
    ends = lambda raw: raw[-1:] if raw[-1:] == bytes([END_BOX]) else raw[-2:-1] if raw[-2:-1] == bytes([END_BOX]) else b""  # noqa: E731
    if ends(old) != ends(new):
        errors.append("the end-of-box code at the end was added or removed")
    if codes_of(old, (CHOICES, CHOICE_END)) != codes_of(new, (CHOICES, CHOICE_END)):
        errors.append("the choice codes C7/C8 changed")
    if sorted(codes_of(old, (INSERT,))) != sorted(codes_of(new, (INSERT,))):
        warnings.append("other inserted values than before")
    elif codes_of(new, (INSERT,)):
        warnings.append("an inserted value adds characters that are not counted here")
    most = lambda bs: max((len(b["lines"]) for b in bs), default=0)  # noqa: E731
    if most(boxes) > most(before):
        warnings.append("a box has %d lines, before it had at most %d" % (most(boxes), most(before)))
    return errors, warnings


def raw_messages(member: bytes) -> list:
    try:
        group = ft.parse_group(member)
    except ValueError:
        group = ft.parse_group(member[2:])
    return [r["raw"] for r in group["records"]]


def apply_edits(pak, doc: dict, charset, widths: bytes, siblings=()) -> tuple:
    """Put the edited groups into ``pak``. Returns (changed count, errors, warnings)."""
    changed, errors, warnings = 0, [], []
    for group in doc["groups"]:
        g = group["member"]
        if not 0 <= g < len(pak.members):
            errors.append("group %d does not exist" % g)
            continue
        if "messages" not in group:
            continue
        old = raw_messages(pak.members[g].data)
        if [m["id"] for m in group["messages"]] != list(range(len(old))):
            errors.append("group %d must keep its %d messages in order" % (g, len(old)))
            continue
        versions = [pak.members[g].data] + [s.members[g].data for s in siblings if not s.members[g].empty]
        limit = max((widest(measure(raw, widths)) for v in versions for raw in raw_messages(v) if raw), default=0)
        dirty = False
        for m, raw in zip(group["messages"], old):
            label = "group %d message %d" % (g, m["id"])
            if (m["text"] is None) != (raw is None):
                errors.append(label + ": a missing message cannot be added and none can be removed")
                continue
            if raw is None:
                continue
            try:
                new = charset.encode(m["text"])
            except ValueError as exc:
                errors.append("%s: %s" % (label, exc))
                continue
            if _plain_zero(new):
                errors.append(label + ": a zero byte would cut the text short")
                continue
            if new == raw:
                continue
            changed, dirty = changed + 1, True
            e, w = check_message(raw, new, widths, limit)
            errors += ["%s: %s" % (label, x) for x in e]
            warnings += ["%s: %s" % (label, x) for x in w]
        if dirty and not errors:
            data = ft.pack_group(group, charset)
            if len(data) > max(len(v) for v in versions):
                warnings.append("group %d grows to %d bytes; its largest shipped version has %d" % (
                    g, len(data), max(len(v) for v in versions)))
            pak.members[g].data = data
    return changed, errors, warnings


def _plain_zero(raw: bytes) -> bool:
    """True when a 0 stands where a character should be (not as a code's argument)."""
    i = 0
    while i < len(raw):
        if raw[i] == 0:
            return True
        i += 2 if raw[i] >= 0xC0 else 1
    return False


def sibling_bases(base: str) -> list:
    """The same archive in the other languages."""
    return [base[:-1] + str(n) for n in range(4) if base[-1:].isdigit() and str(n) != base[-1]]


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="Check edited text and write it into a mod folder.")
    ap.add_argument("image")
    ap.add_argument("json")
    ap.add_argument("out_dir")
    ap.add_argument("--check-only", action="store_true", help="report, write nothing")
    args = ap.parse_args(argv)
    doc = json.loads(Path(args.json).read_text(encoding="utf-8"))
    base = doc["pak"]
    src, get = ft._open(args.image)
    try:
        load = lambda b: ffta2_pak.Pak.from_files(get(ffta2_pak.index_name(b)), get(b + ".pak"))  # noqa: E731
        charset = ft.Charset(get("menu/font/UseMoji_table.bin"))
        widths = get("menu/font/FontWidthTable.bin")
        pak, siblings = load(base), [load(b) for b in sibling_bases(base)]
    finally:
        src.close()
    changed, errors, warnings = apply_edits(pak, doc, charset, widths, siblings)
    for line in warnings:
        print("warning:", line)
    for line in errors:
        print("ERROR:", line)
    print("%d message(s) changed, %d error(s), %d warning(s)" % (changed, len(errors), len(warnings)))
    if errors:
        print("nothing written")
        return 1
    if args.check_only or not changed:
        return 0
    idx_bytes, pak_bytes = pak.build()
    for rel, blob in ((ffta2_pak.index_name(base), idx_bytes), (base + ".pak", pak_bytes)):
        target = Path(args.out_dir) / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(blob)
        print("wrote", target)
    return 0


if __name__ == "__main__":
    sys.exit(main())
