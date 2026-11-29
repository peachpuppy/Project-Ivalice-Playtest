"""Metadata by default. --run needs separate concrete owner/review authority.

Preparation must NEVER call --run or invoke its original executable for any reason.
The explicit runtime action seals one attempt before process creation; no retry.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess

import prepare_native_result_classification as preparation
import check_native_result_classification as metadata
import result_classification_attempt as attempt_control
import run_native_caller_exchange as previous
from record_clear_profile import same, strict_json

FINAL='NATIVE_RESULT_CLASSIFICATION_PASS conditional_schedules=48 old=219 additional=2 data=0 events=0 pending=1'
ENTRY_ARGUMENT='--reviewed-result-classification-batch'
MAX_LOG_BYTES=256*1024
RESULT_FIELDS=previous.RESULT_FIELDS|{'control_synced','control_error'}


def exact_outcomes(raw,approved):
    if type(raw) is not bytes or len(raw)>MAX_LOG_BYTES:raise ValueError('bounded captured result log required')
    try:text=raw.decode('ascii')
    except UnicodeDecodeError:raise ValueError('ASCII result log required')
    lines=text.splitlines()
    if len(lines)!=501 or not text.endswith('\n') or lines[-1]!=FINAL:raise ValueError('exact501-line complete log required')
    entry=re.compile(r'NATIVE_RESULT_CLASSIFICATION_ENTRY_PASS case=([0-9]+) first=([0-9]+) quantum=([0-9]+) fixture=([0-9]+) old=219 history=([0-9]+) now=([0-9]+) deadline=([0-9]+) pending=1')
    result=re.compile(r'NATIVE_RESULT_CLASSIFICATION_CASE_PASS case=([0-9]+) first=([0-9]+) quantum=([0-9]+) fixture=([0-9]+) retired=2 data=0 events=0 history=([0-9]+) now=([0-9]+) deadline=([0-9]+) cpu0_steps=([0-9]+) cpu1_steps=([0-9]+) witness=full pending=1')
    entries={};results={};positions={};legacy=[]
    for index,line in enumerate(lines[:-1]):
        match=entry.fullmatch(line) or result.fullmatch(line)
        if not match:legacy.append(line);continue
        row=tuple(map(int,match.groups()));key=row[:4]
        kind='entry' if line.startswith('NATIVE_RESULT_CLASSIFICATION_ENTRY_') else 'result'
        table=entries if kind=='entry' else results
        if key in table:raise ValueError('duplicate classification matrix key')
        table[key]=row[4:];positions[kind,key]=index
    inherited=previous.exact_outcomes(('\n'.join(legacy)+'\n').encode(),approved)
    producer={tuple(row[:4]):tuple(row[4:]) for row in inherited['caller_exchange']}
    if len(producer)!=48 or set(entries)!=set(producer) or set(results)!=set(producer):raise ValueError('exact48-case producer/entry/result matrix required')
    for key,before in producer.items():
        history,now,deadline,cpu0,cpu1=before
        if entries[key]!=(history,now,deadline) or results[key]!=(history,now+2,deadline,cpu0+2,cpu1) or deadline<=now+2:
            raise ValueError('exact2/0/0/held-peer accounting differs')
        predecessor='NATIVE_CALLER_EXCHANGE_CASE_PASS case=%d first=%d quantum=%d fixture=%d retired=6 data=2 events=2 history=%d now=%d deadline=%d cpu0_steps=%d cpu1_steps=%d witness=full pending=1'%(*key,*before)
        at=positions['entry',key]
        if not at or lines[at-1]!=predecessor or positions['result',key]!=at+1:raise ValueError('strict producer/entry/result ordering required')
    return {'inherited':inherited,'entry':[list(k+v) for k,v in sorted(entries.items())],
            'classification':[list(k+v) for k,v in sorted(results.items())]}


def assessment(raw,code,timed_out,stable,approved):
    if type(code) is not int or code!=0 or timed_out is not False or stable is not True:return False,{}
    try:return True,exact_outcomes(raw,approved)
    except (ValueError,KeyError,TypeError,IndexError):return False,{}


def execute(args):
    out=preparation.inherited.prepared.private_path(args.private_root,args.experiment)
    files={n:out/p for n,p in [('admission','admission-frozen-private.json'),('seal','execution-seal-private.json'),
                              ('result','execution-result-private.json'),('log','native-execution-private.log')]}
    attempted=any(os.path.lexists(files[n]) for n in ('seal','result','log'))
    if args.run and attempted:raise ValueError('attempt already sealed; never retry/rebind')
    if args.run and (args.entry_gate!='guarded' or type(args.reviewed_admission_sha256) is not str or not re.fullmatch('[a-f0-9]{64}',args.reviewed_admission_sha256)):
        raise ValueError('guarded image and externally reviewed exact admission required')
    exe,checked,manifest_hash,approved=preparation.verify(args)
    control=metadata.bound_control(out,manifest_hash)
    if not files['admission'].is_file():raise ValueError('frozen admission required')
    admission_raw=files['admission'].read_bytes();admission_hash=hashlib.sha256(admission_raw).hexdigest()
    if not same(strict_json(admission_raw),metadata.admission(checked,manifest_hash,exe,args.entry_gate,control)):
        raise ValueError('frozen admission differs from complete current binding')
    control_record=attempt_control.consumption(control,manifest_hash,checked[str(exe)],admission_hash)
    base={'schema':1,'profile':preparation.PROFILE,'scope':preparation.SCOPE,'checked':checked,
          'manifest_sha256':manifest_hash,'admission_sha256':admission_hash,'executable_sha256':checked[str(exe)],
          'command':[str(exe),ENTRY_ARGUMENT,manifest_hash],'attempt_kind':'one-reviewed-conditional-result-classification',
          'historical_qualifications_preserved':True,'game_booted':False,'interpreter_linked':False,
          'attempt_control':control,'control_consumption':control_record}
    if not args.run:
        if attempted:
            if not all(files[n].is_file() for n in ('seal','result','log')):raise ValueError('incomplete sealed attempt; no retry')
            seal=strict_json(files['seal'].read_bytes());record=strict_json(files['result'].read_bytes());raw=files['log'].read_bytes()
            if type(record) is not dict or set(record)!=set(base)|set(RESULT_FIELDS) or \
                    not same(seal,base) or not same({k:record[k] for k in base},base):raise ValueError('saved attempt identity differs')
            if type(record['control_synced']) is not bool or \
                    (record['control_error'] is not None and type(record['control_error']) is not str):
                raise ValueError('typed persistence outcome required')
            passed,rows=assessment(raw,record['exit_code'],record['timed_out'],record['inputs_unchanged'],approved)
            passed=passed and record['process_started'] is True and record['admission_unchanged'] is True
            passed=passed and record['control_synced'] is True and record['control_error'] is None
            state,consumed=attempt_control.inspect(out,control)
            if record['control_synced'] is True and (state!='CONSUMED' or not same(consumed,control_record)):
                raise ValueError('saved attempt lacks exact consumed authority')
            if record['native_verified'] is not passed or record['execution_log_sha256']!=hashlib.sha256(raw).hexdigest() or \
                    record['actual_live_gate']!=('PASS' if passed else 'UNVERIFIED') or \
                    not same(record['outcome_rows'],rows if passed else {}) or not previous.unchanged(checked):
                raise ValueError('saved result/log/current identities differ')
            print(json.dumps({'saved_outcome_verified':True,'native_verified':passed}));return
        if attempt_control.inspect(out,control)[0]!='UNUSED':raise ValueError('consumed/ambiguous control; no retry')
        print(json.dumps({'metadata_verified':True,'entry_gate':args.entry_gate,'run_permission':'OFF','original_execution':False,'live_gate':'UNSATISFIED'}));return
    if admission_hash!=args.reviewed_admission_sha256:raise ValueError('externally reviewed admission bytes differ')
    identity={str(files['admission']):admission_hash}
    if not previous.unchanged(checked) or not previous.unchanged(identity):raise ValueError('pre-entry drift')
    if attempt_control.inspect(out,control)[0]!='UNUSED':raise ValueError('consumed/ambiguous control; no retry')
    previous.create_json(files['seal'],base) # Exclusive informational receipt, NOT the durability authority.
    started=False;timed_out=False;code=None;control_synced=False;control_error=None
    with files['log'].open('xb') as stream:
        entry_inputs=previous.unchanged(checked);entry_admission=previous.unchanged(identity)
        if entry_inputs and entry_admission:
            try:
                with attempt_control.consume_existing(out,control,control_record):
                    control_synced=True
                    try:
                        code=subprocess.run(base['command'],cwd=out,stdout=stream,stderr=subprocess.STDOUT,timeout=40).returncode
                        started=True
                    except subprocess.TimeoutExpired:started=True;timed_out=True
                    except OSError:pass # A failed creation still consumes the synced control.
            except (OSError,ValueError) as error:control_error=type(error).__name__+': '+str(error)
    raw=files['log'].read_bytes();stable=entry_inputs and previous.unchanged(checked)
    admission_stable=entry_admission and previous.unchanged(identity)
    stable=stable and admission_stable and control_synced and control_error is None
    passed,rows=assessment(raw,code,timed_out,stable,approved);passed=passed and started
    previous.create_json(files['result'],{**base,'exit_code':code,'timed_out':timed_out,'process_started':started,
        'inputs_unchanged':stable,'admission_unchanged':admission_stable,'native_verified':passed,
        'control_synced':control_synced,'control_error':control_error,
        'actual_live_gate':'PASS' if passed else 'UNVERIFIED','execution_log_sha256':hashlib.sha256(raw).hexdigest(),
        'outcome_rows':rows if passed else {}})
    print(json.dumps({'native_verified':passed,'exit_code':code,'timed_out':timed_out,'attempt':'CONSUMED'}))
    if not passed:raise SystemExit(1)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','source','experiment'):parser.add_argument('--'+n,type=Path,required=True)
    parser.add_argument('--entry-gate',choices=('disabled','guarded'),default='guarded')
    parser.add_argument('--run',action='store_true')
    parser.add_argument('--reviewed-admission-sha256')
    execute(parser.parse_args())


if __name__=='__main__':main()
