"""Prove the paired 0x44/0x48 object callbacks registered in retained ARM task banks."""
from functools import partial
import hashlib
import struct

from arm9_inline_switch_patterns import TASK_PATTERNS
import static_field_callbacks as fields


SOURCE_KIND = 'static_field_callback_cfg_entry'
PROOF_KIND = 'arm9_task_paired_object_fields_44_48_v1'
# Reviewed scheduler. It conditionally calls object+0x44, updates that task's
# saved context and conditionally calls object+0x48, both with the same R9.
SCHEDULER_SHA256 = '332c9c0dcf05428adb110d51883ae564954c154703e6175b2ff77bccedf51634'


def bind_scheduler(image, resident, anchor):
    first = anchor['consumer'] - 0x2c
    off = first - resident
    setter44 = anchor['setter'] - 8
    setter_off = setter44 - resident
    if (first % 4 or not 0 <= off <= len(image)-0x40
            or hashlib.sha256(image[off:off+0x40]).hexdigest() != SCHEDULER_SHA256):
        raise ValueError('paired scheduler consumers differ from the observed 0x48 path')
    if (setter44 % 4 or not 0 <= setter_off <= len(image)-16
            or image[setter_off:setter_off+16] != struct.pack('<4I',0xe5801044,0xe12fff1e,0xe5801048,0xe12fff1e)):
        raise ValueError('paired field setters do not match their respective consumer fields')
    return dict(consumer44=first, consumer48=anchor['consumer'], setter44=setter44,
                setter48=anchor['setter'], scheduler_sha256=SCHEDULER_SHA256)


def paired_windows(raw, load, image, resident, family):
    after = {s['load']:s for s in fields._windows(raw,load,image,resident,family['setter48'])}
    for first in fields._windows(raw,load,image,resident,family['setter44'],field=0x44):
        second = after.get(first['load']+12)
        if second is None or first['object_register'] != second['object_register']:
            continue
        # Neither literal nor either target may be an instruction of this pair,
        # or reuse a data word as code. Each field has its own literal and body.
        addresses = [s[k] for s in (first,second) for k in ('target','literal_slot')]
        if len(set(addresses)) != 4 or any(first['load'] <= x <= second['call'] for x in addresses):
            continue
        yield first, second


def certified_pair(pair, raw, load, rows, known):
    if not all(fields._certify(s,raw,load,rows,known) for s in pair):
        return False
    first, second = pair
    # The first registration call ends one emitted function. Its normal
    # return must reach the second writer without changing the object register.
    call, nxt = f"{first['call']:08X}", f"{second['load']:08X}"
    link = f'runtime_link_call(&_lnk_{call}_c);}}'
    tail = (f'if(runtime_unwinding())return;if(g_cpu.R[15]!=0x{nxt}u){{runtime_call_cancel_return(0x{nxt}u);return;}}'
            f'g_cpu.R[15]=0x{nxt}u;runtime_tick(g_nds_active==NDS_ARM9?'
            f'arm9_cycle_combine(_code_{call},_data_{call},_int_{call},0u):'
            f'arm7_cycle_combine(_cyc_{call},_data_{call},0u,(_int_{call}!=0u)));if(runtime_unwinding())return;'
            f'g_cpu.R[15]=0x{nxt}u;{{staticNdsLinkSlot_lnk_{nxt}_f={{0,0u,0x{nxt}u,0}};'
            f'runtime_link_fallthrough(&_lnk_{nxt}_f);}}return;')
    return rows[first['call']][1].partition(link)[2] == tail


def _scan(package, meta, root, image, sources, overlays, *, anchor, family, ancestors, cache):
    inventory, loader = fields.inventory, fields.loader
    bank = sources[0]
    raw = inventory._file(package,bank['id']+'.bin').read_bytes()
    identity = fields.callers._bind_bank(bank,raw)
    load, resident = identity['runtime_start'], meta['images'][0]['load']
    if load < resident+len(image) and resident < load+len(raw):
        return None
    windows = list(paired_windows(raw,load,image,resident,family))
    if not windows:
        return None
    known, names = loader.registrations(package,raw,identity,overlays)
    pending = [pair for pair in windows if any((s['target'],'arm') not in known for s in pair)]
    sites, proofs, targets = [], [], set()
    for source in sources:
        name = source['id']
        report = inventory._json(inventory.links.checked(source['evidence'],root))
        if report.get('case_pattern') not in TASK_PATTERNS:
            continue
        dispatch = inventory._file(package,name+'_dispatch.c').read_text()
        starts = [pair for pair in pending if all(f"{{0x{s['load']:08X}u, 0u," in dispatch for s in pair)]
        if not starts:
            continue
        rows, proof = loader.loader_source(package,root,image,meta,source,raw,known,
                                           source_kinds=(SOURCE_KIND,),ancestors=ancestors,proof_cache=cache)
        matched = False
        for first, second in starts:
            if not certified_pair((first,second),raw,load,rows,known):
                continue
            sites.append(dict(bank=name, field44=dict(first,function=rows[first['load']][0]),
                              field48=dict(second,function=rows[second['load']][0])))
            targets.update(s['target'] for s in (first,second) if (s['target'],'arm') not in known)
            matched = True
        if matched:
            proofs.append(proof)
    if sites:
        return dict(identity=dict(cpu=0,source_kind='owned_rom_overlay',**identity),proof_kind=PROOF_KIND,
                    execution='UNOBSERVED',registration_banks=names,source_proofs=proofs,sites=sites,
                    family=family,family_anchor=anchor,novelty_known=True,novel_case_count=len(targets),
                    novel_case_roots=[dict(address=pc,mode='arm') for pc in sorted(targets)])


def inspect(package,meta,root,anchor_bank,*,ancestors=(),proof_cache=None):
    package = fields.inventory.links.checked(package,root)
    if package in ancestors or len(ancestors)>=16:
        raise ValueError('paired task field proof parent cycle/depth')
    image = fields.inventory._file(package,'image0.bin').read_bytes()
    cache = {} if proof_cache is None else proof_cache
    anchor = fields.family_anchor(package,meta,root,image,anchor_bank,ancestors=ancestors,cache=cache)
    family = bind_scheduler(image,meta['images'][0]['load'],anchor)
    fields._resident_rows(package,family['setter44'],field=0x44)
    scan = partial(_scan,anchor=anchor,family=family,ancestors=ancestors,cache=cache)
    return fields.loader.loader_inventory(package,meta,root,scan,source_kinds=(SOURCE_KIND,))
