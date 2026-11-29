"""Plan a strict ARM9 control-flow closure inside an observed loader copy."""
import hashlib

from arm9_callback_analysis import function_region
from arm9_inline_switch_inventory import _dispatch
from prepare_private_resident_links import branch_target, resident_sources
from private_overlay_loader_bridge import decoder_reader


def _return(word):
    word &= 0x0fffffff
    return word in (0x012fff1e,0x01a0f00e) or word & 0x0fff8000==0x08bd8000 and not word & (1<<13)


def closure(raw, load, pc, rows, known):
    indexed = {row['pc']: row for row in rows}
    if pc not in indexed or (pc, 'arm') in known:
        raise ValueError('missing observed ARM root inside copied window required')
    pending, selected, external, literals, boundaries = [pc], set(), set(), set(), set()
    while pending:
        root = pending.pop()
        if root in selected:
            continue
        def boundary(address):
            return address not in indexed or (address, 'arm') in known or address in selected
        result = function_region(indexed, root, 2048-len(selected), boundary=boundary)
        for edge in result['exits']:
            address = edge['pc']
            if edge['kind'] == 'boundary':
                boundaries.add(address)
                if address not in indexed and (address, 'arm') not in known:
                    external.add((address, 'arm'))
                continue
            # The decoder also marks other LDM-to-PC transfers as returns.
            if edge['kind'] == 'undefined' or not _return(indexed[address]['raw']):
                raise ValueError('unresolved copied ARM exit at %08x' % address)
        for call in result['calls']:
            target = branch_target(raw, load, call['pc'], 'arm')
            if call['indirect'] or target is None or target != (call['target'], 'arm'):
                raise ValueError('unresolved copied ARM call')
            if target in known:
                boundaries.add(target[0])
                continue
            if target[0] in indexed:
                pending.append(target[0])
            else:
                external.add(target)
        for row in result['rows']:
            address, op = row['pc'], row['op'].lower()
            if row['indirect'] and not _return(row['raw']):
                raise ValueError('unresolved copied ARM register branch')
            if row['undefined'] or row['cond']==15 or not row['raw'] or op not in {
                    'add','adc','sub','sbc','rsb','rsc','and','orr','eor','bic','mov','mvn',
                    'cmp','cmn','tst','teq','mul','mla','ldr','str','ldrh','strh','ldrsb','ldrsh',
                    'ldm','stm','b','bl','bx'}:
                raise ValueError('unsupported copied ARM instruction at %08x' % address)
            if op in ('ldm','stm') and row['brn']==15:
                raise ValueError('unsupported copied ARM block transfer with PC base')
            if op not in ('ldm','stm','b','bl','bx','cmp','cmn','tst','teq') and row['rd']==15 and (
                    row['raw'] & 0x0fffffff)!=0x01a0f00e:
                raise ValueError('unsupported copied ARM PC destination')
            if op=='b' and branch_target(raw,load,address,'arm')!=(row['target'],'arm'):
                raise ValueError('copied ARM branch target differs from its bytes')
            if op in ('ldr','str','ldrh','strh','ldrsb','ldrsh') and row['mrn']==15:
                if op!='ldr' or not row['pre'] or row['wb'] or row['mreg'] or row['byte']:
                    raise ValueError('unsupported copied ARM PC-relative access')
                slot = address+8+(row['moffset'] if row['add'] else -row['moffset'])
                if slot%4 or slot not in indexed:
                    raise ValueError('copied ARM literal outside witness')
                literals.add(slot)
            selected.add(address)
    if literals & (selected|boundaries):
        raise ValueError('copied ARM literal also reachable as code')
    return {(address,'arm') for address in selected}, external


def plan(package, meta, row, raw, image, configs, decoder):
    load, image_load = row['runtime_start'], meta['images'][0]['load']
    copies = {bank['id']:bank for bank in meta.get('extra_banks',[])}
    known = set()
    ranges=[]
    for path in configs:  # copied_config_sources has verified the exact loader-image bytes and relocation.
        if path.name=='cpu0.toml':
            name, data, base = 'authored_cpu0',image,image_load
        else:
            name=path.stem
            data,base=(package/(name+'.bin')).read_bytes(),copies[name]['runtime_start']
            ranges.append((base,base+len(data)))
        known.update(_dispatch(name,(package/(name+'_dispatch.c')).read_text(),data,base))
    first=(load+3)&~3
    digest=hashlib.sha256(decoder.read_bytes()).hexdigest()
    rows=decoder_reader(decoder,raw,load)(first,(load+len(raw)-first)//4)
    if hashlib.sha256(decoder.read_bytes()).hexdigest()!=digest:
        raise ValueError('copied ARM decoder changed during planning')
    entries, external = closure(raw,load,row['pc'],rows,known)
    if any(not image_load<=address<=image_load+len(image)-4 or
           row['source_start']!=load and any(lo<=address<end for lo,end in ranges)
           for address,_ in external):
        raise ValueError('unregistered copied ARM transfer outside witness')
    # Remaining exits can target the bound resident loader image. A same-address
    # overlay is a different source and cannot establish a resident registration.
    for name in resident_sources(meta):
        if not external:break
        if name!='authored_cpu0' and ((package/(name+'.bin')).read_bytes()!=image or
                copies[name]['runtime_start']!=image_load):
            raise ValueError('resident target bank differs from the loader image')
        external -= _dispatch(name,(package/(name+'_dispatch.c')).read_text(),image,image_load)
    if external:
        raise ValueError('unregistered copied ARM transfer outside witness')
    return entries,digest
