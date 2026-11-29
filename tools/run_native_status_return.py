"""Metadata-only by default. A future explicit reviewed run has one sealed attempt.

Never run this with --run during preparation. The inherited consumed attempt is
read-only evidence. This driver's executable identity and manifest token are new.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess

import prepare_native_status_return as preparation
import run_native_record_clear as previous
from record_clear_profile import same, strict_json

FINAL = 'NATIVE_STATUS_RETURN_PASS conditional_schedules=48 old=188 additional=25 data=16 events=5 pending=1'
ENTRY_ARGUMENT = '--reviewed-status-return-batch'
MAX_LOG_BYTES = 256*1024
RESULT_FIELDS = previous.RESULT_FIELDS
canonical = previous.canonical
unchanged = previous.unchanged
create_json = previous.create_json


def exact_outcomes(raw, approved):
    if type(raw) is not bytes or len(raw) > MAX_LOG_BYTES:
        raise ValueError('bounded captured status-return log bytes required')
    try: output = raw.decode('ascii')
    except UnicodeDecodeError: raise ValueError('ASCII native log required')
    lines = output.splitlines()
    if len(lines) != 307 or not output.endswith('\n') or lines[-1] != FINAL:
        raise ValueError('complete inherited+status307-line log/final required')
    entries, results, positions, legacy = {}, {}, {}, []
    entry = re.compile(r'NATIVE_STATUS_RETURN_ENTRY_PASS case=([0-9]+) first=([0-9]+) quantum=([0-9]+) fixture=([0-9]+) old=188 history=([0-9]+) now=([0-9]+) deadline=([0-9]+) pending=1')
    result = re.compile(r'NATIVE_STATUS_RETURN_CASE_PASS case=([0-9]+) first=([0-9]+) quantum=([0-9]+) fixture=([0-9]+) retired=25 data=16 events=5 history=([0-9]+) now=([0-9]+) deadline=([0-9]+) cpu0_steps=([0-9]+) cpu1_steps=([0-9]+) witness=full pending=1')
    for index, line in enumerate(lines[:-1]):
        match = entry.fullmatch(line) or result.fullmatch(line)
        if not match:
            legacy.append(line); continue
        values = tuple(map(int, match.groups())); key = values[:4]
        name = 'entry' if line.startswith('NATIVE_STATUS_RETURN_ENTRY_') else 'result'
        table = entries if name == 'entry' else results
        if key in table: raise ValueError('duplicate status-return matrix key')
        table[key] = values[4:]; positions[name, key] = index
    expected = {tuple(p['key'][:3])+('ABCD'.index(p['key'][3]),) for p in approved['profiles']}
    if len(expected) != 48 or set(entries) != expected or set(results) != expected:
        raise ValueError('exact unique48-case status-return entry/result required')
    for profile in approved['profiles']:
        key = tuple(profile['key'][:3])+('ABCD'.index(profile['key'][3]),)
        before = profile['entry']; h = before['whole_history_events']+7
        now = before['now']+39; deadline = before['pending']['deadline']
        if entries[key] != (h, now, deadline) or results[key] != (
                h+5, now+25, deadline, before['cpu_steps'][0]+64, before['cpu_steps'][1]):
            raise ValueError('status-return exact counters/history/time/peer differ')
        i = positions['entry', key]
        expected_clear = ('NATIVE_CLEAR_CASE_PASS case=%d first=%d quantum=%d fixture=%d retired=39 data=16 events=7 history=%d now=%d deadline=%d cpu0_steps=%d cpu1_steps=%d witness=full pending=1' %
                          (*key, h, now, deadline, before['cpu_steps'][0]+39, before['cpu_steps'][1]))
        if not i or lines[i-1] != expected_clear or positions['result', key] != i+1:
            raise ValueError('accepted188/entry/return ordering differs')
    inherited = previous.exact_outcomes(('\n'.join(legacy)+'\n').encode('ascii'), approved)
    return {'inherited': inherited, 'entry': [list(k+v) for k, v in sorted(entries.items())],
            'status_return': [list(k+v) for k, v in sorted(results.items())]}


def assessment(raw, code, timed_out, stable, approved):
    if type(code) is not int or code != 0 or timed_out is not False or stable is not True:
        return False, {}
    try: return True, exact_outcomes(raw, approved)
    except (ValueError, KeyError, TypeError, IndexError): return False, {}


def admission_record(checked, manifest_hash):
    return {'schema': 1, 'profile': preparation.PROFILE, 'scope': preparation.SCOPE,
            'checked': checked, 'manifest_sha256': manifest_hash, 'run_gate': 'enabled',
            'original_execution': False, 'live_gate': 'UNSATISFIED', 'review_required': True}


def attempt_record(checked, manifest_hash, admission_hash, exe):
    return {'schema': 1, 'profile': preparation.PROFILE, 'scope': preparation.SCOPE,
            'checked': checked, 'manifest_sha256': manifest_hash,
            'reviewed_admission_sha256': admission_hash, 'executable_sha256': checked[str(exe)],
            'command': [str(exe), ENTRY_ARGUMENT, manifest_hash],
            'attempt_kind': 'original-conditional-status-return', 'interpreter_linked': False,
            'game_booted': False, 'actual_boot_state_proved': False,
            'historical_qualifications_preserved': True}


def verify_saved(files, base, approved, checked, identity):
    seal = strict_json(files['seal'].read_bytes()); result = strict_json(files['result'].read_bytes())
    raw = files['log'].read_bytes()
    if not same(seal, base) or type(result) is not dict or set(result) != set(base)|RESULT_FIELDS or not same({k: result[k] for k in base}, base):
        raise ValueError('retained status-return attempt fields/identity differ')
    for name in ('timed_out', 'process_started', 'inputs_unchanged', 'admission_unchanged', 'native_verified'):
        if type(result[name]) is not bool: raise ValueError('typed retained outcome flags required')
    if result['exit_code'] is not None and type(result['exit_code']) is not int:
        raise ValueError('typed retained process exit required')
    passed, rows = assessment(raw, result['exit_code'], result['timed_out'], result['inputs_unchanged'], approved)
    passed = passed and result['process_started'] and result['admission_unchanged']
    if result['execution_log_sha256'] != hashlib.sha256(raw).hexdigest() or result['native_verified'] is not passed or result['actual_live_gate'] != ('PASS' if passed else 'UNVERIFIED') or not same(result['outcome_rows'], rows if passed else {}):
        raise ValueError('retained status-return result/log/claim differs')
    if not unchanged(checked) or not unchanged(identity): raise ValueError('retained identity changed')
    return result


def run(args):
    out = preparation.inherited.prepared.private_path(args.private_root, args.experiment)
    files = {name: canonical(out/file) for name, file in (
        ('admission', 'admission-frozen-private.json'), ('seal', 'execution-seal-private.json'),
        ('result', 'execution-result-private.json'), ('log', 'native-execution-private.log'))}
    attempted = any(os.path.lexists(files[name]) for name in ('seal', 'result', 'log'))
    if (args.run or args.freeze) and attempted: raise ValueError('attempt consumed; no automatic retry')
    if args.run and (type(args.reviewed_admission_sha256) is not str or not re.fullmatch('[a-f0-9]{64}', args.reviewed_admission_sha256)):
        raise ValueError('externally reviewed exact admission hash required')
    exe, checked, manifest_hash, approved = preparation.verify(args)
    exe = canonical(exe); expected = admission_record(checked, manifest_hash); admission_hash = None
    if files['admission'].exists():
        raw = files['admission'].read_bytes(); admission_hash = hashlib.sha256(raw).hexdigest()
        if args.run and admission_hash != args.reviewed_admission_sha256: raise ValueError('reviewed admission bytes differ')
        if not same(strict_json(raw), expected): raise ValueError('admission differs from fresh complete identity')
    if args.freeze:
        if files['admission'].exists(): raise ValueError('preserve frozen admission')
        if not unchanged(checked): raise ValueError('identity changed before freeze')
        create_json(files['admission'], expected)
        print(json.dumps({'admission_frozen': True, 'sha256': hashlib.sha256(files['admission'].read_bytes()).hexdigest(), 'original_execution': False, 'live_gate': 'UNSATISFIED'})); return
    if args.run and admission_hash is None: raise ValueError('reviewed frozen admission required')
    identity = {str(files['admission']): admission_hash} if admission_hash else {}
    base = attempt_record(checked, manifest_hash, admission_hash, exe)
    if not args.run:
        if attempted:
            if admission_hash is None or not all(files[name].is_file() for name in ('seal', 'result', 'log')):
                raise ValueError('incomplete sealed attempt; never retry')
            result = verify_saved(files, base, approved, checked, identity)
            print(json.dumps({'saved_outcome_verified': True, 'native_verified': result['native_verified']}))
        else: print(json.dumps({'metadata_verified': True, 'original_execution': False, 'live_gate': 'UNSATISFIED'}))
        return
    if not unchanged(checked) or not unchanged(identity): raise ValueError('pre-entry identity changed')
    create_json(files['seal'], base)  # Durable exclusive seal BEFORE process creation.
    started = False; timed_out = False; code = None
    with files['log'].open('xb') as log:
        entry_inputs = unchanged(checked); entry_admission = unchanged(identity)
        if entry_inputs and entry_admission:
            try:
                code = subprocess.run(base['command'], cwd=out, stdout=log, stderr=subprocess.STDOUT, timeout=40).returncode
                started = True
            except subprocess.TimeoutExpired: started = True; timed_out = True
            except OSError: pass  # Failed creation still consumes the sealed attempt.
    raw = files['log'].read_bytes(); stable = entry_inputs and unchanged(checked)
    admission_stable = entry_admission and unchanged(identity); stable = stable and admission_stable
    passed, rows = assessment(raw, code, timed_out, stable, approved); passed = passed and started
    create_json(files['result'], {**base, 'exit_code': code, 'timed_out': timed_out,
        'process_started': started, 'inputs_unchanged': stable, 'admission_unchanged': admission_stable,
        'native_verified': passed, 'actual_live_gate': 'PASS' if passed else 'UNVERIFIED',
        'execution_log_sha256': hashlib.sha256(raw).hexdigest(), 'outcome_rows': rows if passed else {}})
    print(json.dumps({'native_verified': passed, 'exit_code': code, 'timed_out': timed_out}))
    if not passed: raise SystemExit(1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('private-root', 'source', 'experiment'): parser.add_argument('--'+name, type=Path, required=True)
    action = parser.add_mutually_exclusive_group()
    action.add_argument('--freeze', action='store_true'); action.add_argument('--run', action='store_true')
    parser.add_argument('--reviewed-admission-sha256')
    run(parser.parse_args())


if __name__ == '__main__': main()
