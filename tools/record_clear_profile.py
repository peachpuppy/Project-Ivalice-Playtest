"""Pure preparation metadata/closed-form C formatting; no guest evaluator/I/O.

Only retained decoded fact fields are projected to existing admission kinds.
No original word decoder, opcode executor or expression evaluator exists here.
"""
import hashlib
import json
import re


def strict_json(raw):
    def constant(value):raise ValueError('nonfinite metadata number')
    def pairs(items):
        result={}
        for key,value in items:
            if key in result:raise ValueError('duplicate metadata key')
            result[key]=value
        return result
    return json.loads(raw,object_pairs_hook=pairs,parse_constant=constant)


def same(a,b):
    if type(a) is not type(b):return False
    if isinstance(a,dict):return set(a)==set(b) and all(same(a[k],b[k]) for k in a)
    if isinstance(a,list):return len(a)==len(b) and all(same(x,y) for x,y in zip(a,b))
    return a==b


def exact_ids(expected,actual):
    for table in (expected,actual):
        if type(table) is not dict or not table:raise ValueError('nonempty identity table required')
        for name,value in table.items():
            if type(name) is not str or not name or type(value) is not str or not re.fullmatch('[a-f0-9]{64}',value):
                raise ValueError('canonical identity entry required')
    if expected!=actual:raise ValueError('exact identity keyset and values required')


def alias(term,definitions):
    seen=set()
    if type(term) is not str:raise ValueError('source term required')
    while term in definitions:
        if term in seen or len(seen)>=256:raise ValueError('cyclic or oversized source term')
        seen.add(term);term=definitions[term]
        if type(term) is not str:raise ValueError('source definition must be text')
    return term


def value_rule(term,definitions,identifier):
    term=alias(term,definitions)
    match=re.fullmatch(r'H.cpu0.r\[([0-9]+)\]',term)
    if match and int(match[1])<16:return [0,int(match[1]),0]
    if re.fullmatch('[0-9]+',term) and 0<=int(term)<=0xffffffff:return [1,0,int(term)]
    if term=='H.cpu0.r[13] - 24':return [2,13,24]
    if term=='read16(H.memory, recorded_shared_field)' and type(identifier) is int and 0<=identifier<13:
        # This simplification REQUIRES the separately checked identifier equality.
        return [0,identifier,0]
    raise ValueError('term outside reviewed closed-form field grammar')


def fact_metadata(row):
    """Project existing facts, not raw-word fields. Restricted reviewed subset."""
    if type(row) is not dict or type(row.get('cond')) is not int or row['cond'] not in (0,1,14):
        raise ValueError('known retained condition required')
    if type(row.get('op')) is not str:raise ValueError('retained operation name required')
    op=row['op'].lower();reads=writes=registers=0;kind='DATA'
    def bit(register):
        if type(register) is not int or not 0<=register<16:raise ValueError('retained register required')
        return 0 if register==15 else 1<<register
    if op in ('mov','mvn','cmp'):
        if op!='cmp' and (type(row.get('flags')) is not int or row['flags']!=0):raise ValueError('explicit nonflag data fact required')
        if not row['immediate']:
            if row['stype'] or row['sreg'] or row['samount']:raise ValueError('unshifted retained operand required')
            reads|=bit(row['srm'])
        if op=='cmp':reads|=bit(row['rn'])
        else:
            if row['rd']>=15:raise ValueError('ordinary destination required')
            writes=bit(row['rd'])
    elif op in ('ldr','ldrh','str','strh'):
        if row['mreg'] or not row['pre'] or row['wb'] or row['rd']>=15:raise ValueError('fixed retained memory fact required')
        reads|=bit(row['mrn']);kind='LOAD' if op.startswith('ldr') else 'STORE'
        if kind=='LOAD':writes=bit(row['rd'])
        else:reads|=bit(row['rd'])
    elif op in ('stm','ldm'):
        if row['brn']!=13 or not row['bl_wb']:raise ValueError('checked stack fact required')
        registers=row['regs'];reads=1<<13;writes=1<<13
        if type(registers) is not int or not 0<registers<=65535 or registers&(1<<13):raise ValueError('bounded stack register list required')
        if op=='stm':
            if row['bl_load'] or not row['bl_pre'] or row['bl_add']:raise ValueError('descending save fact required')
            kind='SAVE_BLOCK'
        else:
            if not row['bl_load'] or row['bl_pre'] or not row['bl_add'] or not registers&0x8000:raise ValueError('ascending return fact required')
            kind='RETURN';writes|=registers&0x7fff
    elif op=='bx':reads=bit(row['rm'])|(1<<13);kind='RETURN' if row['rm']==14 else 'TAIL'
    elif op=='bl':reads=1<<13;writes=1<<14;kind='CALL'
    elif op=='b':kind='BRANCH'
    else:raise ValueError('operation outside retained source fact subset')
    return {'reads':reads,'writes':writes,'flags':0x40000000 if row['cond'] in (0,1) else 0,'kind':kind,'registers':registers,'thumb':0}


def complete_path(package,addendum,cfg,helpers,guard):
    spec=package['specification'];count=spec['counts']['steps'];path=[None]*count
    if not same(spec['counts'],{'steps':39,'data':16,'events':7}):raise ValueError('reviewed original counts required')
    indexed={r['pc']:r for r in cfg['all_decoded_rows']};seals={int(pc):word for pc,word in addendum['required_entry_constraint_additions'][0]['sites'].items()}
    event_offsets={e['offset'] for e in spec['events']};false={guard['mismatch_move']['pc'],guard['early_return']['pc']}
    def put(offset,pc,word,data):
        if type(offset) is not int or not 0<=offset<count or path[offset] is not None:raise ValueError('exact path offset ownership required')
        path[offset]={'pc':pc,'word':word,'data':data,'events':int(offset in event_offsets)}
    caller=package['ordered_events'][0]['pc'];put(0,caller,seals[caller],0)
    for source in package['source_rows']:
        row=indexed[source['pc']];op=row['op'].lower();data=0
        if row['pc'] not in false:
            if op in ('ldr','ldrh','str','strh'):data=1
            if op in ('stm','ldm'):data=bin(row['regs']).count('1')
        if source['word']!=row['raw'] or seals[row['pc']]!=row['raw']:raise ValueError('retained root identity differs')
        put(source['offset'],row['pc'],row['raw'],data)
    for i,helper in enumerate(helpers):
        call=spec['events'][2+2*i];sites=helper['accepted_site_descriptors']
        if len(sites)!=(5 if i==0 else 6):raise ValueError('retained helper length differs')
        for j,site in enumerate(sites):put(call['offset']+1+j,site['pc'],site['word'],0)
    if any(x is None for x in path) or sum(x['data'] for x in path)!=16 or sum(x['events'] for x in path)!=7:
        raise ValueError('complete exact path accounting required')
    if {x['pc']:x['word'] for x in path}!={pc:w for pc,w in seals.items() if pc!=int(spec['events'][-1]['tag'])}:
        raise ValueError('path/sealing keysets differ')
    return path


def profile(package,addendum,path,row,guard,footprint,callback):
    spec=package['specification'];definitions=package['definitions'];identifier=guard['other_operand_argument_register']
    if addendum['status']!='ENGINEER_SOURCE_REVIEW_PASS_WITH_EXPLICIT_ADDENDUM':raise ValueError('source review addendum required')
    key=[row['case'],row['first'],row['quantum'],row['exmem_fixture']]
    data=next(x for x in guard['saved_data_preconditions'] if x['key']==key)
    memory=next(x for x in footprint['case_preconditions'] if x['key']==key)
    if not data['data_relation_equal'] or not memory['six_shared_bytes_distinct_from24_stack_bytes']:raise ValueError('retained relations required')
    # Saved register identities are supplied explicitly by the retained stack fact.
    saved=footprint['_saved']
    words=[value_rule(x,definitions,identifier) for x in package['stack_words']]
    if len(saved)!=6 or saved[-1]!=14 or words[-1]!=[1,0,int(spec['events'][-1]['tag'])]:raise ValueError('matching six-word stack source required')
    names=('outer_entry','helper0_entry','helper0_return','helper1_entry','helper1_return','outer_return');indices=(0,2,3,4,5,6);frames=(1,2,2,3,3,3)
    points=[]
    for i,name in enumerate(names):
        p=spec['checkpoints'][name];retired=spec['events'][indices[i]]['offset']+1
        points.append({'retired':retired,'data':sum(x['data'] for x in path[:retired]),'depth':int(p['depth']),
            'frames':frames[i],'entry_flags':int(i==0),'cpsr':0 if i==0 else 0x600000df,
            'r':[value_rule(term,definitions,identifier) for term in p['registers']]})
    if row['after']['cpu'][0]['known_registers']!=list(range(16)):raise ValueError('all entry registers must be known')
    return {'key':key,'path':path,'points':points,'saved':saved,'saved_words':words,
            'guard_address':data['field_address'],'identifier_reg':identifier,'callback_reg':callback,
            'stores':memory['shared_stores'],'entry':row['after'],'limits':row['absolute_limits'],
            'scheduler':row['scheduler_after'],'literal_address':footprint['_literal']['literal_address'],
            'literal_word':footprint['_literal']['literal_value']}


def vector(items):return '{'+','.join(str(x)+'u' for x in items)+'}'
def u64(items):return '{'+','.join(str(x)+'ull' for x in items)+'}'
def rule_c(value):return vector(value)


def profiles_c(profiles,package,addendum,bindings):
    if len(profiles)!=48:raise ValueError('exact 48 profiles required')
    for p in profiles:
        key=p['key']
        if len(key)!=4 or any(type(x) is not int for x in key[:3]) or type(key[3]) is not str or len(key[3])!=1:
            raise ValueError('typed explicit schedule key required')
    keys={(p['key'][0],p['key'][1],p['key'][2],p['key'][3]) for p in profiles}
    if keys!={(c,f,q,x) for c in (0,1) for f in (0,1) for q in (1,2,4) for x in 'ABCD'}:raise ValueError('exact unique profile keys required')
    kinds={'CALL':'IVN_CALL','TAIL':'IVN_TAIL','RETURNED':'IVN_RETURNED'};parts=['#include "ivalice_native_record_clear.h"',
        'extern const IvnTarget ivnc_old_targets[],ivnc_new_targets[];','const IvnClearSpec ivn_clear_specs[]={']
    stop=int(package['specification']['events'][-1]['tag']);word=addendum['required_entry_constraint_additions'][0]['sites'][str(stop)]
    for p in profiles:
        e=p['entry'];cpu=e['cpu'][0];limits=p['limits'];key=p['key'];r=cpu['registers'];scheduler=p['scheduler']
        # Delay limits are immutable origin limits, not renewed at149.
        delay_limits=p['_delay_limits']
        entry='{.r='+vector(r)+',.cpsr=%du,.flags_known=%du,.next=%du,.remaining=%du,.now=%dull,.turns=%dull,.steps=%s,.memory=%s,.history=%dull,.deadline=%dull,.time_limit=%dull,.turn_limit=%dull,.step_limit=%s,.memory_limit=%s,.delay_limit=%s}'%(cpu['flags'],cpu['flags_known'],scheduler['next_cpu'],scheduler['remaining'],e['now'],e['turns'],u64(e['cpu_steps']),u64(e['memory_ops']),e['whole_history_events'],e['pending']['deadline'],limits['time'],limits['turns'],u64(limits['cpu_steps']),u64(limits['memory_ops']),u64(delay_limits))
        path='{'+','.join(vector([x['pc'],x['word'],x['data'],x['events']]) for x in p['path'])+'}'
        events='{'+','.join('{%s,0,%du,%du,%du,%dull}'%(kinds[x['kind']],x['pc'],x['a'],x['b'],package['specification']['events'][i]['offset']) for i,x in enumerate(package['ordered_events']))+'}'
        points='{'+','.join('{%du,%du,%du,%du,%du,%du,{%s}}'%(a['retired'],a['data'],a['depth'],a['frames'],a['entry_flags'],a['cpsr'],','.join(rule_c(x) for x in a['r'])) for a in p['points'])+'}'
        stores='{'+','.join(vector([x['address'],x['width']]) for x in p['stores'])+'}'
        parts.append('{.version=1,.case_index=%du,.first=%du,.quantum=%du,.fixture=%du,.count=39,.stop_pc=%du,.stop_word=%du,.literal_address=%du,.literal_word=%du,.guard_address=%du,.identifier_reg=%du,.callback_reg=%du,.saved=%s,.saved_words={%s},.stores=%s,.entry=%s,.path=%s,.events=%s,.points=%s,.max_steps=64,.max_data=32,.max_ticks=64,.max_turns=64,.max_events=8,.old_targets=ivnc_old_targets,.new_targets=ivnc_new_targets,.old_target_count=%du,.new_target_count=%du,.site_count={%du,%du},.edge_count={%du,%du},.bank_sha256={"%s","%s"},.site_sha256={"%s","%s"}},'%(key[0],key[1],key[2],'ABCD'.index(key[3]),stop,word,p['literal_address'],p['literal_word'],p['guard_address'],p['identifier_reg'],p['callback_reg'],vector(p['saved']),','.join(rule_c(x) for x in p['saved_words']),stores,entry,path,events,points,bindings['old_target_count'],bindings['new_target_count'],*bindings['site_counts'],*bindings['edge_counts'],*bindings['bank_hashes'],bindings['site_hash'],bindings['site_hash']))
    return '\n'.join(parts+['};','const unsigned ivn_clear_spec_count=48;'])+'\n'


def parse_old_sites(text):
    result={}
    arrays=re.findall(r'static const IvnArmSite delay_cpu([01])_sites\[\]=\{(.*?)\};',text,re.S)
    if len(arrays)!=2:raise ValueError('retained canonical site arrays required')
    for cpu,body in arrays:
        rows=re.findall(r'\{(\d+)u?,(\d+)u?,(\d+)u?,(\d+)u?,(\d+)u?,IVNA_(\w+),(\d+)u?,(\w+),(\d+)u?\}',body)
        if not rows or len(rows)!=body.count('}'):raise ValueError('complete retained site format required')
        result[int(cpu)]={}
        for pc,word,reads,writes,flags,kind,registers,fn,thumb in rows:
            pc=int(pc)
            if pc in result[int(cpu)]:raise ValueError('duplicate retained site')
            result[int(cpu)][pc]={'word':int(word),'reads':int(reads),'writes':int(writes),'flags':int(flags),'kind':kind,'registers':int(registers),'thumb':int(thumb),'function':fn}
    return result
