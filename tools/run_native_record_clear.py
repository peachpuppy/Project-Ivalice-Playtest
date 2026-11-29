"""Verify/freeze by default. One reviewed 40-second original attempt, never retry.

The --run action is a separate release step after independent pre-entry review.
All entry/timeout/failure records are retained; saved verification never launches.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import prepare_record_clear_run as preparation
from record_clear_profile import strict_json,same
from run_native_exmem import outcome_details as predecessor_outcomes,FINAL as PREDECESSOR_FINAL

FINAL='NATIVE_CLEAR_PASS conditional_schedules=48 old=149 additional=39 data=16 events=7 pending=1'
ENTRY_ARGUMENT='--reviewed-record-clear-batch'
MAX_LOG_BYTES=128*1024
RESULT_FIELDS={'exit_code','timed_out','process_started','inputs_unchanged','admission_unchanged',
               'native_verified','actual_live_gate','execution_log_sha256','outcome_rows'}


def exact_outcomes(raw,approved):
    if type(raw) is not bytes or len(raw)>MAX_LOG_BYTES:raise ValueError('bounded captured log bytes required')
    try:output=raw.decode('ascii')
    except UnicodeDecodeError:raise ValueError('ASCII native log required')
    lines=output.splitlines()
    if len(lines)!=210 or not output.endswith('\n') or lines[-1]!=FINAL:raise ValueError('complete record-clear log/final required')
    entries={};results={};positions={};legacy=[]
    entry=re.compile(r'NATIVE_CLEAR_ENTRY_PASS case=([0-9]+) first=([0-9]+) quantum=([0-9]+) fixture=([0-9]+) old=149 history=([0-9]+) now=([0-9]+) deadline=([0-9]+) pending=1')
    result=re.compile(r'NATIVE_CLEAR_CASE_PASS case=([0-9]+) first=([0-9]+) quantum=([0-9]+) fixture=([0-9]+) retired=39 data=16 events=7 history=([0-9]+) now=([0-9]+) deadline=([0-9]+) cpu0_steps=([0-9]+) cpu1_steps=([0-9]+) witness=full pending=1')
    for i,line in enumerate(lines[:-1]):
        match=entry.fullmatch(line) or result.fullmatch(line)
        if not match:legacy.append(line);continue
        values=tuple(map(int,match.groups()));key=values[:4];is_entry=line.startswith('NATIVE_CLEAR_ENTRY_')
        table=entries if is_entry else results
        if key in table:raise ValueError('duplicate clear entry/result key')
        table[key]=values[4:];positions[('entry' if is_entry else 'result',key)]=i
    expected_keys={(p['key'][0],p['key'][1],p['key'][2],'ABCD'.index(p['key'][3])) for p in approved['profiles']}
    if len(expected_keys)!=48 or set(entries)!=expected_keys or set(results)!=expected_keys:raise ValueError('exact unique 48-case entry/result matrices required')
    for profile in approved['profiles']:
        key=tuple(profile['key'][:3])+('ABCD'.index(profile['key'][3]),);before=profile['entry']
        if entries[key]!=(before['whole_history_events'],before['now'],before['pending']['deadline']) or results[key]!=(
                before['whole_history_events']+7,before['now']+39,before['pending']['deadline'],
                before['cpu_steps'][0]+39,before['cpu_steps'][1]):raise ValueError('actual clear counters/history/time/pending differ')
        i=positions['entry',key]
        expected_old='NATIVE_EXMEM_CASE_PASS case=%d first=%d quantum=%d fixture=%d steps=149 cpu0=128 cpu1=21 io=4 history=%d now=%d deadline=%d pending=1'%(
            *key,before['whole_history_events'],before['now'],before['pending']['deadline'])
        if not i or lines[i-1]!=expected_old or positions['result',key]!=i+1:raise ValueError('actual old149/entry/return order differs')
    old=predecessor_outcomes('\n'.join(legacy+[PREDECESSOR_FINAL])+'\n',approved['expected'])
    return {'predecessor':old,'entry':[list(k+v) for k,v in sorted(entries.items())],
            'clear':[list(k+v) for k,v in sorted(results.items())]}


def assessment(raw,code,timed_out,unchanged,approved):
    if type(code) is not int or code!=0 or timed_out is not False or unchanged is not True:return False,{}
    try:return True,exact_outcomes(raw,approved)
    except (ValueError,KeyError,TypeError,IndexError):return False,{}


def canonical(path):
    path=Path(path).absolute()
    if path.resolve()!=path:raise ValueError('identity path changed through a link')
    return path


def unchanged(checked):
    try:return all(hashlib.sha256(canonical(name).read_bytes()).hexdigest()==digest for name,digest in checked.items())
    except (ValueError,OSError):return False


def create_json(path,record):
    with path.open('x',encoding='utf-8') as stream:stream.write(json.dumps(record,indent=2)+'\n')


def admission_record(checked,manifest_hash):
    return {'schema':1,'profile':preparation.PROFILE,'decision':'B','scope':preparation.SCOPE,
        'source_snapshot':preparation.SNAPSHOT,'checked':checked,'manifest_sha256':manifest_hash,
        'run_gate':'enabled','original_execution':False,'live_gate':'UNSATISFIED','review_required':True}


def attempt_record(checked,manifest_hash,admission_hash,exe):
    return {'schema':1,'profile':preparation.PROFILE,'decision':'B','scope':preparation.SCOPE,
        'source_snapshot':preparation.SNAPSHOT,'checked':checked,'manifest_sha256':manifest_hash,
        'reviewed_admission_sha256':admission_hash,'executable_sha256':checked[str(exe)],
        'command':[str(exe),ENTRY_ARGUMENT,manifest_hash],'attempt_kind':'original-conditional-record-clear',
        'interpreter_linked':False,'game_booted':False,'actual_boot_state_proved':False,
        'historical_qualifications_preserved':True}


def paths(args):
    out=preparation.prepared.private_path(args.private_root,args.experiment)
    result={name:out/file for name,file in (
        ('admission','admission-frozen-private.json'),('seal','execution-seal-private.json'),
        ('result','execution-result-private.json'),('log','native-execution-private.log'))}
    for path in result.values():canonical(path)
    return out,result


def verify_saved(files,base,approved,checked,admission_identity):
    # Hash and parse each retained record/log from the same captured bytes.
    seal=strict_json(files['seal'].read_bytes());result=strict_json(files['result'].read_bytes())
    raw=files['log'].read_bytes()
    if not same(seal,base) or type(result) is not dict or set(result)!=set(base)|RESULT_FIELDS or not same({k:result[k] for k in base},base):raise ValueError('retained attempt identity/fields differ')
    for key in ('timed_out','process_started','inputs_unchanged','admission_unchanged','native_verified'):
        if type(result[key]) is not bool:raise ValueError('typed retained outcome flags required')
    if result['exit_code'] is not None and type(result['exit_code']) is not int:raise ValueError('typed retained exit required')
    if result['execution_log_sha256']!=hashlib.sha256(raw).hexdigest():raise ValueError('captured result/log identity differs')
    passed,rows=assessment(raw,result['exit_code'],result['timed_out'],result['inputs_unchanged'],approved)
    passed=passed and result['process_started'] and result['admission_unchanged']
    if result['native_verified'] is not passed or result['actual_live_gate']!=('PASS' if passed else 'UNVERIFIED') or not same(result['outcome_rows'],rows if passed else {}):raise ValueError('retained runtime comparison/claim differs')
    if not unchanged(checked) or not unchanged(admission_identity):raise ValueError('retained attempt inputs/admission changed')
    return result


def run(args):
    out,files=paths(args)
    # A failed launch/partial attempt still consumes the sole attempt. Refuse
    # before verification so an incomplete result can never cause a retry.
    attempted=any(os.path.lexists(files[name]) for name in ('seal','result','log'))
    if (args.run or args.freeze) and attempted:raise ValueError('original attempt already consumed; preserve it, no retry')
    if args.run and (type(args.reviewed_admission_sha256) is not str or not re.fullmatch('[a-f0-9]{64}',args.reviewed_admission_sha256)):
        raise ValueError('externally reviewed exact admission hash required')
    exe,checked,mh,approved=preparation.verify(args);exe=canonical(exe)
    expected=admission_record(checked,mh);admission_hash=None
    if files['admission'].exists():
        raw=files['admission'].read_bytes();admission_hash=hashlib.sha256(raw).hexdigest()
        if args.run and admission_hash!=args.reviewed_admission_sha256:raise ValueError('reviewed admission bytes differ')
        if not same(strict_json(raw),expected):raise ValueError('frozen admission differs from fresh complete identity')
    if args.freeze:
        if files['admission'].exists():raise ValueError('admission already frozen; preserve it')
        if not unchanged(checked):raise ValueError('inputs changed before admission freeze')
        preparation.stable();create_json(files['admission'],expected)
        print(json.dumps({'admission_frozen':True,'sha256':hashlib.sha256(files['admission'].read_bytes()).hexdigest(),
            'original_execution':False,'live_gate':'UNSATISFIED'}));return
    if args.run and admission_hash is None:raise ValueError('reviewed frozen admission required')
    identity={str(files['admission']):admission_hash} if admission_hash else {}
    base=attempt_record(checked,mh,admission_hash,exe)
    if not args.run:
        if attempted:
            if admission_hash is None or not all(files[name].is_file() for name in ('seal','result','log')):raise ValueError('incomplete retained attempt; never retry')
            result=verify_saved(files,base,approved,checked,identity)
            print(json.dumps({'saved_outcome_verified':True,'native_verified':result['native_verified']}))
        else:print(json.dumps({'metadata_verified':True,'original_execution':False,'live_gate':'UNSATISFIED'}))
        return
    if not unchanged(checked) or not unchanged(identity):raise ValueError('pre-entry identity changed')
    preparation.stable();create_json(files['seal'],base)
    started=False;timed_out=False;code=None
    with files['log'].open('xb') as log:
        entry_inputs=unchanged(checked);entry_admission=unchanged(identity)
        if entry_inputs and entry_admission:
            try:
                code=subprocess.run(base['command'],cwd=out,stdout=log,stderr=subprocess.STDOUT,timeout=40).returncode;started=True
            except subprocess.TimeoutExpired:started=True;timed_out=True
            except OSError:pass # Sealed failed launch is terminal, never retried.
    raw=files['log'].read_bytes();post_inputs=unchanged(checked);post_admission=unchanged(identity)
    try:preparation.stable();source_stable=True
    except (ValueError,OSError):source_stable=False
    admission_stable=entry_admission and post_admission
    inputs_stable=entry_inputs and post_inputs and admission_stable and source_stable
    passed,rows=assessment(raw,code,timed_out,inputs_stable,approved);passed=passed and started
    result={**base,'exit_code':code,'timed_out':timed_out,'process_started':started,
        'inputs_unchanged':inputs_stable,'admission_unchanged':admission_stable,'native_verified':passed,
        'actual_live_gate':'PASS' if passed else 'UNVERIFIED','execution_log_sha256':hashlib.sha256(raw).hexdigest(),
        'outcome_rows':rows if passed else {}}
    create_json(files['result'],result)
    print(json.dumps({'native_verified':passed,'exit_code':code,'timed_out':timed_out,'inputs_unchanged':inputs_stable}))
    if not passed:raise SystemExit(1)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','source','experiment'):parser.add_argument('--'+name,type=Path,required=True)
    action=parser.add_mutually_exclusive_group();action.add_argument('--freeze',action='store_true');action.add_argument('--run',action='store_true')
    parser.add_argument('--reviewed-admission-sha256');args=parser.parse_args()
    preparation.SNAPSHOT=preparation.snapshot();run(args)


if __name__=='__main__':main()
