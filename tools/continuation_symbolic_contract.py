"""Coverage/binding checks for an unevaluated symbolic specification.

No instruction decoding, expression evaluation, file I/O or execution admission.
Equations and cited proofs require independent source review; accepting their
coverage and identity does not establish their mathematical truth.
"""
import re


def fields():
    result={'cpu0.'+n for n in ('id','known','cpsr','flags_known','depth',
            'frame_limit','blocked','halted','steps','step_limit','memory_ops',
            'memory_limit','delay_used','delay_limit','deadline','continuation')}
    result.update('cpu0.r[%d]'%i for i in range(16))
    result.update('cpu0.banks[%d].%s'%(i,n) for i in range(3)
                  for n in ('sp','lr','known','spsr','spsr_known','low','high'))
    result.update('cpu0.frames[%d].%s'%(i,n) for i in range(8)
                  for n in ('cpu','tag','mode','sp'))
    result.update(('cpu1.full_raw','world.ipc.full_raw','world.exmem.full_raw',
                   'world.delay.full_raw','world.port_delay.full_raw',
                   'world.port_pending.full_raw','world.maps.full_raw',
                   'world.targets.full_raw','world.regions.descriptors',
                   'memory.bytes','memory.state','memory.permissions',
                   'world.events.full_capacity','world.event_count',
                   'world.event_limit','world.now','world.time_limit',
                   'world.turns','world.turn_limit','world.next_cpu',
                   'world.quantum','world.remaining','world.prepared',
                   'world.external_quiescent','journal.full_capacity',
                   'journal.count','journal.capacity','host.backing.identity',
                   'host.guard_bytes'))
    return result


LIVE_CHECKS=frozenset(('actual149_not_expected_seed','old141_and149_checks',
    'full_raw_cpu_banks_frames','known_inputs_and_predicate_relations',
    'helper_status_and_readsets','unique_physical_mapping','host_storage_separation',
    'stack_bank_bounds_and_permissions','code_literal_stack_shared_stop_bytes',
    'writable_vs_code_and_stop_aliases','exact_bank_target_mode_coverage',
    'complete_fresh_source_input_executable_admission','whole_peer_pending',
    'unchanged_origin_limits_and_deadline_gap','journal_full_capacity',
    'independent_expected_storage','stop_observer_before_dispatch'))


def _hashes(table):
    if type(table) is not dict or not table:
        raise ValueError('nonempty identity table required')
    for name,digest in table.items():
        if type(name) is not str or not name or type(digest) is not str or not re.fullmatch('[0-9a-f]{64}',digest):
            raise ValueError('explicit named SHA256 identity required')


def validate(spec, required_sources, required_inputs):
    """Check a spec against independently supplied exact identity keysets.

    Callers must obtain required tables from their own reviewed inventory, not
    extract them from spec. No I/O or hashing occurs here. This checks metadata
    coverage only, and always returns execution_admitted=False.
    """
    keys={'version','kind','sources','inputs','equations','live_checks',
          'live_gate','original_execution','counts','events','checkpoints'}
    if type(spec) is not dict or set(spec)!=keys:
        raise ValueError('complete explicit specification required')
    if type(spec['version']) is not int or spec['version']!=1 or spec['kind']!='UNEVALUATED_SYMBOLIC_SPEC':
        raise ValueError('known symbolic schema required')
    if spec['original_execution'] is not False or spec['live_gate']!='UNSATISFIED':
        raise ValueError('symbolic metadata cannot satisfy execution gate')
    for name,required in (('sources',required_sources),('inputs',required_inputs)):
        _hashes(required);_hashes(spec[name])
        if spec[name]!=required:raise ValueError('exact independent identity binding required')
    if type(spec['live_checks']) is not list or any(type(x) is not str for x in spec['live_checks']) or len(spec['live_checks'])!=len(LIVE_CHECKS) or set(spec['live_checks'])!=LIVE_CHECKS:
        raise ValueError('complete future live requirements required')
    equations=spec['equations']
    if type(equations) is not dict or set(equations)!=fields():
        raise ValueError('complete field coverage required')
    proofs=set(spec['sources'])|set(spec['inputs'])
    for equation in equations.values():
        if type(equation) is not dict or set(equation)!={'text','proofs'}:
            raise ValueError('explicit equation and proof references required')
        if type(equation['text']) is not str or not equation['text'].strip() or len(equation['text'])>16384:
            raise ValueError('bounded unevaluated equation required')
        refs=equation['proofs']
        if type(refs) is not list or not refs or any(type(x) is not str or x not in proofs for x in refs) or len(set(refs))!=len(refs):
            raise ValueError('bound proof references required')
    counts=spec['counts']
    if type(counts) is not dict or set(counts)!={'steps','data','events'}:
        raise ValueError('exact counts required')
    for key,ceiling in (('steps',64),('data',32),('events',8)):
        value=counts[key]
        if type(value) is not int or not (1 if key=='steps' else 0)<=value<=ceiling:
            raise ValueError('bounded count required')
    events=spec['events']
    if type(events) is not list or len(events)!=counts['events']:
        raise ValueError('complete ordered event specification required')
    previous=-1
    for event in events:
        if type(event) is not dict or set(event)!={'offset','kind','tag','proof'}:
            raise ValueError('complete event metadata required')
        offset=event['offset']
        if type(offset) is not int or not previous<offset<counts['steps']:
            raise ValueError('strict ordered retirement offsets required')
        previous=offset
        if event['kind'] not in ('CALL','TAIL','RETURN') or type(event['tag']) is not str or not event['tag'] or type(event['proof']) is not str or event['proof'] not in proofs:
            raise ValueError('bound allowed event required')
    points=spec['checkpoints']
    if type(points) is not dict or set(points)!={'outer_entry','helper0_entry','helper0_return','helper1_entry','helper1_return','outer_return'}:
        raise ValueError('complete helper and return checkpoints required')
    for point in points.values():
        if type(point) is not dict or set(point)!={'registers','known','cpsr','flags_known','sp','lr','depth','banks','frames','proofs'}:
            raise ValueError('full checkpoint equations required')
        if type(point['registers']) is not list or len(point['registers'])!=16 or any(type(x) is not str or not x for x in point['registers']):
            raise ValueError('all checkpoint GPR equations required')
        if any(type(point[k]) is not str or not point[k] for k in ('known','cpsr','flags_known','sp','lr','depth','banks','frames')):
            raise ValueError('explicit raw checkpoint equations required')
        if type(point['proofs']) is not list or not point['proofs'] or any(type(x) is not str or x not in proofs for x in point['proofs']):
            raise ValueError('bound checkpoint proofs required')
    return {'field_count':len(equations),'source_count':len(required_sources),
            'input_count':len(required_inputs),'expressions_evaluated':False,
            'mathematical_truth_checked':False,'execution_admitted':False}
