"""Recognize a narrow resident loader/entry pattern; never infer overlay by address alone."""
import hashlib
import struct

from prepare_private_resident_links import branch_target


def word(raw, load, address):
    offset = address - load
    if address % 4 or not 0 <= offset <= len(raw) - 4:
        raise ValueError('aligned resident instruction/literal required')
    return struct.unpack_from('<I', raw, offset)[0]


def literal(raw, load, pc, instruction, condition=14):
    # LDR r0,[pc,+/-imm12], word, immediate, pre-indexed, no writeback.
    if instruction & 0xff7ff000 != (condition << 28) | 0x051f0000:
        raise ValueError('supported literal load into r0 required')
    slot = pc + 8 + (1 if instruction & (1 << 23) else -1) * (instruction & 4095)
    return slot, word(raw, load, slot)


def validate_loader(raw, load, known, address):
    """Check the reviewed id-cache wrapper shape, without executing guest code.

    The wrapper preserves its id, skips an already loaded id, calls unload,
    forwards (CPU0,id) to its load callee, then stores the id in the same cache.
    Callers and calibration against distinct previously matched overlays are
    checked separately. This is static provenance, not observed execution.
    """
    if any((address + i * 4, 'arm') not in known for i in range(15)):
        raise ValueError('complete registered ARM loader wrapper required')
    instructions = [word(raw, load, address + 4 * i) for i in range(15)]
    fixed = {0: 0xe92d4010, 1: 0xe1a04000, 2: 0xe3e00000, 3: 0xe1540000,
             5: 0x15900000, 6: 0x11540000, 7: 0x08bd8010,
             9: 0xe1a01004, 10: 0xe3a00000, 13: 0xe5804000, 14: 0xe8bd8010}
    if any(instructions[i] != expected for i, expected in fixed.items()):
        raise ValueError('unsupported loader id-cache/argument-forwarding shape')
    slots = [literal(raw, load, address + 4*i, instructions[i], cond) for i, cond in ((4, 1), (12, 14))]
    if slots[0] != slots[1] or not 0x02000000 <= slots[0][1] <= 0x023ffffc:
        raise ValueError('loader cache load/store identity differs')
    callees = []
    for i in (8, 11):
        target = branch_target(raw, load, address + 4*i, 'arm')
        if instructions[i] >> 24 != 0xeb or target not in known:
            raise ValueError('registered direct ARM loader callees required')
        callees.append(target[0])
    if callees[0] == callees[1]:
        raise ValueError('distinct load/unload callees required')
    return dict(address=address, mode='arm', bytes=60,
                sha256=hashlib.sha256(raw[address-load:address-load+60]).hexdigest(),
                cache_literal=slots[0][0], cache_address=slots[0][1],
                unload_callee=callees[0], load_callee=callees[1])


def state_entry(raw, load, known, call, contract):
    """Recognize a callback's load/return and later loaded-state entry path.

    State 0 stores a loaded-state value; another state has an unload path. All
    other states take the direct default arm. This proves a static route for a
    subsequent invocation with the loaded state, not observed execution.
    """
    fixed = {-40: 0xe92d4008, -36: 0xe5901008, -32: 0xe3510000,
             -8: 0xe5801008, 4: 0xe8bd8008, 12: 0xe5801008}
    positions = {call+offset for offset in fixed} | {call-28, call-20, call-16, call+16}
    if any((pc, 'arm') not in known for pc in positions):
        raise ValueError('complete registered state-callback paths required')
    if any(word(raw, load, call+offset) != expected for offset, expected in fixed.items()):
        raise ValueError('unsupported state load/return/callback shape')
    state_values = []
    for offset, opcode in ((-24,0xe3510000),(-12,0xe3a01000),(8,0xe3a01000)):
        instruction = word(raw,load,call+offset)
        if (call+offset,'arm') not in known or instruction & 0xffffff00 != opcode:
            raise ValueError('small immediate state values required')
        state_values.append(instruction & 255)
        positions.add(call+offset)
    unload_state, loaded_state, retired_state = state_values
    if len({0,unload_state,loaded_state,retired_state}) != 4:
        raise ValueError('loaded/default state must differ from initial and unload states')
    for offset, prefix, target in ((-28, 0x0a, call-12), (-20, 0x0a, call+8),
                                    (16, 0xeb, contract['unload_callee'])):
        pc = call+offset
        if word(raw, load, pc) >> 24 != prefix or branch_target(raw, load, pc, 'arm') != (target, 'arm'):
            raise ValueError('state load/unload dispatch differs')
    default = branch_target(raw, load, call-16, 'arm')
    if word(raw, load, call-16) >> 24 != 0xea or default is None or default[1] != 'arm':
        raise ValueError('direct default callback arm required')
    entry_call = default[0]
    if not call+20 <= entry_call <= call+256 or any((pc, 'arm') not in known for pc in (entry_call,entry_call+4)):
        raise ValueError('bounded registered default callback arm required')
    if word(raw, load, entry_call+4) != 0xe8bd8008:
        raise ValueError('default callback return differs from load return')
    positions.update((call-4,call,entry_call,entry_call+4))
    digest = hashlib.sha256(b''.join(struct.pack('<2I',pc,word(raw,load,pc)) for pc in sorted(positions))).hexdigest()
    return entry_call, dict(callback_start=call-40, state_offset=8, loaded_state=loaded_state,
                           unload_state=unload_state, retired_state=retired_state,
                           default_entry_call=entry_call, checked_pcs=sorted(positions), sha256=digest)


def discover(raw, load, known, overlays, loader):
    contract = validate_loader(raw, load, known, loader)
    by_id = {}
    for row in overlays:
        if row['overlay_id'] in by_id:
            raise ValueError('unique overlay IDs required for loader binding')
        by_id[row['overlay_id']] = row
    roots, rejected = [], []
    for call, mode in sorted(known):
        if mode != 'arm' or branch_target(raw, load, call, mode) != (loader, 'arm'):
            continue
        try:
            positions = (call-4, call)
            if any((pc, 'arm') not in known for pc in positions):
                raise ValueError('complete registered caller sequence required')
            if word(raw, load, call) >> 24 != 0xeb:
                raise ValueError('unconditional returning loader call required')
            slot, overlay_id = literal(raw, load, call-4, word(raw, load, call-4))
            row = by_id.get(overlay_id)
            if row is None or 'runtime_start' not in row or row.get('status') == 'rejected':
                raise ValueError('supported bound overlay ID required')
            # Immediate entry, or a separately checked loaded-state callback arm.
            move = word(raw, load, call+4)
            proof = None
            if (move & 0xfffffff0 == 0xe1a00000 and 4 <= move & 15 <= 11 and
                all((pc,'arm') in known for pc in (call+4,call+8))):
                entry_call, rule = call+8, 'immediate_direct_entry'
            else:
                entry_call, proof = state_entry(raw, load, known, call, contract)
                rule = 'state_callback_entry'
            target = branch_target(raw, load, entry_call, 'arm')
            if word(raw, load, entry_call) >> 24 != 0xeb or target is None or target[1] != 'arm':
                raise ValueError('unconditional direct ARM entry call required')
            if not row['runtime_start'] <= target[0] <= row['runtime_start'] + row['size'] - 4:
                raise ValueError('entry outside selected initialized overlay')
            roots.append(dict(overlay_id=overlay_id, overlay_table_index=row['overlay_table_index'],
                              file_id=row['file_id'], overlay_sha256=row['overlay_sha256'],
                              runtime_start=row['runtime_start'], size=row['size'],
                              source_rom_offset=row['source_rom_offset'], address=target[0], mode='arm',
                              loader_call=call, id_load=call-4, id_literal=slot, entry_call=entry_call,
                              evidence_rule=rule, state_proof=proof,
                              caller_sha256=hashlib.sha256(raw[call-load-4:call-load+12]).hexdigest()))
        except ValueError as error:
            rejected.append(dict(loader_call=call, reason=str(error)))
    return dict(schema='ivalice-static-overlay-loader-roots-v2',
                resident_sha256=hashlib.sha256(raw).hexdigest(), loader=contract,
                roots=roots, rejected_calls=rejected, execution='NOT_RUN')


def alternate_state_roots(raw, load, known, overlays, bridge):
    """A checked two-argument loader with a loaded-state conditional default.

    The bridge proves CPU0/id, the same file-selection/read primitives and
    synchronous completion. The existing state-rule calibration still applies.
    """
    by_id={row['overlay_id']:row for row in overlays}
    if len(by_id)!=len(overlays):
        raise ValueError('unique overlay IDs required for alternate loader binding')
    roots,rejected=[],[]
    for call,mode in sorted(known):
        if mode!='arm' or branch_target(raw,load,call,mode)!=(bridge['address'],'arm'):
            continue
        try:
            fixed={-44:0xe92d4008,-40:0xe5901008,-36:0xe3510000,-28:0xe3510002,
                   -16:0xe3a01003,-12:0xe5801008,-4:0xe3a01001,4:0xe8bd8008,
                   44:0xe5d11000,48:0xe3510007,60:0xe8bd8008,68:0xe8bd8008}
            pcs={call+offset for offset in fixed}|{call-32,call-24,call-20,call-8,call,call+40,call+52,call+56,call+64}
            if any((pc,'arm') not in known for pc in pcs):
                raise ValueError('complete registered alternate callback paths required')
            if any(word(raw,load,call+offset)!=value for offset,value in fixed.items()):
                raise ValueError('unsupported alternate loaded-state callback')
            for offset,prefix,target in ((-32,0x0a,call-16),(-24,0x0a,call+8),
                                         (-20,0xea,call+40),(52,0x1a,call+64)):
                if word(raw,load,call+offset)>>24!=prefix or branch_target(raw,load,call+offset,'arm')!=(target,'arm'):
                    raise ValueError('alternate state/default branch differs')
            if word(raw,load,call)>>24!=0xeb:
                raise ValueError('unconditional alternate load call required')
            slot,overlay_id=literal(raw,load,call-8,word(raw,load,call-8))
            row=by_id.get(overlay_id)
            if row is None or 'runtime_start' not in row or row.get('status')=='rejected':
                raise ValueError('supported bound alternate overlay ID required')
            # LDR r1,[pc,+/-imm12]; read its byte only as a branch condition.
            instruction=word(raw,load,call+40)
            if instruction&0xff7ff000!=0xe51f1000:
                raise ValueError('bound resident condition literal required')
            condition_slot=call+48+(1 if instruction&(1<<23) else -1)*(instruction&4095)
            condition=word(raw,load,condition_slot)
            if not 0x02000000<=condition<0x02400000:
                raise ValueError('resident callback byte condition required')
            targets=[]
            for offset in (56,64):
                pc=call+offset;target=branch_target(raw,load,pc,'arm')
                if word(raw,load,pc)>>24!=0xeb or target is None or target[1]!='arm':
                    raise ValueError('direct ARM alternate default entry required')
                if not row['runtime_start']<=target[0]<=row['runtime_start']+row['size']-4:
                    raise ValueError('alternate entry outside initialized overlay (including BSS)')
                targets.append((pc,target[0]))
            if targets[0][1]==targets[1][1]:
                raise ValueError('distinct conditional alternate entry arms required')
            digest=hashlib.sha256(b''.join(struct.pack('<2I',pc,word(raw,load,pc)) for pc in sorted(pcs))).hexdigest()
            for entry_call,address in targets:
                roots.append(dict(overlay_id=overlay_id,overlay_table_index=row['overlay_table_index'],
                                  file_id=row['file_id'],overlay_sha256=row['overlay_sha256'],runtime_start=row['runtime_start'],
                                  size=row['size'],source_rom_offset=row['source_rom_offset'],address=address,mode='arm',
                                  loader_call=call,id_load=call-8,id_literal=slot,entry_call=entry_call,
                                  evidence_rule='state_callback_entry',loader_bridge_sha256=bridge['sha256'],
                                  state_proof=dict(callback_start=call-44,loaded_state=3,state_offset=8,
                                                   condition_literal=condition_slot,condition_address=condition,
                                                   condition_value=7,entry_calls=[pc for pc,_ in targets],checked_pcs=sorted(pcs),sha256=digest)))
                roots[-1]['state_proof'].update(caller_checks_load_result=False,
                                               successful_identity_bound_load_required=True)
        except ValueError as error:
            rejected.append(dict(loader_call=call,reason=str(error)))
    return roots,rejected
