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

import prepare_native_post_classification as preparation
import check_native_post_classification as metadata
import result_classification_attempt as attempt_control
import run_native_caller_exchange as previous
import run_native_result_classification as classification
from post_classification_profile import path_indices
from record_clear_profile import same, strict_json

FINAL='NATIVE_POST_CLASSIFICATION_PASS conditional_schedules=48 old=221 max_additional=14 max_data=1 max_events=2 pending=1'
ENTRY_ARGUMENT='--reviewed-post-classification-batch'
MAX_LOG_BYTES=256*1024
RESULT_FIELDS=previous.RESULT_FIELDS|{'control_synced','control_error'}

def witness_row(line,token):
    pieces=line.split(' ')
    keys=['stage','manifest','case','first','quantum','fixture','version','destination','r','known','cpsr','flags',
        'steps','memory','cycles','compiled','path','now','turns','deadline','next','remaining','q','pending','events','journal']
    if pieces[0]!='NATIVE_POST_WITNESS' or len(pieces)!=len(keys)+1:raise ValueError('exact private scalar record required')
    values={}
    for key,piece in zip(keys,pieces[1:]):
        if not piece.startswith(key+'='):raise ValueError('canonical ordered witness fields required')
        values[key]=piece[len(key)+1:]
    if values['stage'] not in ('input','exit') or values['manifest']!=token:raise ValueError('exact stage/manifest binding required')
    for key in keys[2:]:
        width=16 if key=='r' else 2 if key in ('steps','memory','cycles','compiled','path','q','journal') else 1
        hex_value=key in ('r','known','cpsr','flags','path');parts=values[key].split(',')
        pattern=r'[0-9a-f]{8}' if hex_value else r'(0|[1-9][0-9]*)'
        if len(parts)!=width or any(not re.fullmatch(pattern,v) for v in parts):raise ValueError('canonical witness scalar width required')
        number=[int(v,16 if hex_value else 10) for v in parts]
        limit=0xffffffffffffffff if key in ('steps','memory','cycles','compiled','now','turns','deadline','journal') else 0xffffffff
        if any(v>limit for v in number):raise ValueError('bounded witness integer required')
        values[key]=number if width>1 else number[0]
    if values['version']!=1 or values['pending']!=1 or values['events']!=0 or values['known']&~0xffff or values['flags']&~0xf0000000:
        raise ValueError('typed current-world witness required')
    return values

def post_outcomes(raw,approved):
    if type(raw) is not bytes or len(raw)>MAX_LOG_BYTES:raise ValueError('bounded captured result log required')
    try:text=raw.decode('ascii')
    except UnicodeDecodeError:raise ValueError('ASCII private record required')
    lines=text.splitlines()
    if len(lines)!=694 or not text.endswith('\n') or lines[-1]!=FINAL:raise ValueError('exact694-line complete new grammar required')
    entry=re.compile(r'NATIVE_POST_CLASSIFICATION_ENTRY_PASS case=([0-9]+) first=([0-9]+) quantum=([0-9]+) fixture=([0-9]+) old=221 history=([0-9]+) now=([0-9]+) deadline=([0-9]+) pending=1')
    result=re.compile(r'NATIVE_POST_CLASSIFICATION_CASE_PASS case=([0-9]+) first=([0-9]+) quantum=([0-9]+) fixture=([0-9]+) retired=([0-9]+) data=([0-9]+) events=([0-9]+) history=([0-9]+) now=([0-9]+) deadline=([0-9]+) cpu0_steps=([0-9]+) cpu1_steps=([0-9]+) witness=full pending=1')
    legacy=[];entries={};results={};witnesses={};positions={}
    for index,line in enumerate(lines[:-1]):
        if line.startswith('NATIVE_POST_WITNESS'):
            v=witness_row(line,approved['manifest_sha256']);key=tuple(v[n] for n in ('case','first','quantum','fixture'));kind=v['stage']
            if (kind,key) in witnesses:raise ValueError('duplicate stage/case witness')
            witnesses[kind,key]=v;positions[kind,key]=index;continue
        match=entry.fullmatch(line) or result.fullmatch(line)
        if match:
            row=tuple(map(int,match.groups()));key=row[:4];kind='entry' if line.startswith('NATIVE_POST_CLASSIFICATION_ENTRY') else 'result'
            table=entries if kind=='entry' else results
            if key in table:raise ValueError('duplicate post-classification case')
            table[key]=row[4:];positions[kind,key]=index
        else:legacy.append(line)
    inherited=classification.exact_outcomes(('\n'.join(legacy)+'\n').encode(),approved['inherited'])
    producer={tuple(v[:4]):tuple(v[4:]) for v in inherited['classification']};p=approved['profile']
    if set(entries)!=set(producer) or set(results)!=set(producer) or set(witnesses)!={(k,key) for key in producer for k in ('input','exit')}:
        raise ValueError('exact48 producer/input/entry/exit/result groups required')
    for key,before in producer.items():
        H=witnesses['input',key];E=witnesses['exit',key];history,now,deadline,cpu0,cpu1=before
        if entries[key]!=(history,now,deadline) or H['journal']!=[history,512] or H['now']!=now or H['deadline']!=deadline or H['steps']!=[cpu0,cpu1]:
            raise ValueError('fresh producer/input scalar binding differs')
        destination=p['producer_destination'];kind=int(H['r'][0]!=0)
        producer_known=0xe001|(1<<destination)
        if H['known']&producer_known!=producer_known:raise ValueError('producer required register knownness missing')
        nz=(H['r'][0]&0x80000000)|(0x40000000 if H['r'][0]==0 else 0)
        if H['flags']&0xc0000000!=0xc0000000 or H['cpsr']&0xc0000000!=nz:raise ValueError('producer NZ knownness/result relation differs')
        if H['cpsr']&~0xf00000ff or E['cpsr']&~0xf00000ff or H['cpsr']&0xbf!=0x9f:
            raise ValueError('producer/exit modeled CPSR bits or input control invalid')
        if any(not 1<=q<=16 for q in H['q']+E['q']) or H['q']!=[key[2],key[2]] or H['next']!=0 or H['remaining']>H['q'][0]:
            raise ValueError('producer quantum range/case relation or counted scheduler invalid')
        if H['destination']!=destination or E['destination']!=destination or \
           H['r'][destination]!=H['r'][0] or H['r'][15]!=p['entry'][kind]:raise ValueError('actual classification relation required')
        roles=path_indices(kind,H['r'][p['tested_register'][0]],H['r'][p['tested_register'][1]])
        early=len(roles)==2;store=2 in roles;count=len(roles);events=0 if early else 2
        required=(1<<p['tested_register'][kind])
        if not early:required|=(1<<p['tested_register'][1])|(1<<p['restore_register'])
        if store:required|=(1<<p['store_base_register'])|(1<<p['store_value_register'])|2
        if H['known']&required!=required or H['cpsr']&0x3f!=0x1f or E['cpsr']&0x3f!=0x1f or E['flags']!=0xf0000000:
            raise ValueError('known selected operands and all-flags exit required')
        if not early and H['r'][p['restore_register']]&~(0xc0 if 6 in roles else 0x80):raise ValueError('source-bound restoration input mask required')
        if store and (H['r'][p['store_base_register']]&1 or H['r'][p['store_base_register']]>0xfffffffa):raise ValueError('bounded aligned store address required')
        operand=H['r'][p['tested_register'][0 if early else 1]]
        flags=(operand&0x80000000)|(0x40000000 if operand==0 else 0)|0x20000000
        status=(H['cpsr']&~0xf0000000)|flags;registers=list(H['r']);known=H['known'];control=status
        if not early:
            mask=0xc0 if 6 in roles else 0x80;temp=(status&~mask)|H['r'][p['restore_register']]
            registers[p['status_register']]=status;registers[p['temporary_register']]=temp;registers[0]=status&mask
            registers[14]=p['pc'][6 if 6 in roles else 8]+4;known|=(1<<p['status_register'])|(1<<p['temporary_register'])|0x4001
            control=(status&~255)|(temp&255)
        registers[15]=p['stop'][0 if early else 1]
        if E['r']!=registers or E['known']!=known or E['cpsr']!=control:raise ValueError('fixed scalar result/register preservation differs')
        expected=(count,int(store),events,history+events,now+count,deadline,cpu0+count,cpu1)
        if results[key]!=expected or deadline<=now+count or E['steps']!=[cpu0+count,cpu1] or E['memory']!=[H['memory'][0]+int(store),H['memory'][1]] or \
           E['cycles']!=[H['cycles'][0]+count,H['cycles'][1]] or E['compiled']!=[H['compiled'][0]+count,H['compiled'][1]] or \
           E['journal']!=[history+events,512] or E['now']!=now+count or E['turns']!=H['turns']+count or E['deadline']!=deadline or E['q']!=H['q'] or E['next']!=0:
            raise ValueError('exact bounded post-window scalar accounting differs')
        q=H['q'][0];r=H['remaining'] if H['next']==0 else 0
        if not 1<=q<=16 or H['next']>1 or H['remaining']>H['q'][H['next']] or E['remaining']!=(r-count if r>count else (q-(count-r)%q)%q):
            raise ValueError('counted scheduler remainder differs')
        path=H['path'][0]
        for role in roles:path=((path^p['pc'][role])*16777619)&0xffffffff
        if E['path']!=[path,H['path'][1]] or E['r'][15]!=p['stop'][0 if early else 1]:raise ValueError('exact reached stop/path required')
        at=positions['input',key]
        predecessor='NATIVE_RESULT_CLASSIFICATION_CASE_PASS case=%d first=%d quantum=%d fixture=%d retired=2 data=0 events=0 history=%d now=%d deadline=%d cpu0_steps=%d cpu1_steps=%d witness=full pending=1'%(*key,*before)
        if not at or lines[at-1]!=predecessor or [positions[k,key] for k in ('entry','exit','result')]!=[at+1,at+2,at+3]:
            raise ValueError('strict producer/input/entry/exit/result ordering required')
    return {'inherited':inherited,'post':[list(k+v) for k,v in sorted(results.items())],
        'witnesses':[witnesses[k,key] for key in sorted(producer) for k in ('input','exit')]}


def exact_outcomes(raw,approved):
    return post_outcomes(raw,approved)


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
          'command':[str(exe),ENTRY_ARGUMENT,manifest_hash],'attempt_kind':'one-reviewed-conditional-post-classification',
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
