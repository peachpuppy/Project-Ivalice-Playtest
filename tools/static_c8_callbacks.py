"""Recover ARM callback pointers passed to the observed resident object+0xC8 setter."""
from functools import partial
import hashlib
import re
import struct

import arm9_emitted_callback_rows as emitted
import arm9_inline_switch_inventory as inventory
import arm9_r2_callbacks as callers
import static_field_callbacks as fields
import static_signed_switch as shared
from static_task_callbacks import caller_windows


ORIGINS = ('reviewed_r2_callback_cfg_entry', 'static_field_callback_cfg_entry')
PROOF = 'arm9_observed_object_callback_field_c8_v1'
# Reviewed complete resident consumer, including its loop and literals, plus
# the authoritative emitted rows for field load, spill, reload, call and setter.
CONSUMER_SHA = '9ba9bf42ac980f08455d7c62aa1c48ffb31081f0bf3d026a3c4b628048f23ea5'
EMISSION_SHA = 'f4d0cd3b31c708b390245d56222b33fa36644046472c2326fd9915728dcb4dd6'
SETTER = struct.pack('<3I', 0xe3500000, 0x158010c8, 0xe12fff1e)


def bind_consumer(image, resident, trace):
    if len(trace) < 6:
        raise ValueError('missing observed object callback transfer')
    call = int(trace[-1][1], 16)
    pcs = [call-20+4*i for i in range(6)]
    start = call-0x144
    offset = start-resident
    if ([(cpu,int(pc,16),mode) for cpu,pc,mode in trace[-6:]] != [(b'0',pc,b'ARM') for pc in pcs]
            or start%4 or not 0 <= offset <= len(image)-0x288
            or hashlib.sha256(image[offset:offset+0x288]).hexdigest() != CONSUMER_SHA):
        raise ValueError('observed object+0xC8 consumer differs')
    return call


def bind_emission(package, meta, image, call, setter):
    resident = meta['images'][0]['load']
    offset = setter-resident
    if setter%4 or not 0 <= offset <= len(image)-12 or image[offset:offset+12] != SETTER:
        raise ValueError('conditional object+0xC8 setter differs')
    pcs = [call-0x138, call-0x128, call-16, call, setter, setter+4, setter+8]
    parts, owners = {}, {}
    for bank in meta['extra_banks']:
        if (bank.get('cpu') != 0 or bank.get('source_kind') != 'resident_initial_image'
                or bank.get('source_image') != 0 or bank.get('runtime_start') != resident):
            continue
        name = bank['id']
        dispatch = inventory._file(package,name+'_dispatch.c').read_text()
        hits = [pc for pc in pcs if f'{{0x{pc:08X}u, 0u,' in dispatch]
        if not hits:
            continue
        if inventory._file(package,name+'.bin').read_bytes() != image:
            raise ValueError('resident callback bank image differs')
        table = inventory.links._code_mask(dispatch)[0]
        known = inventory._dispatch(name,table,image,resident,bank['entry_count'])
        source = inventory._file(package,name+'.c').read_text()
        for pc in hits:
            fn = f'{name}_dev_{pc:x}_arm'
            owner = re.findall(r'^    \{0x'+f'{pc:08X}'+r'u, 0u, (\w+), &g_validation_\w+\},$',table,re.M)
            if pc in parts or (pc,'arm') not in known or owner != [fn]:
                raise ValueError('unique validated resident callback row required')
            bodies = re.findall(r'^void '+fn+r'\(void\) \{.*?^\}',source,re.M|re.S)
            if len(bodies) != 1:
                raise ValueError('unique emitted resident callback function required')
            parts[pc] = inventory.links._compact(inventory.links._code_mask(bodies[0])[0]).replace(fn,'resident_row')
            owners[pc] = name
    if set(parts) != set(pcs) or hashlib.sha256('\n'.join(parts[p] for p in pcs).encode()).hexdigest() != EMISSION_SHA:
        raise ValueError('reviewed resident callback emission differs')
    return [dict(address=p,bank=owners[p]) for p in pcs]


def certify(site, raw, load, rows, known):
    first, call = site['load'], site['call']
    pcs = list(range(first,call+1,4))
    if (len(pcs) not in (2,3) or any(p not in rows or (p,'arm') not in known for p in pcs)
            or len({rows[p][0] for p in pcs}) != 1 or any(rows[p][2] != p+4 for p in pcs[:-1])
            or emitted.literal(raw,load,first,1,rows[first]) != (site['slot'],site['target'])
            or not emitted.registration_call(rows[call],call,site['factory'])):
        return None
    if len(pcs)==3:
        middle = pcs[1]
        op = emitted.word(raw,load,middle)
        base, offset = (op>>16)&15, op&4095
        # Only the actual unconditional word store of R0 through a saved
        # register. It preserves R0 and R1 up to the setter call.
        if (op&0xfff0f000 != 0xe5800000 or not 4<=base<=11 or offset%4
                or not callers._store_matches(rows[middle],middle,base,0,offset,4)):
            return None
    return dict(site,function=rows[first][0])


def group(package,meta,root,image,sources,overlays,*,anchor,setter,ancestors,cache):
    first = sources[0]
    if setter is None and callers.identity(first) != anchor['identity']:
        return None
    raw = inventory._file(package,first['id']+'.bin').read_bytes()
    ident = callers._bind_bank(first,raw)
    load,resident = ident['runtime_start'],meta['images'][0]['load']
    if load < resident+len(image) and resident < load+len(raw):
        return None
    target = anchor['observed_target'] if setter is None else None
    windows = [s for s in caller_windows(raw,load,resident,len(image),target=target,factory=setter)
               if s['call']-s['load'] in (4,8)
               and image[s['factory']-resident:s['factory']-resident+12] == SETTER]
    if not windows:
        return None
    known,names = shared.registrations(package,raw,ident,overlays)
    pending = [s for s in windows if setter is None or (s['target'],'arm') not in known]
    sites,proofs = [],[]
    for bank in sources:
        name=bank['id']
        dispatch=inventory._file(package,name+'_dispatch.c').read_text()
        starts=[s for s in pending if f"{{0x{s['load']:08X}u, 0u," in dispatch]
        if not starts:
            continue
        rows,proof=shared.loader_source(package,root,image,meta,bank,raw,known,source_kinds=ORIGINS,
                                        ancestors=ancestors,proof_cache=cache)
        found=[dict(result,bank=name) for site in starts if (result:=certify(site,raw,load,rows,known))]
        if found:
            sites.extend(found)
            proofs.append(proof)
    if sites:
        targets=sorted({s['target'] for s in sites})
        return dict(identity=dict(cpu=0,source_kind='owned_rom_overlay',**ident),proof_kind=PROOF,
                    execution='UNOBSERVED',registration_banks=names,source_proofs=proofs,sites=sites,
                    novelty_known=True,novel_case_count=len(targets),
                    novel_case_roots=[dict(address=p,mode='arm') for p in targets])


def inspect(package,meta,root,anchor_bank,*,ancestors=(),proof_cache=None):
    if package in ancestors or len(ancestors)>=16:
        raise ValueError('object callback proof parent cycle/depth')
    if proof_cache is None:
        proof_cache={}
    image=inventory._file(package,'image0.bin').read_bytes()
    anchor,trace=fields.observed_anchor(package,meta,root,image,anchor_bank,ancestors=ancestors,cache=proof_cache)
    call=bind_consumer(image,meta['images'][0]['load'],trace)
    def scan(setter):
        visit=partial(group,anchor=anchor,setter=setter,ancestors=ancestors,cache=proof_cache)
        return shared.loader_inventory(package,meta,root,visit,source_kinds=ORIGINS)
    witness=scan(None)
    if witness['deferred'] or len(witness['groups'])!=1:
        raise ValueError('one positively rooted writer of the observed object callback required')
    actual,=witness['groups']
    setters={s['factory'] for s in actual['sites']}
    if len(setters)!=1:
        raise ValueError('ambiguous setter for the observed object callback')
    setter=setters.pop()
    rows=bind_emission(package,meta,image,call,setter)
    anchor.update(consumer=call,setter=setter,consumer_sha256=CONSUMER_SHA,emission_sha256=EMISSION_SHA,
                  resident_rows=rows,writer_sites=actual['sites'],writer_proofs=actual['source_proofs'])
    result=scan(setter)
    for item in result['groups']:
        item['family_anchor']=anchor
    return result
