"""Recover same-overlay ARM handlers registered for a constant IPC FIFO channel."""
from functools import partial
import hashlib
import mmap
import re
import struct

import arm9_emitted_callback_rows as emitted
import arm9_inline_switch_inventory as inventory
import arm9_r2_callbacks as callers
import static_signed_switch as shared


ORIGINS = ('static_field_callback_cfg_entry',)
GUEST_DIGEST = '770bf589457a44119f80817656aaf9c793b5411a39d7f4884f0e3eb62cff227a'
EMITTED_DIGEST = '527503bdbd172ed93d2d408bade02ef06311c01ef22aa6e521362ddc6964c0ff'


def _declaration_range(table, prefix, suffix, rows):
    """Read one bounded sequence of definitions, either byte arrays or descriptors."""
    first = table.find(prefix + rows[0][2] + suffix)
    if first < 0:
        raise ValueError('resident FIFO validation region missing')
    last = table.find(prefix + rows[-1][2] + suffix, first, first+131072)
    end = table.find(b'};',last,last+256) if last >= 0 else -1
    if end < 0:
        raise ValueError('resident FIFO validation region missing')
    code = inventory.links._code_mask(table[first:end+2].decode())[0]
    return inventory.links._compact(code).encode()


def bind_resident(package, image, base):
    # This reviewed resident range installs R1 at table[R0]. Its FIFO reader
    # extracts the tag from bits 0..4, loads the same table and calls the
    # non-null entry with tag, message >> 6, and the flag in bit 5.
    setter, end = base + 0xac2c, base + 0xae3c
    if hashlib.sha256(image[0xac2c:0xae3c]).hexdigest() != GUEST_DIGEST:
        raise ValueError('original FIFO installation and receive functions differ')
    name = 'authored_cpu0'
    def head(pc):
        return f'void {name}_dev_{pc:x}_arm(void) {{'.encode()
    with inventory._file(package, name+'.c').open('rb') as fp, mmap.mmap(fp.fileno(), 0, access=mmap.ACCESS_READ) as code:
        a = code.find(head(setter))
        b = code.find(head(end), max(a, 0), max(a, 0) + 1000000)
        if a < 0 or b < 0:
            raise ValueError('resident FIFO emission missing')
        body = inventory.links._compact(inventory.links._code_mask(code[a:b].decode())[0])
        if hashlib.sha256(body.encode()).hexdigest() != EMITTED_DIGEST:
            raise ValueError('resident FIFO executable effects differ')
    # Bind every executable registration in this range to its owning native
    # function and its four original guest bytes. Literal pool rows are also
    # present in this authoritative bank and are included in the check.
    with inventory._file(package, name+'_dispatch.c').open('rb') as fp, mmap.mmap(fp.fileno(), 0, access=mmap.ACCESS_READ) as table:
        header = b'const NdsDispatchEntry g_dispatch_authored_cpu0[] = {'
        begin = table.find(header)
        limit = table.find(b'\n};',begin) if begin >= 0 else -1
        if limit < 0 or table.find(header,begin+1) >= 0:
            raise ValueError('unique resident FIFO dispatch table required')
        a = table.find(f'    {{0x{setter:08X}u, 0u, '.encode(),begin,limit)
        b = table.find(f'    {{0x{end:08X}u, 0u, '.encode(),max(a,0),min(limit,max(a,0)+65536))
        if a < 0 or b < 0:
            raise ValueError('resident FIFO dispatch rows missing')
        code = inventory.links._code_mask(table[a:b].decode())[0].encode()
        rows = re.findall(rb'^    \{0x([0-9A-F]+)u, 0u, (\w+), &(\w+)\},\r?$', code, re.M)
        if [int(row[0],16) for row in rows] != list(range(setter,end,4)):
            raise ValueError('incomplete resident FIFO dispatch range')
        # The generator emits all arrays, then all descriptors. On the real
        # bank these regions are megabytes apart and interleave ARM/Thumb rows.
        arrays = _declaration_range(table,b'static const uint8_t ',b'_bytes[] =',rows)
        guards = _declaration_range(table,b'static const NdsStaticValidation ',b' =',rows)
        for address, function, guard in rows:
            pc = int(address,16)
            expected = image[pc-base:pc-base+4]
            data = b''.join(f'0x{x:02X}u,'.encode() for x in expected)
            if (function != f'{name}_dev_{pc:x}_arm'.encode() or
                    arrays.count(b'staticconstuint8_t'+guard+b'_bytes[]={'+data+b'};') != 1 or
                    guards.count(b'staticconstNdsStaticValidation'+guard+b'={0x'+address+b'u,4u,'+guard+b'_bytes,0,0u};') != 1):
                raise ValueError('resident FIFO registration, owner or validation bytes differ')
    return dict(setter=setter, receive_call=base+0xadcc, original_sha256=GUEST_DIGEST,
                emitted_sha256=EMITTED_DIGEST, table_address=emitted.word(image,base,base+0xac70))


def windows(raw, base, setter):
    for offset in range(0,len(raw)-11,4):
        literal, tag, call = struct.unpack_from('<3I',raw,offset)
        if literal&0xff7ff000 != 0xe51f1000 or tag&0xffffffe0 != 0xe3a00000 or call>>24 != 0xeb:
            continue
        pc = base+offset
        if inventory.links.branch_target(raw,base,pc+8,'arm') != (setter,'arm'):
            continue
        slot = pc+8+(literal&4095)*(1 if literal&0x800000 else -1)
        if slot%4 or not base <= slot <= base+len(raw)-4 or pc<=slot<pc+12:
            continue
        target = emitted.word(raw,base,slot)
        channel = tag&31
        if channel and not target%4 and base<=target<=base+len(raw)-4 and target!=slot and not pc<=target<pc+12:
            yield dict(load=pc,channel=channel,slot=slot,target=target,setter=setter)


def certify(site,raw,base,rows,known):
    pc = site['load']
    pcs = (pc,pc+4,pc+8)
    if any(p not in rows or (p,'arm') not in known for p in pcs):
        return False
    return (len({rows[p][0] for p in pcs}) == 1 and rows[pc][2] == pc+4 and rows[pc+4][2] == pc+8
            and emitted.literal(raw,base,pc,1,rows[pc]) == (site['slot'],site['target'])
            and emitted.immediate(raw,base,pc+4,0,rows[pc+4]) == site['channel']
            and emitted.registration_call(rows[pc+8],pc+8,site['setter']))


def group(package,meta,root,image,sources,overlays,*,family,ancestors,cache):
    first = sources[0]
    raw = inventory._file(package,first['id']+'.bin').read_bytes()
    identity = callers._bind_bank(first,raw)
    base = identity['runtime_start']
    resident = meta['images'][0]['load']
    if base < resident+len(image) and resident < base+len(raw):
        return None
    candidates = list(windows(raw,base,family['setter']))
    if not candidates:
        return None
    known, names = shared.registrations(package,raw,identity,overlays)
    candidates = [s for s in candidates if (s['target'],'arm') not in known]
    sites, proofs = [], []
    for bank in sources:
        name = bank['id']
        dispatch = inventory._file(package,name+'_dispatch.c').read_text()
        pending = [s for s in candidates if f"{{0x{s['load']:08X}u, 0u," in dispatch]
        if not pending:
            continue
        rows,proof = shared.loader_source(package,root,image,meta,bank,raw,known,
                                           source_kinds=ORIGINS,ancestors=ancestors,proof_cache=cache)
        found = [dict(s,bank=name,function=rows[s['load']][0]) for s in pending if certify(s,raw,base,rows,known)]
        if found:
            sites.extend(found)
            proofs.append(proof)
    if sites:
        targets = sorted({s['target'] for s in sites})
        return dict(identity=dict(cpu=0,source_kind='owned_rom_overlay',**identity),
                    proof_kind='arm9_ipc_fifo_channel_callback_v1',execution='UNOBSERVED',
                    family=family,source_proofs=proofs,registration_banks=names,sites=sites,
                    novelty_known=True,novel_case_count=len(targets),
                    novel_case_roots=[dict(address=p,mode='arm') for p in targets])


def inspect(package,meta,root,*,ancestors=(),proof_cache=None):
    package = inventory.links.checked(package,root)
    if package in ancestors or len(ancestors)>=16:
        raise ValueError('FIFO callback proof parent cycle/depth')
    image = inventory._file(package,'image0.bin').read_bytes()
    family = bind_resident(package,image,meta['images'][0]['load'])
    scan = partial(group,family=family,ancestors=ancestors,cache={} if proof_cache is None else proof_cache)
    return shared.loader_inventory(package,meta,root,scan,source_kinds=ORIGINS)
