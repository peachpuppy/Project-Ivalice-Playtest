"""Count an explicitly selected static path; never evaluate guest state.

Callers supply independently justified edges and helper contracts. This checks
their structural completeness, not their truth, ownership or execution admission.
Transfer fields describe selected effects. A selected return terminates. A caller
may represent an untaken conditional return as return=False only after separately
justifying its predicate-false fallthrough; this helper never supplies that proof.
No instruction decoder, CPU/memory evaluator, file I/O or process API is used.
"""


def integer(value, low=0, high=0xffffffff):
    if type(value) is not int or not low <= value <= high:
        raise ValueError('bounded integer metadata required')
    return value


def inventory(nodes, entry, choices, suppressed_calls, helpers):
    if type(nodes) is not dict or not 1 <= len(nodes) <= 256:
        raise ValueError('bounded node table required')
    if type(choices) is not dict or type(suppressed_calls) is not list or type(helpers) is not dict:
        raise ValueError('explicit choices, suppressions and contracts required')
    integer(entry)
    for pc, row in nodes.items():
        integer(pc)
        if type(row) is not dict or set(row) != {'successors', 'call', 'tail', 'return', 'data'}:
            raise ValueError('unexpected node metadata')
        successors = row['successors']
        if type(successors) is not list or len(successors) > 2:
            raise ValueError('unique bounded successors required')
        for target in successors:
            integer(target)
            if target not in nodes:
                raise ValueError('unknown static exit')
        if len(set(successors)) != len(successors):
            raise ValueError('duplicate successor')
        if row['call'] is not None and (type(row['call']) is not str or not row['call']):
            raise ValueError('explicit call label required')
        if type(row['tail']) is not bool or type(row['return']) is not bool:
            raise ValueError('explicit transfer metadata required')
        if sum((row['call'] is not None, row['tail'], row['return'])) > 1:
            raise ValueError('conflicting transfers')
        integer(row['data'], 0, 6)
        if row['return'] and successors:
            raise ValueError('selected return cannot have successors')
        if not successors and not row['return']:
            raise ValueError('only a declared return may terminate')
    for pc, target in choices.items():
        integer(pc); integer(target)
        if pc not in nodes or len(nodes[pc]['successors']) != 2 or target not in nodes[pc]['successors']:
            raise ValueError('choice must select a declared split edge')
    for pc in suppressed_calls:
        integer(pc)
        if pc not in nodes or nodes[pc]['call'] is None:
            raise ValueError('suppression must identify a call')
    if len(set(suppressed_calls)) != len(suppressed_calls):
        raise ValueError('duplicate call suppression')
    for label, helper in helpers.items():
        if type(label) is not str or not label or type(helper) is not dict or set(helper) != {'steps', 'data'}:
            raise ValueError('complete helper cost contract required')
        integer(helper['steps'], 1, 64); integer(helper['data'], 0, 32)
    path = []; offsets = []; used_choices = set(); used_suppressions = set(); calls = []
    data = 0; events = 2  # Incoming outer CALL and final outer RETURN.
    pc = entry
    while True:
        if pc not in nodes or pc in path or len(path) >= 64:
            raise ValueError('missing node, cycle or path budget exceeded')
        offsets.append(1 + len(path) + sum(helpers[label]['steps'] for label in calls))
        path.append(pc); row = nodes[pc]; data += row['data']
        if row['tail']:
            events += 1
        if row['call'] is not None:
            if pc in suppressed_calls:
                used_suppressions.add(pc)
            elif row['call'] not in helpers:
                raise ValueError('reached call lacks a helper contract')
            else:
                calls.append(row['call']); data += helpers[row['call']]['data']; events += 2
        if not row['successors']:
            break
        if len(row['successors']) == 2:
            if pc not in choices:
                raise ValueError('split requires an independently justified choice')
            used_choices.add(pc); pc = choices[pc]
        else:
            pc = row['successors'][0]
    if used_choices != set(choices) or used_suppressions != set(suppressed_calls) or set(calls) != set(helpers):
        raise ValueError('unused choices, suppressions or helper contracts')
    steps = 1 + len(path) + sum(helpers[label]['steps'] for label in calls)
    if steps > 64 or data > 32 or events > 8:
        raise ValueError('local contract ceiling exceeded')
    return {'path': path, 'root_offsets': offsets,
            'root_retirements': len(path), 'incoming_retirements': 1,
            'helper_calls': calls, 'steps': steps, 'data': data, 'events': events,
            'predicates_evaluated': False, 'execution_admitted': False}
