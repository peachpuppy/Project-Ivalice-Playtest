"""Build tiny, hand-made DS cartridge images for tests (no game data).

The image has a header, a fake ARM9 and ARM7 binary, an ARM9 overlay table,
an FNT with nested folders, a FAT and the file bytes, laid out the same way
as a retail cartridge (512-byte alignment, overlays first in the FAT).
"""
import struct

ALIGN = 0x200


def _align(n, a=ALIGN):
    return (n + a - 1) // a * a


def build_fnt(paths):
    """paths: list of 'dir/sub/name' in file-id order (ids start at first_id).

    Files must be grouped so that every folder's files are consecutive in
    the given order, as NitroFS requires; the builder sorts nothing.
    Returns (fnt_bytes, {path: index_in_paths}).
    """
    folders = {"": []}           # folder path -> ordered child entries
    order = [""]
    for p in paths:
        parts = p.split("/")
        for depth in range(1, len(parts)):
            parent = "/".join(parts[:depth - 1])
            here = "/".join(parts[:depth])
            if here not in folders:
                folders[here] = []
                order.append(here)
                folders[parent].append(("dir", parts[depth - 1], here))
        folders["/".join(parts[:-1])].append(("file", parts[-1], p))
    ids = {f: i for i, f in enumerate(order)}
    return folders, order, ids


def build_image(files, overlays=(), first_id=None, arm9=b"\x00" * 64, arm7=b"\x00" * 32,
                capacity_shift=0):
    """files: list of (path, bytes). overlays: list of bytes (ARM9 overlays).

    Returns the image as bytes. File ids: overlays 0..k-1, then files in
    the given order.
    """
    paths = [p for p, _ in files]
    folders, order, ids = build_fnt(paths)
    nover = len(overlays)
    # Assign file ids: files appear in the FNT folder by folder, so the id of
    # a file is decided by walking folders in order.
    next_id = nover
    first_file = {}
    file_ids = {}
    for folder in order:
        first_file[folder] = next_id
        for kind, name, full in folders[folder]:
            if kind == "file":
                file_ids[full] = next_id
                next_id += 1
    # FNT bytes.
    main = bytearray()
    subs = []
    sub_offset = 8 * len(order)
    for folder in order:
        sub = bytearray()
        for kind, name, full in folders[folder]:
            raw = name.encode("ascii")
            if kind == "file":
                sub += bytes([len(raw)]) + raw
            else:
                sub += bytes([0x80 | len(raw)]) + raw + struct.pack("<H", 0xF000 | ids[full])
        sub += b"\0"
        parent = len(order) if folder == "" else 0xF000 | ids["/".join(folder.split("/")[:-1])]
        main += struct.pack("<IHH", sub_offset, first_file[folder], parent)
        subs.append(sub)
        sub_offset += len(sub)
    fnt = bytes(main) + b"".join(subs)
    # Layout.
    data_by_id = {i: overlays[i] for i in range(nover)}
    for p, b in files:
        data_by_id[file_ids[p]] = b
    count = next_id
    pos = 0x4000
    arm9_off = pos; pos = _align(pos + len(arm9))
    ovt_off = pos; ovt = bytearray(); pos = _align(pos + 32 * nover) if nover else pos
    arm7_off = pos; pos = _align(pos + len(arm7))
    fnt_off = pos; pos = _align(pos + len(fnt))
    fat_off = pos; pos = _align(pos + 8 * count)
    fat = bytearray()
    body = {}
    for fid in range(count):
        b = data_by_id[fid]
        fat += struct.pack("<II", pos, pos + len(b))
        body[pos] = b
        pos = _align(pos + len(b)) if b else pos
    for i in range(nover):
        start = struct.unpack_from("<I", fat, 8 * i)[0]
        ovt += struct.pack("<8I", i, 0x02100000 + 0x1000 * i, len(overlays[i]), 0, 0, 0, i, 0)
    total = pos
    image = bytearray(_align(total, 0x1000))
    header = bytearray(0x200)
    header[0:12] = b"TESTIMAGE\0\0\0"
    header[12:16] = b"TEST"
    header[0x14] = capacity_shift
    struct.pack_into("<4I", header, 0x20, arm9_off, 0x02000800, 0x02000000, len(arm9))
    struct.pack_into("<4I", header, 0x30, arm7_off, 0x02380000, 0x02380000, len(arm7))
    struct.pack_into("<4I", header, 0x40, fnt_off, len(fnt), fat_off, len(fat))
    struct.pack_into("<4I", header, 0x50, ovt_off if nover else 0, 32 * nover, 0, 0)
    struct.pack_into("<I", header, 0x80, total)
    struct.pack_into("<I", header, 0x84, 0x4000)
    image[0:0x200] = header
    image[arm9_off:arm9_off + len(arm9)] = arm9
    image[ovt_off:ovt_off + len(ovt)] = ovt
    image[arm7_off:arm7_off + len(arm7)] = arm7
    image[fnt_off:fnt_off + len(fnt)] = fnt
    image[fat_off:fat_off + len(fat)] = fat
    for off, b in body.items():
        image[off:off + len(b)] = b
    return bytes(image), file_ids
