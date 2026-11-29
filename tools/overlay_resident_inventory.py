"""Inventory outgoing resident targets from proven ARM9 overlay roots in a prepared package."""
import argparse
from collections import Counter, deque
import hashlib
import json
from pathlib import Path
import re

import arm9_inline_switch_inventory as proof
import arm9_r2_callbacks as callbacks
import prepare_private_resident_links as links

KINDS = ('static_loader_direct_entry', 'observed_frontier_cfg_entry',
         'inline_switch_case_cfg_entry', 'static_field_callback_cfg_entry', 'reviewed_r2_callback_cfg_entry')
FUNCTION=re.compile(links.PAIR_FUNCTION.pattern.replace('mode=thumb','mode=(?:arm|thumb)'),re.M|re.S)
LABEL=re.compile(r'^L_([0-9A-Fa-f]{8}):\n[ \t]*/\* ([0-9A-Fa-f]{8})  ([0-9A-Fa-f]{8}) ([AT]) (\S+)([^\n]*)\*/\n',re.M)
HALFWORD_OPS = {(1, False): 'strh', (1, True): 'ldrh', (3, True): 'ldrsh'}
HALFWORD_NAMES = frozenset(HALFWORD_OPS.values())
# Longest C punctuators first. Unknown non-whitespace characters remain visible.
C_TOKEN = re.compile(r'[A-Za-z0-9_]+|>>=|<<=|\.\.\.|\+\+|--|->|<<|>>|<=|>=|==|!=|&&|\|\||'
                     r'[-+*/%&^|]=|##|\S', re.ASCII)


def _nodes(source,owners,load,size):
    source=source.replace('\r\n','\n');mask,comments=links._code_mask(source);nodes={}
    for fn in FUNCTION.finditer(source):
        if fn.start() not in comments or mask[fn.start(3):fn.end(3)]!=fn[3]:continue
        mode='thumb' if 'mode=thumb' in fn[0].split('\n',1)[0] else 'arm'
        start,end=int(fn[1],16),int(fn[2],16);body=fn[4]
        if not load<=start<end<=load+size:continue
        labels=list(links.ALL_LABEL.finditer(body));rows={m.start():m for m in LABEL.finditer(body)}
        for index,label in enumerate(labels):
            row=rows.get(label.start());pc=int(label[1],16)
            if row is None or owners.get((pc,mode))!=fn[3] or not start<=pc<=end-links.WIDTH[mode]:continue
            absolute=fn.start(4)+label.start()
            if mask[absolute:absolute+len(label[0])]!=label[0] or any(int(row[k],16)!=pc for k in (1,2,3)) or row[4]!=('T' if mode=='thumb' else 'A'):continue
            finish=labels[index+1].start() if index+1<len(labels) else len(body)
            code=mask[fn.start(4)+row.end():fn.start(4)+finish]
            if not links._compact(code).startswith(f'g_cpu.R[15]=0x{pc:08X}u;if(runtime_should_yield())return;'):continue
            if (pc,mode) in nodes:raise ValueError('ambiguous matching emitted row')
            nodes[pc,mode]=dict(code=code,function=fn[3],label=absolute,following=fn.start(4)+finish,
                                op=row[5],operand=row[6].strip(),entry=start,end=end)
            if mode == 'arm' and row[5] in HALFWORD_NAMES:
                nodes[pc,mode]['raw_effect'] = source[fn.start(4)+row.end():fn.start(4)+finish]
    return nodes


def _straight(code):
    for guard in ('if(runtime_should_yield())return;', 'if(runtime_unwinding())return;',
                  'if(g_insn_hook_armed)runtime_insn_slow();'):
        code = code.replace(guard, '')
    return not any(token in code for token in ('if(', 'return;', 'goto', 'while(', 'switch(',
                                              'runtime_dispatch', 'runtime_link_', 'for('))


def _guarded_body(code, condition):
    body = links._compact(code)
    if condition >= 14:
        return body if 'arm_cond_passes_i(' not in body else ''
    guard = f'if(arm_cond_passes_i(0x{condition:x}u)){{'
    if body.count('arm_cond_passes_i(') != 1 or guard not in body:
        return ''
    pre, inner = body.split(guard, 1)
    if not _straight(pre):
        return ''
    depth = 1
    for i, ch in enumerate(inner):
        depth += (ch == '{') - (ch == '}')
        if not depth:
            return inner[:i]
    return ''


def _ordinary_truth(node, pc, mode, target, call, nodes, condition, blx=False):
    body = _guarded_body(node['code'], condition)
    address, target_mode = target
    required = [f'g_cpu.R[15]=0x{address:08X}u;']
    if call:
        required += [f'g_cpu.R[14]=0x{pc+4:08X}u;', f'runtime_call_push_return(0x{pc+4:08X}u);']
    if blx:
        required.append('g_cpu.cpsr|=CPSR_T_BIT;')
        actions = [f'runtime_dispatch_with_exchange(0x{address|1:08X}u);']
    else:
        slot = f'_lnk_{pc:08X}_{"c" if call else "b"}'
        encoded = address | (target_mode == 'thumb')
        actions = [f'{{staticNdsLinkSlot{slot}={{0,0u,0x{encoded:08X}u,0}};'
                   f'runtime_link_{"call" if call else "branch"}(&{slot});}}']
        callee = nodes.get(target)
        if callee and target_mode == mode:
            if not call and callee['function'] == node['function']:
                actions.append(f'gotoL_{address:08X};')
            if callee['entry'] == address:
                actions.append(f'{callee["function"]}();')
    for action in actions:
        pre, action_found, _ = body.partition(action)
        if action_found and _straight(pre) and all(effect in pre for effect in required):
            return True
    return False


def _pair(raw,start,pc,node,nodes):
    offset=pc-start
    if offset+4>len(raw):return None
    high=int.from_bytes(raw[offset:offset+2],'little');low=int.from_bytes(raw[offset+2:offset+4],'little')
    following=nodes.get((pc+2,'thumb'))
    if (high&0xf800!=0xf000 or low&0xf800 not in (0xf800,0xe800) or not following
            or node['op']!='bl.hi' or following['op']!='bl.lo'
            or node['function']!=following['function'] or node['following']!=following['label']):return None
    partial=(pc+4+(links.signed(high&0x7ff,11)<<12))&0xffffffff
    blx=low&0xf800==0xe800;displacement=(low&0x7ff)<<1
    path,trace,dispatch=map(links._compact,links._pair_suffix_path(pc+2,displacement,blx))
    suffix=links._compact(following['code'])
    if (node['operand'].lower()!=f'0x{partial:08x}' or following['operand'].lower()!='0x00000000'
            or links._compact(node['code'])!=links._compact(links._pair_prefix_body(pc,partial))
            or not (suffix.startswith(path+dispatch) or suffix.startswith(path+trace+dispatch))):return None
    return (((partial+displacement)&0xffffffff)&(~3 if blx else ~1),'arm' if blx else 'thumb')


def _halfword_continuation(pc, word, node, successor):
    """Exact ordinary ARM STRH/LDRH/LDRSH, pre-indexed, without writeback or PC operands."""
    if word & 0xff200090 != 0xe1000090 or successor is None:
        return False
    if successor['function'] != node['function'] or node['following'] != successor['label']:
        return False
    operation = (word >> 5) & 3
    is_load = bool(word & (1 << 20))
    name = HALFWORD_OPS.get((operation, is_load))
    rn, rd, rm = (word >> 16) & 15, (word >> 12) & 15, word & 15
    if name is None or node['op'] != name or 15 in (rn, rd):
        return False
    if word & (1 << 22):
        offset = ((word >> 4) & 0xf0) | rm
        offset_effect = f'_off_K=0x{offset:08X}u;'
    else:
        if word & 0xf00 or rm == 15:
            return False
        offset_effect = f'uint32_t _morm_K=g_cpu.R[{rm}];_off_K=_morm_K;'
    sign = '+' if word & (1 << 23) else '-'
    prefix = (f'uint32_t _base_K=g_cpu.R[{rn}];uint32_t _off_K;{offset_effect}'
              f'uint32_t _ea_K=_base_K{sign}_off_K;uint32_t _post_K=_base_K{sign}_off_K;'
              '{uint32_t _m=runtime_mem_cycles(_ea_K,2u,0u);_cyc_K+=_m;_data_K+=_m;}')
    if name == 'strh':
        value = f'(g_cpu.R[{rd}]&0xFFFFu)'
        effect = (f'runtime_trace_event(RUNTIME_TRACE_MEM_WRITE,0x{pc:08X}u,_ea_K&~1u,(uint32_t){value},2u);'
                  f'bus_write_u16(_ea_K&~1u,(uint16_t){value});')
    elif name == 'ldrh':
        effect = ('uint32_t _v_K;{uint32_t _h=bus_read_u16(_ea_K&~1u);'
                  'if(_ea_K&1u)_v_K=((_h>>8)|(_h<<24));else _v_K=_h;}'
                  f'g_cpu.R[{rd}]=_v_K;')
    else:
        effect = ('uint32_t _v_K;if(_ea_K&1u)_v_K=(uint32_t)(int32_t)(int8_t)bus_read_u8(_ea_K);'
                  'else _v_K=(uint32_t)(int32_t)(int16_t)bus_read_u16(_ea_K);'
                  f'g_cpu.R[{rd}]=_v_K;')
    h = f'{pc:08X}'
    head = links._pair_prelude(pc, 2 if is_load else 1).replace(f'0x{h}u,1))', f'0x{h}u,0))')
    tail = (f'g_cpu.R[15]=0x{pc+4:08X}u;runtime_tick(g_nds_active==NDS_ARM9?'
            f'arm9_cycle_combine(_code_{h},_data_{h},_int_{h},1u):'
            f'arm7_cycle_combine(_cyc_{h},_data_{h},{int(is_load)}u,(_int_{h}!=0u)));'
            'if(runtime_unwinding())return;')
    expected = head + (prefix+effect).replace('_K', '_'+h) + tail
    return C_TOKEN.findall(node['raw_effect']) == C_TOKEN.findall(expected)


def _walk(bank,raw,source,roots,owners,resident_size,resident_load,resident_keys,
          *,blocked_ranges,max_nodes,max_edges,review_reached=None):
    """Bounded syntactic CFG reachability; no dynamic feasibility/execution claim."""
    start,end=bank['runtime_start'],bank['runtime_start']+len(raw)
    rend=resident_load+resident_size
    if start<rend and resident_load<end:raise ValueError('resident_overlay_spans_overlap')
    nodes=_nodes(source,owners,start,len(raw));queue=deque(sorted(roots));parents={r:None for r in roots};seen=set();occupied={};out=[];counts=Counter();limited=False;edge_limited=False
    _, switches = proof.collect(source, set(owners), raw, start)
    by_dispatch = {(site['dispatch'], site['function']): site for site in switches}
    def local(key,parent,relation,emitter=None):
        a,m=key
        if a%links.WIDTH[m] or not start<=a<=end-links.WIDTH[m]:return
        if relation in ('sequential','condition_failed','call_return','halfword_fallthrough'):
            origin=emitter or nodes.get(parent);destination=nodes.get(key)
            if not origin or not destination:
                counts['missing_registered_continuation']+=1;return
            body=links._compact(origin['code'])
            ordered=origin['function']==destination['function'] and origin['following']==destination['label']
            tail=any(int(o,16)==a and k=='f' and int(t,16)==(a|(m=='thumb'))
                     for o,k,t in links.LINK.findall(origin['code'])) and f'runtime_link_fallthrough(&_lnk_{a:08X}_f);' in body
            sequential_pc=f'g_cpu.R[15]=0x{a:08X}u;' in body
            if not sequential_pc or not (ordered or tail or f'gotoL_{a:08X};' in body):
                counts['missing_emitted_continuation']+=1;return
            if relation in ('sequential','condition_failed','halfword_fallthrough'):
                # Conditional ARM instructions can reach the next label by failing their guard.
                guard=re.search(r'if\(arm_cond_passes_i\(0x([0-9a-f]+)u\)\)\{',body)
                if guard:
                    inner=_guarded_body(origin['code'],int(guard[1],16))
                    if not inner:counts['unsupported_emitted_guard']+=1;return
                    body=body[:guard.start()]+body[guard.end()+len(inner)+1:]
                body=body.replace('if(runtime_should_yield())return;','').replace('if(runtime_unwinding())return;','')
                if tail:body=body.partition('runtime_link_fallthrough(')[0]
                body=body.partition(f'gotoL_{a:08X};')[0]
                if (f'g_cpu.R[15]=0x{a:08X}u;' not in body or 'return;' in body
                        or 'gotoL_' in body or 'runtime_dispatch' in body or 'runtime_link_branch' in body):
                    counts['emitted_control_flow_barrier']+=1;return
        if key not in parents:parents[key]=(parent,relation);queue.append(key)
    def provenance(key):
        route=[];returns=0
        while parents[key] is not None:
            previous,relation=parents[key];route.append((key[0],key[1],relation));returns+=relation=='call_return';key=previous
        route.append((key[0],key[1],'root'));route.reverse()
        digest=hashlib.sha256(json.dumps(route,separators=(',',':')).encode()).hexdigest()
        return dict(root_address=key[0],root_mode=key[1],path_nodes=len(route),path_sha256=digest,
                    assumed_call_returns=returns,halfword_steps=sum(step[2]=='halfword_fallthrough' for step in route))
    while queue:
        if len(seen)>=max_nodes:limited=True;break
        key=queue.popleft()
        if key in seen:continue
        seen.add(key);pc,mode=key;node=nodes.get(key)
        if node is None:counts['missing_registered_emission']+=1;continue
        if 'runtime_unimplemented_op(' in node['code']:
            counts['unimplemented_emission_barrier']+=1;continue
        width=links.WIDTH[mode];offset=pc-start;word=int.from_bytes(raw[offset:offset+width],'little')
        target=links.branch_target(raw,start,pc,mode);call=False;pair=False;blx=False
        if mode=='thumb' and word&0xf800 in (0xf800,0xe800):counts['orphan_suffix']+=1;continue
        if mode=='thumb' and word&0xf800==0xf000:
            target=_pair(raw,start,pc,node,nodes);call=True;pair=True;width=4
            if target is None:counts['unmatched_pair']+=1;continue
        elif mode=='arm':
            blx=word&0xfe000000==0xfa000000;call=blx or bool(word&(1<<24) and word&0x0e000000==0x0a000000)
        if any(a in occupied and occupied[a]!=key for a in range(pc,pc+width)):
            counts['overlapping_instruction_paths']+=1;continue
        for a in range(pc,pc+width):occupied[a]=key
        site=by_dispatch.get((pc,node['function'])) if mode=='arm' else None
        if site and parents[key]==((site['compare'],'arm'),'sequential'):
            for case in site['cases']:local((case,'arm'),key,'proven_switch_case')
        if target is not None:
            condition=word>>28 if mode=='arm' else (word>>8)&15 if word&0xf000==0xd000 else 14
            if condition<14 and f'if(arm_cond_passes_i(0x{condition:x}u)){{' not in links._compact(node['code']):
                counts['branch_condition_emission_mismatch']+=1;continue
            if not pair and not _ordinary_truth(node,pc,mode,target,call,nodes,condition,blx):
                counts['branch_emission_mismatch']+=1;continue
            a,m=target;w=links.WIDTH[m]
            if a%w:counts['unaligned_target']+=1;continue
            if resident_load<=a<=rend-w:
                if any(a<b and lo<a+w for lo,b in blocked_ranges):counts['ambiguous_nonresident_destination']+=1
                else:out.append(dict(address=a,mode=m,registered=(a,m) in resident_keys,origin=pc,origin_mode=mode,
                    transfer='BLX' if blx or pair and m=='arm' else 'BL' if call else 'B',**provenance(key)))
                if len(out)>max_edges:edge_limited=True;break
            elif start<=a<=end-w:local(target,key,'direct_call' if call else 'direct_branch')
            else:counts['external_nonresident_target']+=1
            conditional=(mode=='arm' and word>>28<14) or (mode=='thumb' and word&0xf000==0xd000)
            if call and (resident_load<=a<=rend-w or start<=a<=end-w):local((pc+width,mode),key,'call_return',nodes.get((pc+2,'thumb')) if pair else node)
            elif conditional:local((pc+width,mode),key,'condition_failed')
            continue
        if (mode=='arm' and word&0x0ffffff0 in (0x012fff10,0x012fff30) or
                mode=='thumb' and word&0xff00==0x4700):
            counts['indirect_barrier']+=1;continue
        if mode=='arm' and (word & 0x0e000090 == 0x90 and word & 0x60 or node['op'] in HALFWORD_NAMES):
            # A conditional, unsupported or mismatched halfword must not enter
            # the general condition-failed path without the matching emitted guard.
            if _halfword_continuation(pc,word,node,nodes.get((pc+4,'arm'))):
                counts['verified_halfword_continuations']+=1
                local((pc+4,'arm'),key,'halfword_fallthrough')
            else:counts['unsupported_or_terminal_barrier']+=1
        elif links.can_fallthrough(raw,start,pc,mode):local((pc+width,mode),key,'sequential')
        else:counts['unsupported_or_terminal_barrier']+=1
    if counts['overlapping_instruction_paths'] or limited or edge_limited:
        counts['bank_edges_deferred']=len(out);out=[]
    elif review_reached is not None:
        review_reached(seen & nodes.keys(), out, provenance)
    return dict(roots_used=[dict(address=a,mode=m) for a,m in sorted(roots)],visited_nodes=len(seen),
        roots_with_owned_emission=len(roots & nodes.keys()),visited_owned_nodes=len(seen & nodes.keys()),
        max_nodes=max_nodes,node_limit_reached=limited,max_edges=max_edges,edge_limit_reached=edge_limited,counts=dict(counts),edges=out)


def _typed(rows):
    return {(row['address'], row['mode']) for row in rows}


def _entry_roots(bank, context, report):
    kind = bank['root_evidence_kind']
    if kind == 'observed_frontier_cfg_entry':
        roots = _typed([report['root']])
    elif kind in ('inline_switch_case_cfg_entry','static_field_callback_cfg_entry'):
        group, = (g for g in report['groups'] if g['id'] == bank['id'])
        roots = _typed(group['case_seed_proof']['novel_case_roots'])
    elif kind == 'reviewed_r2_callback_cfg_entry':
        prior = report['plan']
        if prior['identity'] != callbacks.identity(bank) or prior['coverage_complete'] is not True:
            raise ValueError('reviewed caller plan belongs to another overlay or is incomplete')
        roots = _typed(prior['typed_seeds'])
    else:
        roots = context['roots']
    if not 1 <= len(roots) <= 256 or not roots <= context['roots'] & context['known']:
        raise ValueError('origin seeds require current exact typed registration')
    return roots


def _owners(package, context):
    name = context['name']
    table = links._code_mask(proof._file(package, name+'_dispatch.c').read_text())[0]
    keys = proof._dispatch(name, table, context['raw'], context['load'], len(context['known']))
    arrays = re.findall(r'const NdsDispatchEntry g_dispatch_'+re.escape(name)+r'\[\] = \{(.*?)\};', table, re.S)
    if len(arrays) != 1:
        raise ValueError('one ordinary bank dispatch array required')
    rows = re.findall(r'\{0x([\da-fA-F]+)u,\s*([01])u,\s*(\w+),\s*&g_validation_\w+\}', arrays[0])
    owners = {(int(pc, 16), 'thumb' if thumb == '1' else 'arm'): fn for pc, thumb, fn in rows}
    if set(owners) != keys or keys != context['known'] or len(rows) != len(owners):
        raise ValueError('registered function ownership differs')
    return owners


def _resident(package, meta):
    image = proof._file(package, 'image0.bin').read_bytes()
    row = meta['images'][0]
    load = row['load']
    if (type(row.get('cpu', 0)) is not int or row.get('cpu', 0) != 0 or row['bytes'] != len(image)
            or type(load) is not int or load % 4 or not 0x02000000 <= load < load+len(image) <= 0x02400000):
        raise ValueError('original ARM9 resident image required')
    digest = hashlib.sha256(image).hexdigest()
    known = set()
    incomplete = []
    banks = [None] + [b for b in meta['extra_banks'] if b.get('cpu') == 0 and b.get('source_kind') == 'resident_initial_image']
    for bank in banks:
        name = bank['id'] if bank else 'authored_cpu0'
        try:
            start, raw, count = load, image, None
            if bank:
                start, size, count = bank['runtime_start'], bank['size'], bank['entry_count']
                if (not re.fullmatch(r'copy_cpu0_[0-9]+', name) or bank.get('source_image') != 0
                        or bank.get('source_sha256') != digest or bank.get('source_start') != start
                        or start % 4 or size <= 0 or not load <= start <= load+len(image)-size):
                    raise ValueError('resident slice identity differs')
                raw = proof._file(package, name+'.bin').read_bytes()
                if raw != image[start-load:start-load+size]:
                    raise ValueError('resident slice differs from image0')
            context = proof._context(package, name, raw, start, count, inventory=False)
            known.update(context['known'])
        except (KeyError, TypeError, ValueError, OSError) as exc:
            incomplete.append(dict(bank=name, reason=str(exc)))
    return image, load, digest, known, incomplete


def inspect(package, meta, *, private_root=None, max_nodes=16384, max_edges=4096):
    """Return candidates and unresolved banks. Each walk uses only its own dispatch and C."""
    if any(type(n) is not int or not 1 <= n <= 65536 for n in (max_nodes, max_edges)):
        raise ValueError('node and edge limits must be integers in [1, 65536]')
    root = links.checked(private_root or links.region.DEFAULT_ROOT)
    package = links.checked(package, root)
    if package.parent != root:
        raise ValueError('direct prepared package required')
    names = [bank['id'] for bank in meta['extra_banks']]
    if len(names) != len(set(names)):
        raise ValueError('duplicate preparation bank ids')
    image, load, digest, known, incomplete = _resident(package, meta)
    banks = [bank for bank in meta['extra_banks']
             if bank.get('cpu') == 0 and bank.get('source_kind') == 'owned_rom_overlay']
    blocked = []
    for bank in meta['extra_banks']:
        if bank.get('cpu') != 0 or bank.get('source_kind') == 'resident_initial_image':
            continue
        start, size = bank.get('runtime_start'), bank.get('size')
        if type(start) is not int or type(size) is not int or not 0 <= start < start+size <= 2**32:
            raise ValueError('unknown initialized span for ARM9 nonresident bank '+bank['id'])
        blocked.append((start, start+size))
    results, targets, groups, kinds, cache = [], {}, {}, {}, {}
    remaining = max_edges
    for bank in banks:
        name = bank['id']
        kind = bank.get('root_evidence_kind') or 'registration_only'
        identity = {field: bank.get(field) for field in proof.IDENTITY}
        token = tuple(identity.values())
        # Legacy banks lack an exact version. Never coalesce them on partial coordinates.
        group_key = token if None not in token else ('incomplete_identity', name)
        group = groups.setdefault(group_key, dict(identity=identity, banks=[], sites=set(), targets=set()))
        per_kind = kinds.setdefault(kind, dict(banks=[], sites=set(), targets=set()))
        record = dict(bank=name, kind=kind, identity=identity)
        results.append(record)
        group['banks'].append(record)
        per_kind['banks'].append(record)
        if kind not in KINDS:
            record.update(status='unrooted', reason='no supported positive origin')
            continue
        if remaining == 0:
            record.update(status='deferred', reason='global edge budget exhausted')
            continue
        try:
            if not re.fullmatch(r'copy_cpu0_[0-9]+', name):
                raise ValueError('explicit ARM9 overlay bank id required')
            raw = proof._file(package, name+'.bin').read_bytes()
            callbacks._bind_bank(bank, raw)
            ctx = proof._context(package, name, raw, bank['runtime_start'], bank['entry_count'])
            evidence = proof._json(links.checked(bank['evidence'], root))
            proof._root_proof(ctx, bank, evidence, package, root, image, meta, proof_cache=cache)
            origins = _entry_roots(bank, ctx, evidence)
            walk = _walk(bank, raw, ctx['source'], origins, _owners(package, ctx), len(image), load, known,
                         blocked_ranges=blocked, max_nodes=max_nodes, max_edges=remaining)
        except (OSError, ValueError, KeyError, TypeError, IndexError) as exc:
            record.update(status='deferred', reason=str(exc))
            continue
        edges = walk.pop('edges')
        remaining = max(0, remaining - len(edges) - walk['counts'].get('bank_edges_deferred', 0))
        truncated = walk['node_limit_reached'] or walk['edge_limit_reached']
        ambiguous = walk['counts'].get('overlapping_instruction_paths', 0)
        no_origin = walk['roots_with_owned_emission'] == 0
        record.update(walk, status='deferred' if truncated or ambiguous or no_origin else 'walked',
                      configured_root_count=len(ctx['roots']), registered_rows=len(ctx['known']),
                      source_lf_sha256=hashlib.sha256(ctx['source'].encode()).hexdigest(),
                      root_report_canonical_sha256=hashlib.sha256(json.dumps(evidence,sort_keys=True,separators=(',',':')).encode()).hexdigest(),
                      edge_count=len(edges))
        if truncated or ambiguous:
            record['reason'] = 'bounded CFG walk truncated' if truncated else 'overlapping instruction paths'
        elif no_origin:
            record['reason'] = 'no origin seed has an owned generated instruction row'
        for edge in edges:
            key = edge['address'], edge['mode']
            site = token, edge['origin'], edge['origin_mode'], edge['transfer'], key
            for aggregate in (group, per_kind):
                aggregate['sites'].add(site)
                aggregate['targets'].add(key)
            ref = {k:v for k,v in edge.items() if k not in ('address', 'mode', 'registered')}
            targets.setdefault(key, []).append(dict(ref, bank=name, kind=kind, identity=identity))

    def summary(aggregate):
        keys = aggregate['targets']
        return dict(banks=[b['bank'] for b in aggregate['banks']],
                    statuses=dict(Counter(b['status'] for b in aggregate['banks'])),
                    deferred_banks=sum(b['status']=='deferred' for b in aggregate['banks']),
                    visited_bank_nodes=sum(b.get('visited_nodes', 0) for b in aggregate['banks']),
                    unique_transfer_sites=len(aggregate['sites']), distinct_typed_targets=len(keys),
                    known=len(keys & known), novel=None if incomplete else len(keys-known),
                    unresolved_novelty=len(keys-known) if incomplete else 0)

    entries = [dict(address=pc, mode=mode, status='known' if (pc,mode) in known else
                    'unresolved' if incomplete else 'novel', references=refs)
               for (pc,mode),refs in sorted(targets.items())]
    return dict(schema='ivalice-overlay-resident-inventory-v2', plan_only=True,
                resident=dict(load=load, size=len(image), sha256=digest, registered_keys=len(known),
                              incomplete_banks=incomplete), banks=results,
                by_kind={k:summary(v) for k,v in kinds.items()},
                by_identity=[dict(identity=v['identity'], **summary(v)) for v in groups.values()],
                distinct_typed_targets=len(entries), known=sum(r['status']=='known' for r in entries),
                novel=None if incomplete else sum(r['status']=='novel' for r in entries),
                unresolved_novelty=sum(r['status']=='unresolved' for r in entries), targets=entries)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--private-root', type=Path)
    parser.add_argument('--max-nodes', type=int, default=16384, help='visited nodes per rooted bank')
    parser.add_argument('--max-edges', type=int, default=4096, help='outgoing edge budget across banks')
    args = parser.parse_args(argv)
    root = links.checked(args.private_root or links.region.DEFAULT_ROOT)
    package = links.checked(args.package, root)
    meta = proof._json(proof._file(package, 'preparation.json'))
    print(json.dumps(inspect(package, meta, private_root=root, max_nodes=args.max_nodes, max_edges=args.max_edges), indent=2))


if __name__ == '__main__':
    main()
