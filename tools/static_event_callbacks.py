"""Recover original ARM event callbacks from the reviewed overlay registration sites."""
import hashlib
import struct

import arm9_inline_switch_inventory as inventory
import static_field_callbacks as field
from static_signed_switch import registrations


# Reviewed registration wrappers, dispatch code and the original status
# handler from the same overlay. Bind executable C and dispatch tables as
# well as source bytes; a literal in another overlay is insufficient.
PAYLOAD = 'f3c20ccb1534e3e7db94506ae3d436b0a1b18b92ad01b1137f8addc97721d7e9'
SOURCES = {
    'copy_cpu0_329': ('6e678928f86c42de8e1860e452238ce2947a3395bc16ae68306705eec7f72c9d',
                      '75a7d095d4a17cc25c604e9c09cb89131756e46c218f50f8a082173e288cca9c'),
    'copy_cpu0_337': ('6fd579581de7791d65ee00ece464403990890865ea54f94825af502d352f7c18',
                      'fe52b8737dde8ff8e7a7587ea94613bd7695b62782dd53ee2f8604768a92fea3'),
    'copy_cpu0_340': ('c5b3cf653cb98df2d581d59eb7557a1439b3719a7bfbcbf0f2c7e92bfe41e3e9',
                      '6d4132d4ced3d585d9ba3ed3ae9674dc94166e731ff42e48cee8e84176320cef'),
}

# Selector, callback argument register, literal load, registration call,
# and wrapper. The ordinary wrappers forward the saved argument to the
# indexed setter (context + 0x18 + selector*4). Type 0x80 has a separate
# setter and call site at context + 0xC8.
SITES = (
    (0, 1, 0x02135A70, 0x02135A78, 0x02136BC8),
    (1, 0, 0x021355BC, 0x021355C0, 0x02136C24),
    (2, 0, 0x02135D88, 0x02135D8C, 0x02136C5C),
    (7, 0, 0x02134A44, 0x02134A4C, 0x02136C9C),
    (16, 0, 0x02134DE0, 0x02134DE4, 0x02137468),
    (16, 0, 0x021354FC, 0x02135500, 0x02137468),
    (128, 0, 0x02134158, 0x0213415C, 0x02136734),
    (128, 0, 0x02135AC4, 0x02135AC8, 0x02136734),
)


def registration(raw, base, site, registered):
    selector, reg, load, call, wrapper = site
    def word(pc):
        if pc % 4 or not base <= pc <= base + len(raw) - 4:
            raise ValueError('event registration outside original overlay')
        return struct.unpack_from('<I', raw, pc-base)[0]
    if call-load not in (4,8) or not all((pc, 'arm') in registered
                                         for pc in (*range(load,call+4,4),wrapper)):
        raise ValueError('event registration not compiled')
    literal = word(load)
    if literal & 0xff7ff000 != 0xe51f0000 | reg << 12:
        raise ValueError('callback argument is not an unconditional ARM PC-relative word load')
    slot = load+8 + (literal & 4095) * (1 if literal & 0x800000 else -1)
    if load <= slot <= call:
        raise ValueError('callback literal overlaps the registration')
    target = word(slot)
    branch = word(call)
    offset = (branch & 0xffffff) << 2
    if offset & 0x02000000:
        offset -= 0x04000000
    if branch >> 24 != 0xeb or call+8+offset != wrapper:
        raise ValueError('event registration call differs')
    if target % 4 or not base <= target <= base+len(raw)-4 or target == slot or load <= target <= call:
        raise ValueError('invalid same-overlay ARM callback')
    return dict(selector=selector, register=reg, load=load, slot=slot, target=target,
                call=call, wrapper=wrapper)


def inspect(package, meta, root, anchor_bank, *, ancestors=(), proof_cache=None):
    package = inventory.links.checked(package,root)
    if package.parent != root or package in ancestors or len(ancestors) >= 16:
        raise ValueError('event callback parent outside bounded lineage')
    image = inventory._file(package,'image0.bin').read_bytes()
    anchor, trace = field.observed_anchor(package,meta,root,image,anchor_bank,ancestors=ancestors,cache=proof_cache)
    identity = anchor['identity']
    base = identity['runtime_start']
    arm9 = [(int(pc,16), mode) for cpu,pc,mode in trace if cpu == b'0']
    observed = [0x02136418,0x0213641c,0x02136420,0x02136424,0x02136428,0x0213642c,
                0x02136454,0x02136458,0x0213645c,0x02136460,0x02136464]
    if (identity['overlay_sha256'] != PAYLOAD or (base,identity['size']) != (0x02132FC0,21024)
            or arm9[-len(observed):] != [(pc,b'ARM') for pc in observed]):
        raise ValueError('reviewed original indexed event transfer required')
    raw = inventory._file(package,anchor_bank+'.bin').read_bytes()
    overlays = [bank for bank in meta['extra_banks']
                if bank.get('cpu') == 0 and bank.get('source_kind') == 'owned_rom_overlay']
    known, banks = registrations(package,raw,identity,overlays)
    for bank, fingerprints in SOURCES.items():
        if bank not in banks:
            raise ValueError('reviewed event source bank missing')
        for ext, expected in zip(('.c','_dispatch.c'), fingerprints):
            source = inventory._file(package,bank+ext).read_bytes().replace(b'\r\n', b'\n')
            if hashlib.sha256(source).hexdigest() != expected:
                raise ValueError('reviewed event registration or dispatch emission differs')
    sites = [registration(raw,base,site,known) for site in SITES]
    if sites[0]['target'] != anchor['observed_target'] or (sites[0]['target'],'arm') not in known:
        raise ValueError('selector-zero registration does not match the observed call')
    novel = sorted({site['target'] for site in sites if (site['target'],'arm') not in known})
    groups = []
    if novel:
        groups.append(dict(identity=dict(cpu=0,source_kind='owned_rom_overlay',**identity),
            proof_kind='arm9_indexed_event_callbacks_v1', execution='UNOBSERVED',
            family_anchor=anchor, registration_banks=banks,
            source_digests={name: list(pair) for name,pair in SOURCES.items()}, sites=sites,
            novelty_known=True, novel_case_count=len(novel),
            novel_case_roots=[dict(address=pc,mode='arm') for pc in novel]))
    return dict(groups=groups,deferred=[],novelty_complete=True)
