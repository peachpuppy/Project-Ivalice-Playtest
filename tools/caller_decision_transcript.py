"""Strict private diagnostic grammar; no state restoration or guest evaluator."""
import hashlib
import re
from run_native_post_classification import witness_row as post_witness

FINAL='NATIVE_CALLER_DECISION_PASS conditional_schedules=48 old=236 additional=2 max_data=6 max_events=1 pending=1'
MAX_LOG_BYTES=256*1024
EXTRA=('taken','depth','frame_cpu','frame_tag','frame_mode','frame_sp','saved','known_words','opaque')
KEY=('case','first','quantum','fixture')

def witness_row(line,token):
    parts=line.split(' ')
    if parts[0]!='NATIVE_CALLER_DECISION_WITNESS' or len(parts)<10:raise ValueError('return witness framing')
    base=post_witness('NATIVE_POST_WITNESS '+' '.join(parts[1:-9]),token)
    for key,part in zip(EXTRA,parts[-9:]):
        if not part.startswith(key+'='):raise ValueError('ordered return fields')
        raw=part[len(key)+1:].split(',');width=6 if key=='saved' else 1
        hexadecimal=key in ('frame_tag','frame_sp','saved','known_words','opaque')
        pattern='[0-9a-f]{8}' if hexadecimal else '(0|[1-9][0-9]*)'
        if len(raw)!=width or any(not re.fullmatch(pattern,v) for v in raw):raise ValueError('canonical return field')
        values=[int(v,16 if hexadecimal else 10) for v in raw]
        if any(v>0xffffffff for v in values):raise ValueError('return field range')
        base[key]=values if width>1 else values[0]
    return base

def advance(remaining,quantum,count):
    return remaining-count if remaining>=count else (quantum-(count-remaining)%quantum)%quantum

def exact_outcomes(raw,approved):
    if type(raw) is not bytes or len(raw)>MAX_LOG_BYTES:raise ValueError('bounded result log')
    try:text=raw.decode('ascii')
    except UnicodeDecodeError:raise ValueError('ASCII result log')
    lines=text.splitlines()
    if len(lines)!=693 or not text.endswith('\n') or lines[-1]!=FINAL:raise ValueError('exact693-line complete return log')
    # The retained accepted caller transcript is a comparison witness only.
    # Nothing here creates a world, modifies native input, or dispatches a site.
    legacy=[line for line in lines[:-1] if not line.startswith('NATIVE_CALLER_DECISION_')]
    if hashlib.sha256(('\n'.join(legacy)+'\n').encode()).hexdigest()!=approved['caller_prefix_sha256']:
        raise ValueError('exact retained qualified caller-prefix diagnostics')
    fields='case=%d first=%d quantum=%d fixture=%d'
    tables={kind:{} for kind in ('producer_entry','producer_case','input','entry','exit','result')}
    positions={};formats={
        'producer_entry':'NATIVE_CALLER_DECISION_PRODUCER_ENTRY_PASS '+fields+' old=219 history=%d now=%d deadline=%d pending=1',
        'producer_case':'NATIVE_CALLER_DECISION_PRODUCER_CASE_PASS '+fields+' old=219 current=236 retired=17 data=9 events=3 history=%d now=%d deadline=%d cpu0_steps=%d cpu1_steps=%d witness=full pending=1',
        'entry':'NATIVE_CALLER_DECISION_ENTRY_PASS '+fields+' old=236 history=%d now=%d deadline=%d pending=1',
        'result':'NATIVE_CALLER_DECISION_CASE_PASS '+fields+' retired=2 data=6 events=1 cycles=8 history=%d now=%d deadline=%d cpu0_steps=%d cpu1_steps=%d witness=full pending=1'}
    patterns={kind:re.compile(re.escape(fmt).replace('%d','(0|[1-9][0-9]*)')) for kind,fmt in formats.items()}
    for index,line in enumerate(lines[:-1]):
        if not line.startswith('NATIVE_CALLER_DECISION_'):continue
        if line.startswith('NATIVE_CALLER_DECISION_WITNESS '):
            v=witness_row(line,approved['manifest_sha256']);kind=v['stage'];key=tuple(v[k] for k in KEY);value=v
        else:
            matches=[(kind,p.fullmatch(line)) for kind,p in patterns.items()]
            matches=[(k,m) for k,m in matches if m]
            if len(matches)!=1:raise ValueError('exact return summary row')
            kind,match=matches[0];numbers=tuple(map(int,match.groups()));key=numbers[:4];value=numbers[4:]
        if key in tables[kind]:raise ValueError('duplicate return row')
        tables[kind][key]=value;positions[kind,key]=index
    callers={tuple(v[:4]):tuple(v[4:]) for v in approved['caller_rows']}
    baseline={tuple(v[k] for k in KEY):v for v in approved['input236']}
    matrix={(c,f,q,v) for c in range(2) for f in range(2) for q in (1,2,4) for v in range(4)}
    if len(approved['caller_rows'])!=48 or len(approved['input236'])!=48 or set(callers)!=matrix or set(baseline)!=matrix or any(set(v)!=matrix for v in tables.values()):
        raise ValueError('exact48-case return matrix')
    p=approved['profile'];registers=[r for r in range(15) if p['restore_mask']&(1<<r)]
    if len(registers)!=5 or p['restore_mask']&~0x8ff0 or not p['restore_mask']&0x8000:
        raise ValueError('fixed six-word return shape')
    for key,old in callers.items():
        h,now,deadline,s0,s1=old;H=tables['input'][key];E=tables['exit'][key]
        if tables['producer_entry'][key]!=(h,now,deadline) or tables['producer_case'][key]!=(h+3,now+17,deadline,s0+17,s1):
            raise ValueError('fresh actual219/classification2/post13/return2 accounting')
        # These scalar records are immutable diagnostics from accepted236,
        # never constructor input or a substitute for the native full factory.
        reference=baseline[key]
        for name,value in reference.items():
            if name not in ('stage','manifest','destination') and H.get(name)!=value:raise ValueError('qualified236 scalar continuity')
        if tables['entry'][key]!=(h+3,now+17,deadline) or H['journal']!=[h+3,512] or H['steps']!=[s0+17,s1] or H['now']!=now+17:
            raise ValueError('actual236 entry relation')
        required=0xa001
        if H['known']&required!=required or H['r'][15]!=p['pc'][0] or H['r'][0]!=0 or H['taken']!=1 or H['flags']!=0xf0000000 or H['cpsr']&63!=31 or \
           H['next'] or H['q']!=[key[2],key[2]] or H['remaining']>key[2] or not 1<=H['depth']<=8:
            raise ValueError('known fresh input/mode/scheduler/frame')
        if H['frame_cpu'] or H['frame_mode']!=31 or H['frame_tag']!=p['stop'][1] or H['frame_sp']!=H['r'][13]+24 or H['r'][13]>0xffffffe7 or H['r'][13]&3:
            raise ValueError('source-linked typed frame relation')
        known_words=H['known_words'];opaque=0
        if known_words&~63 or not known_words&32 or H['saved'][5]!=p['stop'][1]:raise ValueError('known saved PC')
        expected=list(H['r']);known=H['known']
        for slot,reg in enumerate(registers):
            expected[reg]=H['saved'][slot]
            if known_words&(1<<slot):known|=1<<reg
            else:
                if H['saved'][slot]:raise ValueError('opaque saved word must remain unavailable')
                opaque|=1<<reg;known&=~(1<<reg)
        expected[13]+=24;expected[15]=p['stop'][1];known|=0xa000
        if H['opaque']!=opaque or E['r']!=expected or E['known']!=known or E['depth']!=H['depth']-1:
            raise ValueError('outer restore endpoint/knownness')
        for name in EXTRA:
            if name=='depth':continue
            if E[name]!=H[name]:raise ValueError('input frame/stack witness preserved')
        for name in ('version','destination','deadline','q','next','pending','events'):
            if E[name]!=H[name]:raise ValueError('preserved return scalar')
        if E['flags']!=0xf0000000 or E['cpsr']!=((H['cpsr']&0x0fffffff)|0x60000000):raise ValueError('exact CMP-zero full NZCV/preserved controls')
        if H['destination']!=0 or E['remaining']!=advance(H['remaining'],key[2],2):raise ValueError('return source/scheduler')
        for name,delta in [('steps',2),('memory',6),('cycles',8),('compiled',2)]:
            if E[name]!=[H[name][0]+delta,H[name][1]]:raise ValueError('fixed return/held-peer accounting')
        path=H['path'][0]
        for pc in p['pc']:path=((path^pc)*16777619)&0xffffffff
        if E['path']!=[path,H['path'][1]] or E['now']!=H['now']+2 or E['turns']!=H['turns']+2 or E['journal']!=[h+4,512] or deadline<=E['now']:
            raise ValueError('exact return time/history/path/deadline')
        if tables['result'][key]!=(h+4,now+19,deadline,s0+19,s1):raise ValueError('return summary accounting')
        at=positions['producer_entry',key]
        prior='NATIVE_CALLER_EXCHANGE_CASE_PASS '+fields+' retired=6 data=2 events=2 history=%d now=%d deadline=%d cpu0_steps=%d cpu1_steps=%d witness=full pending=1'
        if not at or lines[at-1]!=prior%(*key,*old) or [positions[k,key] for k in tables]!=list(range(at,at+6)):
            raise ValueError('strict fresh-producer/input/entry/exit/result ordering')
    return {'producer':[list(k+v) for k,v in sorted(tables['producer_case'].items())],
        'caller_decision':[list(k+v) for k,v in sorted(tables['result'].items())],
        'witnesses':[tables[kind][key] for key in sorted(matrix) for kind in ('input','exit')]}

def assessment(raw,code,timed_out,stable,approved):
    if type(code) is not int or code!=0 or timed_out is not False or stable is not True:return False,{}
    try:return True,exact_outcomes(raw,approved)
    except (ValueError,KeyError,TypeError,IndexError):return False,{}
