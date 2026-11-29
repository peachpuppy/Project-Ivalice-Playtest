"""FFTA2 ``.pak`` archives and their ``_rom.idx`` member lists.

Plain-language summary
----------------------
Inside pc.bin, related files are bundled again: ``X.pak`` holds the
members back to back and ``X_rom.idx`` (or ``X.rom_idx``) lists them.
For example ``system/rom/sysdata.pak`` holds the 46 game data tables and
``system/rom/JD_message_0.pak`` the 55 message groups of one language.

``_rom.idx`` layout (verified on 31 archives: every list ends exactly at
its archive's size)::

    u32 0
    N x 6-byte record, read as a 48-bit little-endian number:
        bits 0-2   kind: 0 = member present, 7 = empty slot / end marker
        bits 3-26  start offset in the .pak, in 4-byte units
        bits 27-47 member size, in 4-byte units (room up to the next start
                   may be a little larger: that is alignment padding)
    the last record is the end marker: kind 7, offset = .pak size
    zero padding to a multiple of 4 bytes

Repacking keeps every unchanged member, its padding and the unused high
bits exactly, so an unedited archive rebuilds byte-identically.
"""
from __future__ import annotations

import struct


def index_name(base: str) -> str:
    """Name of the member list for archive ``base`` (no extension)."""
    if base.endswith("UnitCg") or base.endswith("UnitSst"):
        return base.replace("/pak/", "/rom_idx/") + ".rom_idx"
    # system/rom/JD_message_0 -> system/rom/JD_message_rom_0.idx
    head, _, tail = base.rpartition("_")
    if tail.isdigit() and ("JD_message" in base or "JH_" in base):
        return "%s_rom_%s.idx" % (head, tail)
    return base + "_rom.idx"


class Member:
    __slots__ = ("kind", "offset", "size", "room", "data", "raw_record")

    def __init__(self, kind, offset, size, room, data, raw_record):
        self.kind, self.offset, self.size, self.room = kind, offset, size, room
        self.data, self.raw_record = data, raw_record

    @property
    def empty(self):
        return self.kind == 7


class Pak:
    def __init__(self, header: int, members: list, end_record: int, tail: bytes, pak_size: int):
        self.header, self.members, self.end_record, self.tail = header, members, end_record, tail
        self.pak_size = pak_size
        self.alignment = 4

    @classmethod
    def from_files(cls, idx: bytes, pak: bytes) -> "Pak":
        if len(idx) < 10:
            raise ValueError("member list too small")
        header = struct.unpack_from("<I", idx, 0)[0]
        n = (len(idx) - 4) // 6
        values = [int.from_bytes(idx[4 + 6 * i:10 + 6 * i], "little") for i in range(n)]
        tail = idx[4 + 6 * n:]
        # The end marker is the record whose offset equals the archive size.
        last = n - 1
        while last >= 0 and ((values[last] >> 3) & 0xFFFFFF) * 4 != len(pak):
            last -= 1
        if last < 0:
            raise ValueError("no end marker matches the archive size")
        if any(v for v in values[last + 1:]):
            raise ValueError("data after the end marker")
        tail = idx[4 + 6 * (last + 1):]
        members = []
        for i in range(last):
            v = values[i]
            kind, off, size = v & 7, ((v >> 3) & 0xFFFFFF) * 4, (v >> 27) * 4
            nxt = ((values[i + 1] >> 3) & 0xFFFFFF) * 4
            if nxt < off or (kind == 0 and size > nxt - off):
                raise ValueError("member %d overlaps the next one" % i)
            members.append(Member(kind, off, size, nxt - off,
                                  pak[off:off + size] if kind == 0 else b"", v))
        p = cls(header, members, values[last], tail, len(pak))
        p._original_pak = pak
        # Largest power of two (4..512) that divides every member start: a
        # grown member is padded to it, so later members keep that alignment.
        align = 512
        for m in members:
            while align > 4 and m.offset % align:
                align //= 2
        p.alignment = align
        return p

    def build(self):
        """Return (idx_bytes, pak_bytes). Unchanged members keep their place."""
        pak = bytearray()
        records = []
        original = getattr(self, "_original_pak", b"")
        for m in self.members:
            start = len(pak)
            if start % 4:
                raise AssertionError("misaligned member")
            kind_bits = m.raw_record & 7
            if m.kind == 7:
                v = (m.raw_record & ~(0xFFFFFF << 3)) | ((start // 4) << 3)
                records.append(v)
                continue
            data = m.data
            room = len(data) + (-len(data) % self.alignment)
            pad = b"\0" * (room - len(data))
            if len(data) == m.size and data == original[m.offset:m.offset + m.size]:
                # Unchanged member: keep its padding even when it moved, so
                # members stay as aligned as the original archive had them.
                room = m.room
                pad = original[m.offset + m.size:m.offset + m.room]
            elif start == m.offset and len(data) <= m.room:
                # A member that shrank (or grew into its padding) keeps its
                # slot, so every later member stays where it was.
                room = m.room
                pad = b"\0" * (room - len(data))
            size_units = (len(data) + 3) // 4
            v = kind_bits | ((start // 4) << 3) | (size_units << 27)
            if (m.raw_record >> 3) & 0xFFFFFF == start // 4 and (m.raw_record >> 27) == size_units:
                v = m.raw_record
            records.append(v)
            pak += data + pad
        end = (self.end_record & ~(0xFFFFFF << 3)) | ((len(pak) // 4) << 3)
        records.append(end)
        idx = bytearray(struct.pack("<I", self.header))
        for v in records:
            idx += v.to_bytes(6, "little")
        idx += self.tail
        return bytes(idx), bytes(pak)
