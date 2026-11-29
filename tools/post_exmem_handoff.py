"""Assess saved counter/validity metadata only; never an execution admission.

No instruction words, decoding, CPU evaluation, files, binaries or subprocesses.
Values here describe a previously verified endpoint, not a new execution seed.
"""

FIELDS = frozenset({'case', 'first', 'quantum', 'fixture', 'origin', 'endpoint',
                    'limits', 'pending_gap', 'argument_known', 'control_known',
                    'frame_depths', 'actual_state_serialized'})
COUNTERS = frozenset({'ticks', 'turns', 'steps', 'memory', 'history'})
LIMITS = {'origin_budget': 4096, 'journal': 512, 'world_batch': 256,
          'process_seconds': 40}


def integer(value, minimum=0):
    if type(value) is not int or not minimum <= value <= (1 << 64) - 1:
        raise ValueError('typed bounded nonnegative counter required')
    return value


def pair(values):
    if type(values) is not list or len(values) != 2:
        raise ValueError('two CPU counters required')
    return [integer(v) for v in values]


def counters(value):
    if type(value) is not dict or set(value) != COUNTERS:
        raise ValueError('counter metadata only; unknown fields rejected')
    for name in ('ticks', 'turns', 'history'):
        integer(value[name])
    pair(value['steps']); pair(value['memory'])


def assess(records):
    """Return inherited headroom, never a target, path prediction or run permit."""
    wanted = {(c, f, q, v) for c in (0, 1) for f in (0, 1)
              for q in (1, 2, 4) for v in 'ABCD'}
    if type(records) is not list or len(records) != 48:
        raise ValueError('complete 48-key metadata matrix required')
    seen = set(); headrooms = []; gaps = []; histories = []; missing = set()
    for row in records:
        if type(row) is not dict or set(row) != FIELDS:
            raise ValueError('unexpected metadata or instruction field')
        if type(row['fixture']) is not str or row['fixture'] not in ('A', 'B', 'C', 'D'):
            raise ValueError('explicit supplied fixture label required')
        key = tuple(integer(row[n]) for n in ('case', 'first', 'quantum')) + (row['fixture'],)
        if key not in wanted or key in seen:
            raise ValueError('missing, unknown or duplicate metadata key')
        seen.add(key)
        if type(row['limits']) is not dict or set(row['limits']) != set(LIMITS) or any(
                type(row['limits'][k]) is not int or row['limits'][k] != v for k, v in LIMITS.items()):
            raise ValueError('inherited bounds/profile changed')
        origin = row['origin']; end = row['endpoint']; counters(origin); counters(end)
        origins = [origin['ticks'], origin['turns']] + origin['steps'] + origin['memory']
        if any(v > (1 << 64) - 1 - 4096 for v in origins):
            raise ValueError('inherited absolute cap would overflow')
        if end['ticks'] - origin['ticks'] != 149 or end['turns'] - origin['turns'] != 149:
            raise ValueError('verified endpoint time/turn relation differs')
        if [end['steps'][i] - origin['steps'][i] for i in (0, 1)] != [128, 21] or [
                end['memory'][i] - origin['memory'][i] for i in (0, 1)] != [62, 11]:
            raise ValueError('verified endpoint CPU/accounting relation differs')
        if end['history'] - origin['history'] != 22 or not 0 <= end['history'] <= 512:
            raise ValueError('inherited journal relation/capacity differs')
        gap = integer(row['pending_gap'], 1)
        # A recorded deadline must fit inside the already admitted world cap.
        if gap > 4096 - 149:
            raise ValueError('pending deadline exceeds inherited time cap')
        args = row['argument_known']
        if type(args) is not list or len(args) != 4 or any(type(v) is not bool for v in args):
            raise ValueError('four explicit argument validity bits required')
        if row['control_known'] is not True or pair(row['frame_depths']) != [3, 3]:
            raise ValueError('known checked control/frame endpoint required')
        if row['actual_state_serialized'] is not False:
            raise ValueError('expected metadata cannot claim an actual saved state')
        missing.update(i for i, known in enumerate(args) if not known)
        steps = [4096 - (end['steps'][i] - origin['steps'][i]) for i in (0, 1)]
        memory = [4096 - (end['memory'][i] - origin['memory'][i]) for i in (0, 1)]
        headrooms.append({'ticks': 3947, 'turns': 3947, 'steps': steps,
                          'memory': memory, 'journal': 512 - end['history']})
        gaps.append(gap); histories.append(end['history'])
    if seen != wanted:
        raise ValueError('incomplete metadata matrix')
    return {'metadata_keys': 48, 'matrix': [2, 2, 3, 4],
            'remaining_ticks': 3947, 'remaining_turns': 3947,
            'remaining_cpu_steps': [3968, 4075], 'remaining_memory_ops': [4034, 4085],
            'remaining_journal_min': min(h['journal'] for h in headrooms),
            'pending_gap_range': [min(gaps), max(gaps)],
            'local_tick_envelope_without_completion': min(3947, min(gaps) - 1),
            'missing_argument_indices': sorted(missing),
            'known_arguments_prove_callee_inputs': False,
            'requires_actual_native_handoff': True,
            'target_resolved': False, 'continuation_stop_resolved': False,
            'execution_admitted': False, 'original_instruction_processing': False}
