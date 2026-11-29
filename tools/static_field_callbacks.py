"""Prove literal ARM callbacks installed by a retained field setter, from loader roots."""
import functools
import hashlib
import mmap
import re
import struct

import arm9_emitted_callback_rows as emitted
import arm9_inline_switch_inventory as inventory
import arm9_r2_callbacks as callers
import static_signed_switch as loader


PROOF_KIND = 'arm9_loader_r1_object_callback_field_48_v1'
SETTER = struct.pack('<2I', 0xe5801048, 0xe12fff1e)
CONSUMER = struct.pack('<5I', 0xe5991048, 0xe3510000, 0x0a000001, 0xe1a00009, 0xe12fff31)


def _setter_body(pc, returns, field=0x48):
    """Exact executable body of the pinned authoritative one-instruction rows."""
    h, nxt = f'{pc:08X}', f'{pc+4:08X}'
    if returns:
        effect = (f'uint32_t_bxt_{h}=g_cpu.R[14];g_cpu.R[15]=_bxt_{h}&((_bxt_{h}&1u)?~1u:~3u);'
                  f'if(_bxt_{h}&1u)g_cpu.cpsr|=CPSR_T_BIT;elseg_cpu.cpsr&=~CPSR_T_BIT;'
                  f'runtime_tick(g_nds_active==NDS_ARM9?arm9_refill_cycles(_bxt_{h}):arm7_refill_cycles(_bxt_{h}));'
                  'if(runtime_unwinding())return;if(runtime_call_should_return(g_cpu.R[15]))return;'
                  f'runtime_live_transfer(0x{h}u,_bxt_{h},NDS_LIVE_TRANSFER_BX);'
                  f'runtime_dispatch_with_exchange(_bxt_{h});return;')
    else:
        effect = (f'uint32_t_base_{h}=g_cpu.R[0];uint32_t_off_{h};_off_{h}=0x{field:08X}u;'
                  f'uint32_t_ea_{h}=_base_{h}+_off_{h};uint32_t_post_{h}=_base_{h}+_off_{h};'
                  f'{{uint32_t_m=runtime_mem_cycles(_ea_{h},4u,0u);_cyc_{h}+=_m;_data_{h}+=_m;}}'
                  f'runtime_trace_event(RUNTIME_TRACE_MEM_WRITE,0x{h}u,_ea_{h}&~3u,g_cpu.R[1],4u);'
                  f'bus_write_u32(_ea_{h}&~3u,g_cpu.R[1]);')
    tail = (f'g_cpu.R[15]=0x{nxt}u;runtime_tick(g_nds_active==NDS_ARM9?'
            f'arm9_cycle_combine(_code_{h},_data_{h},_int_{h},{int(not returns)}u):'
            f'arm7_cycle_combine(_cyc_{h},_data_{h},0u,(_int_{h}!=0u)));if(runtime_unwinding())return;'
            f'g_cpu.R[15]=0x{nxt}u;{{staticNdsLinkSlot_lnk_{nxt}_f={{0,0u,0x{nxt}u,0}};'
            f'runtime_link_fallthrough(&_lnk_{nxt}_f);}}return;')
    return emitted.prelude(pc, 3 if returns else 1) + effect + tail


def _resident_rows(package, setter, field=0x48):
    """Match the actual authoritative resident functions, dispatch owners and validation words."""
    input_file = inventory._file(package,'authored_cpu0.c')
    table_file = inventory._file(package,'authored_cpu0_dispatch.c')
    table = inventory.links._code_mask(table_file.read_text())[0]
    header = 'const NdsDispatchEntry g_dispatch_authored_cpu0[] = {'
    begin = table.find(header)
    end = table.find('\n};',begin)
    if begin<0 or end<0 or table.find(header,begin+1)>=0:
        raise ValueError('unique resident dispatch table required')
    with input_file.open('rb') as code, mmap.mmap(code.fileno(),0,access=mmap.ACCESS_READ) as source:
        for offset in (0,4):
            pc = setter + offset
            h, nxt = f'{pc:08X}', f'{pc+4:08X}'
            fn = f'authored_cpu0_dev_{pc:x}_arm'
            header = f'/* 0x{h}  mode=arm  end=0x{nxt} '.encode()
            start = source.find(header)
            stop = source.find(b'\n}', start, start+8192) if start >= 0 else -1
            if stop < 0 or source.find(header,start+1) != -1:
                raise ValueError('unique resident setter function required')
            section = source[start:stop+2].decode().replace('\r\n','\n')
            body = inventory.links._compact(inventory.links._code_mask(section)[0])
            guard = (f'void{fn}(void){{if(g_cpu.R[15]!=0x{h}u){{switch(g_cpu.R[15]){{'
                     f'default:runtime_dispatch_bad_entry(g_cpu.R[15]);return;}}}}L_{h}:')
            if body != guard + _setter_body(pc, bool(offset), field) + '}':
                raise ValueError('resident setter emission differs')
            pattern = re.compile(r'^    \{0x'+h+r'u, 0u, (\w+), &(g_validation_\w+)\},$',re.M)
            matches = pattern.findall(table,begin,end)
            if len(matches)!=1 or matches[0][0]!=fn:
                raise ValueError('resident setter dispatch owner differs')
            descriptor = matches[0][1]
            prefix = 'static const NdsStaticValidation '+descriptor+' = '
            expected = prefix+'{0x'+h+'u, 4u, '+descriptor+'_bytes, 0, 0u};'
            array = 'static const uint8_t '+descriptor+'_bytes[] = {'
            pos = table.find(array)
            stop = table.find('};',pos,pos+256)
            if table.count(prefix)!=1 or expected not in table or table.count(array)!=1 or stop<0:
                raise ValueError('resident setter descriptor differs')
            value = re.sub(r'\s+','',table[pos+len(array):stop])
            setter_bytes = struct.pack('<2I', 0xe5801000 | field, 0xe12fff1e)
            if value != ''.join(f'0x{v:02X}u,' for v in setter_bytes[offset:offset+4]):
                raise ValueError('resident setter validation bytes differ')


def observed_anchor(package, meta, root, image, name, *, ancestors=(), cache=None):
    selected = [b for b in meta['extra_banks'] if b['id']==name]
    if len(selected)!=1 or selected[0].get('root_evidence_kind')!='observed_frontier_cfg_entry':
        raise ValueError('explicit observed callback anchor bank required')
    bank = selected[0]
    raw = inventory._file(package,name+'.bin').read_bytes()
    ident = callers._bind_bank(bank,raw)
    context = inventory._context(package,name,raw,ident['runtime_start'],bank['entry_count'])
    path = inventory.links.checked(bank['evidence'],root)
    report = inventory._json(path)
    if report.get('guard_cases') or report.get('root',{}).get('mode')!='arm':
        raise ValueError('ordinary observed ARM frontier required')
    inventory._root_proof(context,bank,report,package,root,image,meta,ancestors,cache)
    stderr = inventory.links.checked(inventory.links.checked(report['origin_run'],root)/'stderr.log',root)
    log = stderr.read_bytes()
    trace = re.findall(rb'recent cpu=(\d+) pc=([\da-fA-F]+) mode=(ARM|Thumb)',log)
    return dict(bank=name, identity=ident, observed_target=report['root']['address'],
                root_report_sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                trace_sha256=hashlib.sha256(log).hexdigest(),resident_sha256=hashlib.sha256(image).hexdigest()),trace


def _anchor(package, meta, root, image, name, *, ancestors=(), cache=None):
    anchor,trace = observed_anchor(package,meta,root,image,name,ancestors=ancestors,cache=cache)
    if len(trace)<5:
        raise ValueError('observed field call path required')
    pc = int(trace[-1][1],16)-16
    load = meta['images'][0]['load']
    if (pc%4 or not load<=pc<=load+len(image)-len(CONSUMER)
            or image[pc-load:pc-load+len(CONSUMER)]!=CONSUMER
            or [(c,int(a,16),m) for c,a,m in trace[-5:]]!=[(b'0',pc+i,b'ARM') for i in range(0,20,4)]):
        raise ValueError('actual tested field callback transfer differs')
    return dict(anchor,consumer=pc)


def _windows(raw, load, image, resident_load, setter=None, *, field=0x48):
    setter_bytes = struct.pack('<2I', 0xe5801000 | field, 0xe12fff1e)
    for offset in range(0,len(raw)-11,4):
        read, move, call = struct.unpack_from('<3I',raw,offset)
        if (read&0xff7ff000!=0xe51f1000 or move&0xfffffff0!=0xe1a00000 or (move&15) not in range(4,13)
                or call>>24!=0xeb):
            continue
        pc = load+offset
        target_setter = inventory.links.branch_target(raw,load,pc+8,'arm')[0]
        if setter is not None and setter!=target_setter:
            continue
        n = target_setter-resident_load
        if not 0<=n<=len(image)-8 or image[n:n+8]!=setter_bytes:
            continue
        slot = pc+8 + (read&4095)*(1 if read&0x800000 else -1)
        if slot%4 or not load<=slot<=load+len(raw)-4 or pc<=slot<pc+12:
            continue
        target = emitted.word(raw,load,slot)
        if target%4 or not load<=target<=load+len(raw)-4 or pc<=target<pc+12 or target==slot:
            continue
        yield dict(load=pc,object_move=pc+4,call=pc+8,object_register=move&15,
                   setter=target_setter,literal_slot=slot,target=target)


def _certify(s, raw, load, rows, known):
    pcs = s['load'],s['object_move'],s['call']
    if any(a not in rows or (a,'arm') not in known for a in pcs):
        return False
    a,b,c = pcs
    return (rows[a][0]==rows[b][0]==rows[c][0] and rows[a][2]==b and rows[b][2]==c
            and emitted.literal(raw,load,a,1,rows[a])==(s['literal_slot'],s['target'])
            and callers._registers_only(emitted.word(raw,load,b),rows[b],b)
            and emitted.registration_call(rows[c],c,s['setter']))


def _scan(package,meta,root,image,sources,overlays,*,anchor,setter=None):
    first = sources[0]
    raw = inventory._file(package,first['id']+'.bin').read_bytes()
    identity = callers._bind_bank(first,raw)
    if setter is None and identity!=anchor['identity']:
        return None
    load = identity['runtime_start']
    resident_load = meta['images'][0]['load']
    if load < resident_load+len(image) and resident_load < load+len(raw):
        return None
    windows = list(_windows(raw,load,image,resident_load,setter))
    if not windows:
        return None
    known,names = loader.registrations(package,raw,identity,overlays)
    if setter is None:
        windows = [s for s in windows if s['target']==anchor['observed_target']]
    else:
        windows = [s for s in windows if (s['target'],'arm') not in known]
    if not windows:
        return None
    sites,support = [],[]
    for bank in sources:
        rows,proof = loader.loader_source(package,root,image,meta,bank,raw,known)
        found = [dict(s,bank=bank['id'],function=rows[s['load']][0]) for s in windows
                 if _certify(s,raw,load,rows,known)]
        if found:
            support.append(proof)
            sites.extend(found)
    if sites:
        targets = sorted({s['target'] for s in sites})
        return dict(proof_kind=PROOF_KIND, semantic_label='Object callback stored at field 0x48',
                    identity=dict(cpu=0,source_kind='owned_rom_overlay',**identity),
                    execution='UNOBSERVED',registration_banks=names,source_proofs=support,sites=sites,
                    novelty_known=True,novel_case_count=len(targets),
                    novel_case_roots=[dict(address=a,mode='arm') for a in targets])


def family_anchor(package,meta,root,image,anchor_bank,*,ancestors=(),cache=None):
    anchor = _anchor(package,meta,root,image,anchor_bank,ancestors=ancestors,cache=cache)
    origin = loader.loader_inventory(package,meta,root,functools.partial(_scan,anchor=anchor))
    if len(origin['groups'])!=1 or origin['deferred']:
        raise ValueError('exact loader-rooted writer of the observed callback required')
    witness = origin['groups'][0]
    setters = {s['setter'] for s in witness['sites']}
    if len(setters)!=1:
        raise ValueError('ambiguous setter for observed callback')
    setter = setters.pop()
    _resident_rows(package,setter)
    anchor.update(setter=setter,writer_sites=witness['sites'],writer_proofs=witness['source_proofs'])
    return anchor


def inspect(package,meta,root,anchor_bank):
    package = inventory.links.checked(package,root)
    image = inventory._file(package,'image0.bin').read_bytes()
    anchor = family_anchor(package,meta,root,image,anchor_bank)
    setter = anchor['setter']
    result = loader.loader_inventory(package,meta,root,functools.partial(_scan,anchor=anchor,setter=setter))
    for group in result['groups']:
        group['family_anchor'] = anchor
    return result
