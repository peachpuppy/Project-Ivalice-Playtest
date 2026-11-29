"""Decision A only: retained-word generation/build and read-only verification.

There is no RUN stage. No private executable is ever launched, including for
metadata checks. Original instructions cannot dispatch from a stage here.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
from reference_source_guard import capture
from record_clear_profile import strict_json,exact_ids,alias,fact_metadata,complete_path,profile,profiles_c,parse_old_sites,same
# Existing project-owned FORMAT validators only; never call its evaluator,
# expectations/generation/build/run stages or weaken its historical policy.
from prepare_native_exmem import bank_config,generated_bank,emit_observations,source_snapshot as inherited_snapshot

REPO=Path(__file__).resolve().parents[1]
ROOTS=('tools/prepare_native_record_clear.py','tools/continuation_symbolic_contract.py',
       'tools/continuation_path_inventory.py','tools/post_exmem_static.py',
       'tests/test_record_clear_preparation.py','tests/test_continuation_path_inventory.py',
       'tests/test_continuation_symbolic_contract.py','tests/test_post_exmem_static.py')
BASE_SHA='668d59ff6629329695b75a742de4b94075844f13e9bb1b5e1ea854525b954b9f'
REVIEW_SHA='d756045e4f40eb6038e62ee82a800c690b12b8f3b027771926f9de3f11bb6f52'
SCOPE={'schedules':48,'old_checkpoint':149,'additional_steps':39,'additional_data':16,
       'additional_events':7,'local':[64,32,8],'origin':4096,'journal':512,'batch':256,
       'process_seconds':40,'peer_retirements':0,'new_io':0,'idle':0,'caller_instruction_after_return':False}
MANIFEST_FIELDS=frozenset(('schema','profile','scope','run_gate','original_execution','live_gate',
    'bootstrap','checkpoint','legacy_cases','banks','bank_specs','bank_files','source_snapshot',
    'source_hashes','required_files','inputs','preparation_sha256','direct_keyset_complete',
    'retained_transitive_keyset','historical_policy','base_sha256','source_review_sha256'))


def sha(raw):return hashlib.sha256(raw).hexdigest()
def snapshot():
    old=inherited_snapshot();python=capture(REPO,ROOTS+tuple(old['python']['roots']))
    return {'python':python,'support':old['support']}
SNAPSHOT=None # Assigned by main before any private reads; tests can import safely.


def inside(path,root):
    try:path.relative_to(root);return True
    except ValueError:return False


def private_path(root,path,repo=REPO):
    root=Path(root).resolve();path=Path(path).resolve()
    if not inside(path,root) or inside(path,Path(repo).resolve()) or path==root:
        raise ValueError('private path must stay in approved root and outside public repository')
    return path


class Reads:
    def __init__(self,root,source):self.root=Path(root).resolve();self.source=Path(source).resolve();self.inputs={}
    def read(self,path,expected=None,kind='private'):
        p=Path(path).resolve()
        if kind=='private':private_path(self.root,p)
        elif kind=='source':
            if not inside(p,self.source):raise ValueError('upstream input escapes existing source scope')
        elif kind=='public':
            if not inside(p,REPO):raise ValueError('public archive escapes repository')
        elif kind!='installed':raise ValueError('known input role required')
        if p.suffix.lower() in ('.nds','.rom','.sav'):raise ValueError('no new ROM/save acquisition')
        raw=p.read_bytes();digest=sha(raw)
        if expected is not None and digest!=expected:raise ValueError('retained input identity differs')
        name=str(p)
        if name in self.inputs and self.inputs[name]!=digest:raise ValueError('input changed during preparation')
        self.inputs[name]=digest;return raw
    def load(self,path,expected=None):return strict_json(self.read(path,expected))
    def stable(self):
        for name,digest in self.inputs.items():
            if sha(Path(name).read_bytes())!=digest:raise ValueError('captured input changed')


def stable():
    if snapshot()!=SNAPSHOT:raise ValueError('current complete source/import/support closure changed')


def write_json(path,data):
    if Path(path).exists():raise ValueError('preserve existing stage record; fresh output required')
    Path(path).write_text(json.dumps(data,indent=2)+'\n',encoding='utf-8')


def authority_ids(root,package,review,manifest,generator):
    result={}
    def merge(table):
        for name,digest in table.items():
            name=str(Path(name).resolve())
            if name in result and result[name]!=digest:raise ValueError('conflicting authority identities')
            result[name]=digest
    merge({str(root/'guarded-record-symbolic-20261103-03/symbolic-spec-private.json'):BASE_SHA,
           str(root/'guarded-record-source-review-20261103-01/source-review-addendum-private.json'):REVIEW_SHA})
    merge(package['specification']['inputs']);merge(manifest['inputs'])
    original=root/'native-exmem-20261103-04'
    merge({str(original/name):h for name,h in manifest['files'].items()})
    merge({str(Path(manifest['banks'])/name):h for name,h in manifest['bank_files'].items()})
    merge(manifest['upstream_headers']);merge({generator['path']:generator['sha256']})
    archive=REPO/'build/record-clear-decision-a-preservation-01/public-files'
    merge({str(archive/name):h for name,h in package['specification']['sources'].items()})
    return result


def derive_profiles(reads,root,package,review,expectations):
    static=root/'post-exmem-call-static-20261103-02'
    cfg=reads.load(static/'root-cfg-private.json');guard=reads.load(static/'guard-data-preconditions-private.json')
    helpers=reads.load(static/'existing-helper-admission-private.json')['helpers'];footprint=reads.load(static/'proposed-memory-footprint-private.json');literal=reads.load(static/'literal-transfer-private.json')
    path=complete_path(package,review,cfg,helpers,guard);indexed={r['pc']:r for r in cfg['all_decoded_rows']}
    approved={r['pc'] for r in package['source_rows']}
    saves=[r for r in indexed.values() if r['pc'] in approved and r['op'].lower()=='stm']
    if len(saves)!=1:raise ValueError('one retained stack-save source required')
    footprint['_saved']=sorted(i for i in range(16) if saves[0]['regs']&(1<<i));footprint['_literal']=literal
    selectors=reads.load(static/'selector-dependencies-v2-private.json');selector_cmps={b['source_edges']['comparison'] for b in selectors['blocks']}
    nulls=[r for r in indexed.values() if r['pc'] in approved and r['op'].lower()=='cmp' and r['immediate'] and r['imm']==0 and r['pc'] not in selector_cmps]
    if len(nulls)!=1:raise ValueError('one retained null-input association required')
    term=alias(package['specification']['checkpoints']['helper0_return']['registers'][nulls[0]['rn']],package['definitions'])
    match=re.fullmatch(r'H.cpu0.r\[([0-9]+)\]',term)
    if not match:raise ValueError('retained null-input source association required')
    callback=int(match[1]);profiles=[]
    for row in expectations['native_exmem_rows']:
        p=profile(package,review,path,row,guard,footprint,callback)
        p['_delay_limits']=[1,row['absolute_limits']['arm7_delay_used']]
        profiles.append(p)
    if len(profiles)!=48:raise ValueError('exact retained matrix required')
    return profiles,cfg,path


def derive_catalog(reads,original,manifest,banks,package,review,cfg,path):
    static=original.parent/'post-exmem-call-static-20261103-02'
    indexed={r['pc']:r for r in cfg['all_decoded_rows']};spec=package['specification']
    # Construct exact catalog from previously admitted descriptors plus the
    # reviewed retained root facts. This is not a new original decoder pass.
    old_text=reads.read(original/'native_delay_cases.c',manifest['files']['native_delay_cases.c']).decode('utf-8')
    old_sites=parse_old_sites(old_text);catalog={c:dict(v) for c,v in old_sites.items()}
    caller=package['ordered_events'][0]['pc'];stop=int(spec['events'][-1]['tag'])
    seals={int(pc):word for pc,word in review['required_entry_constraint_additions'][0]['sites'].items()}
    additions={caller:{'op':'bl','cond':14}}
    additions.update({r['pc']:indexed[r['pc']] for r in package['source_rows']})
    old_words={int(c):{pc:tuple(word) for pc,word in rows} for c,rows in banks['words'].items()}
    words={c:dict(v) for c,v in old_words.items()}
    for pc,fact in additions.items():
        word=seals[pc];meta=fact_metadata(fact);catalog[0][pc]={'word':word,**meta,'function':None}
        if pc in words[0] and words[0][pc]!=(word,0):raise ValueError('new root conflicts with admitted word')
        words[0][pc]=(word,0)
    if len(words[0])-len(old_words[0])!=28 or words[1]!=old_words[1] or stop in words[0]:raise ValueError('exact retained-word generation partition differs')
    extras={int(c):{int(pc):tuple(word) for pc,word in rows.items()} for c,rows in banks['extra'].items()}
    extras[0].pop(caller,None);extras[0][stop]=(seals[stop],0)
    catalog[0][stop]={'word':seals[stop],'reads':0,'writes':0,'flags':0,'kind':'DATA','registers':0,'thumb':0,'function':'NULL'}
    unselected=set(reads.load(static/'continuation-proposal-v2-private.json')['final_graph']['visited'])-{r['pc'] for r in package['source_rows']}
    if unselected&set(words[0]):raise ValueError('unselected root generation forbidden')
    groups={};covered={0:set(),1:set()}
    for b in manifest['bank_specs']:
        name=b['name'];c=b['cpu'];image=reads.read(Path(manifest['banks'])/(name+'.bin'),manifest['bank_files'][name+'.bin'])
        base,cpu,entries=bank_config(reads.read(Path(manifest['banks'])/(name+'.toml'),manifest['bank_files'][name+'.toml']))
        if cpu!=c or set(entries)-set(old_words[c]) or covered[c]&set(entries):raise ValueError('retained bank ownership differs')
        covered[c]|=set(entries);groups[name]={'cpu':c,'base':base,'size':len(image),'words':{pc:old_words[c][pc] for pc in entries}}
    if any(covered[c]!=set(old_words[c]) for c in (0,1)):raise ValueError('complete old bank keyset required')
    for pc in additions:
        candidates=[g for g in groups.values() if g['cpu']==0 and 0<=pc-g['base']<=g['size']-4]
        if len(candidates)!=1:raise ValueError('one retained bank owner required for new word')
        candidates[0]['words'][pc]=words[0][pc]
    edges={int(c):set(map(tuple,rows)) for c,rows in banks['edges'].items()}
    edges[0]|={(path[i]['pc'],path[i+1]['pc']) for i in range(len(path)-1)}|{(path[-1]['pc'],stop)}
    # Source bind the only selected direct-call-to-entry edge and return sites;
    # no unselected branch/callback edge is added.
    old_targets=[]
    for c in (0,1):
        for pc in old_sites[c]:old_targets.append([c,pc,old_sites[c][pc]['thumb'],31])
    new_targets=list(old_targets)
    for c in (0,1):
        for pc in sorted(catalog[c]):
            target=[c,pc,catalog[c][pc]['thumb'],31]
            if target not in new_targets:new_targets.append(target)
    identities={c:sha(json.dumps(sorted(v.items()),separators=(',',':')).encode()) for c,v in words.items()}
    bindings={'old_target_count':len(old_targets),'new_target_count':len(new_targets),'site_counts':[len(catalog[c]) for c in (0,1)],'edge_counts':[len(edges[c]) for c in (0,1)],'bank_hashes':[identities[c] for c in (0,1)],'site_hash':banks['site_sha256']}
    return {'words':{c:sorted(v.items()) for c,v in words.items()},'extra':extras,'catalog':catalog,'edges':{c:sorted(v) for c,v in edges.items()},'groups':groups,'old_targets':old_targets,'new_targets':new_targets,'bindings':bindings}


def manifest_authority(private_root,directory,predecessor,catalog,input_ids):
    """Only call with the hash-pinned predecessor and freshly derived catalog.

    No candidate manifest/preparation groups supply their own build authority.
    All predecessor C files consumed by CMake must already be in the pinned
    retained-input closure; this does not acquire any additional private input.
    """
    directory=private_path(private_root,directory)
    bootstrap=private_path(private_root,predecessor['bootstrap'])
    legacy=private_path(private_root,predecessor['legacy_cases'])
    compiled={}
    for path in (bootstrap/'native_arm9_init.c',bootstrap/'native_arm9_init_dispatch.c',legacy):
        name=str(private_path(private_root,path))
        if name not in input_ids:raise ValueError('compiled predecessor input outside pinned authority')
        compiled[name]=input_ids[name]
    return {'banks':str(directory/'banks'),'bootstrap':str(bootstrap),'legacy_cases':str(legacy),
        'bank_specs':[{'name':name,'cpu':g['cpu']} for name,g in sorted(catalog['groups'].items())],
        'compiled_inputs':compiled}


def metadata_verify(directory,record,current,authority):
    """Pure file/hash stage. No subprocess, callbacks or executable invocation."""
    if type(record) is not dict or set(record)!=MANIFEST_FIELDS:raise ValueError('exact manifest fields required')
    if type(record.get('schema')) is not int or record['schema']!=1 or not same(record.get('scope'),SCOPE) or record.get('profile')!='native-record-clear-prepared-v1' or record.get('run_gate')!='disabled' or record.get('original_execution') is not False:
        raise ValueError('exact preparation-only scope required')
    if record['live_gate']!='UNSATISFIED' or record['direct_keyset_complete'] is not True or record['base_sha256']!=BASE_SHA or record['source_review_sha256']!=REVIEW_SHA:
        raise ValueError('reviewed preparation bindings and unsatisfied live gate required')
    directory=Path(directory).resolve()
    bank_directory=(directory/'banks').resolve()
    if not inside(bank_directory,directory):raise ValueError('bank directory escapes package')
    for key in ('banks','bootstrap','legacy_cases'):
        candidate=record[key]
        if type(candidate) is not str or not Path(candidate).is_absolute() or Path(candidate).resolve()!=Path(authority[key]).resolve():
            raise ValueError('compiled manifest path differs from independent authority')
    if Path(authority['banks']).resolve()!=bank_directory:
        raise ValueError('verified banks differ from independent package authority')
    if not same(record['bank_specs'],authority['bank_specs']):
        raise ValueError('compiled bank specs differ from independently derived groups')
    for name,digest in authority['compiled_inputs'].items():
        if sha(Path(name).read_bytes())!=digest:raise ValueError('compiled predecessor bytes differ from pinned authority')
    if not same(record['source_snapshot'],current):raise ValueError('complete source snapshot required')
    flat={**current['python']['sources'],**current['support']}
    exact_ids(record['source_hashes'],flat)
    required=record['required_files'];observed={}
    mandatory={'native_delay_cases.c','native_protocol_cases.c','native_post_sync_cases.c','native_exmem_cases.c','bootstrap_namespace.h','native_record_clear_cases.c'}
    if not mandatory<=set(required):raise ValueError('all mandatory compiled inputs required')
    if record['source_snapshot']!={'python':record['source_snapshot']['python'],'support':record['source_snapshot']['support']}:
        raise ValueError('known source snapshot fields required')
    exact_ids({**record['source_snapshot']['python']['sources'],**record['source_snapshot']['support']},flat)
    for b in record['bank_specs']:
        name=b['name']
        if type(name) is not str or not re.fullmatch('[a-z0-9_]+',name) or type(b['cpu']) is not int or b['cpu'] not in (0,1):raise ValueError('explicit bank identity required')
        for suffix in ('.c','_dispatch.c','_identity.c','.bin','.toml'):
            if 'banks/'+name+suffix not in required:raise ValueError('mandatory generated bank input absent')
    actual_bank={}
    for p in bank_directory.iterdir():
        if not p.is_file():continue
        if not inside(p.resolve(),bank_directory):raise ValueError('bank input escapes verified directory')
        actual_bank[p.name]=sha(p.read_bytes())
    exact_ids(record['bank_files'],actual_bank)
    if {n[6:]:h for n,h in required.items() if n.startswith('banks/')}!=record['bank_files']:raise ValueError('bank/required keysets differ')
    for name in required:
        if type(name) is not str or Path(name).is_absolute() or '..' in Path(name).parts:
            raise ValueError('contained required output names only')
        path=(directory/name).resolve()
        if not inside(path,directory):raise ValueError('required output escapes package')
        if not path.is_file():raise ValueError('required prepared output missing')
        observed[name]=sha(path.read_bytes())
    exact_ids(required,observed)
    return {'metadata_verified':True,'original_execution':False,'live_gate':'UNSATISFIED'}


def prepare(args):
    stable();reads=Reads(args.private_root,args.source);root=reads.root/'FunctionProbes';out=private_path(reads.root,args.out)
    if out.exists():raise ValueError('fresh preparation output required')
    base_path=root/'guarded-record-symbolic-20261103-03/symbolic-spec-private.json';review_path=root/'guarded-record-source-review-20261103-01/source-review-addendum-private.json'
    package=reads.load(base_path,BASE_SHA);review=reads.load(review_path,REVIEW_SHA)
    if review['base_spec_sha256']!=BASE_SHA or review['status']!='ENGINEER_SOURCE_REVIEW_PASS_WITH_EXPLICIT_ADDENDUM':raise ValueError('reviewed base/addendum pair required')
    spec=package['specification'];exact_ids(spec['sources'],review['review_source_hashes']);exact_ids(spec['inputs'],review['review_input_hashes'])
    for name,digest in spec['inputs'].items():reads.read(name,digest)
    # Historical identities are checked against preserved pre-Decision-A bytes,
    # never silently rebound to newly changed CMake/runtime support.
    archive=REPO/'build/record-clear-decision-a-preservation-01/public-files'
    for name,digest in spec['sources'].items():reads.read(archive/name,digest,'public')
    original=root/'native-exmem-20261103-04';manifest=reads.load(original/'native-exmem-experiment-private.json',spec['inputs'][str(original/'native-exmem-experiment-private.json')])
    expectations=reads.load(original/'expectations-private.json',manifest['files']['expectations-private.json'])
    banks=reads.load(original/'banks-plan-private.json',manifest['files']['banks-plan-private.json'])
    generator=banks['generator'];pinned_source=Path(generator['path']).resolve().parents[2]
    if reads.source!=pinned_source:raise ValueError('existing pinned upstream source required')
    for name,digest in manifest['inputs'].items():
        p=Path(name).resolve();kind='source' if inside(p,reads.source) else 'private'
        reads.read(p,digest,kind)
    for name,digest in manifest['files'].items():reads.read(original/name,digest)
    for name,digest in manifest['bank_files'].items():reads.read(Path(manifest['banks'])/name,digest)
    for name,digest in manifest['upstream_headers'].items():reads.read(name,digest,'source')
    reads.read(generator['path'],generator['sha256'],'source')
    static=root/'post-exmem-call-static-20261103-02'
    profiles,cfg,path=derive_profiles(reads,root,package,review,expectations);indexed={r['pc']:r for r in cfg['all_decoded_rows']}
    plan=derive_catalog(reads,original,manifest,banks,package,review,cfg,path)
    prepared={'schema':1,'profile':'native-record-clear-prepared-v1','scope':SCOPE,'run_gate':'disabled','original_execution':False,
        'base_sha256':BASE_SHA,'source_review_sha256':REVIEW_SHA,'source_snapshot':SNAPSHOT,
        'historical_base_sources':spec['sources'],'historical_manifest_sources':manifest['source_snapshot'],
        'historical_archive_policy':{'current_sources_are_old_execution_identity':False,'old_seals_rebound':False,'archive':str(archive),'historical_sources_freshly_reacquired':False},
        'retained_transitive_input_keyset':manifest['inputs'],'base_direct_input_keyset':spec['inputs'],
        'source_equations':package,'source_review':review,'old_manifest':manifest,'old_experiment':str(original),
        'profiles':profiles,**plan,'generator':generator,
        'site':expectations['site'],'duration':expectations['duration'],'limit':expectations['limit'],
        'live_gate':'UNSATISFIED','required_files':{},'inputs':dict(reads.inputs)}
    # Freeze before publishing; no new original output state is calculated.
    exact_ids(authority_ids(root,package,review,manifest,generator),reads.inputs)
    reads.stable();stable();out.mkdir()
    for name in ('native_protocol_cases.c','native_post_sync_cases.c','native_exmem_cases.c','bootstrap_namespace.h'):
        (out/name).write_bytes(reads.read(original/name,manifest['files'][name]))
    (out/'native_record_clear_cases.c').write_text(profiles_c(profiles,package,review,plan['bindings']),encoding='utf-8')
    prepared['inputs']=dict(reads.inputs);prepared['required_files']={p.name:sha(p.read_bytes()) for p in out.iterdir() if p.is_file()}
    write_json(out/'preparation-private.json',prepared)
    print(json.dumps({'prepared':True,'schedules':48,'closed_form_profiles':48,'new_original_words':28,'direct_and_transitive_inputs':len(prepared['inputs']),'original_execution':False,'live_gate':'UNSATISFIED'}))


def loaded(args):
    stable();reads=Reads(args.private_root,args.source);out=private_path(reads.root,args.out);data=reads.load(out/'preparation-private.json')
    if not same(data['source_snapshot'],SNAPSHOT) or not same(data['scope'],SCOPE) or data['run_gate']!='disabled' or data['original_execution'] is not False:raise ValueError('frozen preparation source/scope differs')
    root=reads.root/'FunctionProbes';base=reads.load(root/'guarded-record-symbolic-20261103-03/symbolic-spec-private.json',BASE_SHA);review=reads.load(root/'guarded-record-source-review-20261103-01/source-review-addendum-private.json',REVIEW_SHA)
    manifest=reads.load(root/'native-exmem-20261103-04/native-exmem-experiment-private.json',base['specification']['inputs'][str(root/'native-exmem-20261103-04/native-exmem-experiment-private.json')])
    old_banks=reads.load(root/'native-exmem-20261103-04/banks-plan-private.json',manifest['files']['banks-plan-private.json'])
    if not same(base,data['source_equations']) or not same(review,data['source_review']) or not same(manifest,data['old_manifest']):raise ValueError('frozen authority records differ')
    if not same(data['generator'],old_banks['generator']) or reads.source!=Path(old_banks['generator']['path']).resolve().parents[2]:raise ValueError('pinned generator authority differs')
    exact_ids(authority_ids(root,base,review,manifest,old_banks['generator']),data['inputs'])
    for name,digest in data['inputs'].items():
        p=Path(name);kind='public' if inside(p,REPO) else 'source' if inside(p,reads.source) else 'private';reads.read(p,digest,kind)
    for name,digest in data['required_files'].items():reads.read(out/name,digest)
    expected=reads.load(root/'native-exmem-20261103-04/expectations-private.json',manifest['files']['expectations-private.json'])
    profiles,cfg,path=derive_profiles(reads,root,base,review,expected)
    if not same(profiles,data['profiles']):raise ValueError('closed-form profile differs from pinned source equations')
    canonical=strict_json(json.dumps(derive_catalog(reads,root/'native-exmem-20261103-04',manifest,old_banks,base,review,cfg,path)))
    for key,value in canonical.items():
        if not same(value,data[key]):raise ValueError('derived catalog/group/edge/binding differs from pinned facts')
    authority=manifest_authority(reads.root,out,manifest,canonical,
        authority_ids(root,base,review,manifest,old_banks['generator']))
    return reads,out,data,authority


def verified_manifest(reads,out,data,authority):
    record=reads.load(out/'native-record-clear-experiment-private.json')
    result=metadata_verify(out,record,SNAPSHOT,authority)
    exact_ids(data['inputs'],record['inputs'])
    if record['preparation_sha256']!=sha((out/'preparation-private.json').read_bytes()):
        raise ValueError('complete preparation binding required')
    # Track the same verified output bytes for the pre-tool stability check.
    for name,digest in record['required_files'].items():reads.read(out/name,digest)
    reads.stable();stable()
    return record,result


def tool(args,stage,command,log,timeout):
    """Only the pinned GENERATOR or installed CMake are launchable, never a bank exe."""
    if stage=='generator':
        if Path(command[0]).resolve()!=Path(args['path']).resolve() or sha(Path(command[0]).read_bytes())!=args['sha256']:raise ValueError('pinned generator required')
    elif stage=='cmake':
        if Path(command[0]).name.lower() not in ('cmake','cmake.exe') or not ('--preset' in command or '--build' in command):raise ValueError('CMake configure/build only')
    else:raise ValueError('no execution stage exists')
    env=dict(os.environ);env['MSBUILDDISABLENODEREUSE']='1'
    with Path(log).open('wb') as stream:
        p=subprocess.Popen(command,cwd=REPO,stdout=stream,stderr=subprocess.STDOUT,env=env)
        try:code=p.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            if os.name=='nt':subprocess.run(['taskkill','/PID',str(p.pid),'/T','/F'],stdout=stream,stderr=subprocess.STDOUT,timeout=15)
            else:p.kill()
            raise ValueError('bounded preparation tool timed out; private log retained')
    if code:raise ValueError('preparation tool failed; private log retained')


def generate(args):
    reads,out,data,authority=loaded(args);directory=out/'banks'
    if directory.exists():raise ValueError('bank generation already attempted; preserve output')
    directory.mkdir();bank_specs=[];owners={}
    for name,g in sorted(data['groups'].items()):
        words={int(pc):tuple(v) for pc,v in g['words'].items()}
        # Preserve already retained image bytes for existing literal semantics;
        # authoritative entries/size4 and coverage checks restrict generated code.
        old_image=Path(data['old_manifest']['banks'])/(name+'.bin')
        image=bytearray(reads.read(old_image,data['old_manifest']['bank_files'][name+'.bin']))
        for pc,(word,thumb) in words.items():struct.pack_into('<H' if thumb else '<I',image,pc-g['base'],word);owners[(g['cpu'],pc)]=name
        if not g['cpu']:
            first=data['profiles'][0];address=first['literal_address']
            if 0<=address-g['base']<=len(image)-4:struct.pack_into('<I',image,address-g['base'],first['literal_word'])
        (directory/(name+'.bin')).write_bytes(image)
        config='[program]\nname="bounded retained record-clear preparation"\nid="%s"\ncpu="arm%d"\nload_address=%d\nsize=%d\nentry_pc=%d\nauthoritative_entry_points=true\n[identity]\nsha1="%s"\n'%(name,9 if g['cpu']==0 else 7,g['base'],len(image),min(words),hashlib.sha1(image).hexdigest())
        for pc,(word,thumb) in sorted(words.items()):config+='[[entry_point]]\naddr=%d\nmode="%s"\nname="instruction_%08x"\nsize=%d\n'%(pc,'thumb' if thumb else 'arm',pc,2 if thumb else 4)
        (directory/(name+'.toml')).write_text(config,encoding='utf-8')
        reads.stable();stable()
        generator=data['generator'];tool(generator,'generator',[generator['path'],'--config',str(directory/(name+'.toml')),'--bin',str(directory/(name+'.bin')),'--out',str(directory),'--bank',name,'--validate-live-bytes','--inline-leaf-max-insns','0'],directory/(name+'-translation-private.log'),60)
        generated_bank((directory/(name+'.c')).read_text(),(directory/(name+'_dispatch.c')).read_text(),words)
        (directory/(name+'_identity.c')).write_text('#include "runtime_arm.h"\n_Static_assert(NDS_STATIC_CPU==%d,"compiled CPU identity");\nunsigned %s_static_cpu(void){return NDS_STATIC_CPU;}\n'%(g['cpu'],name),encoding='utf-8')
        bank_specs.append({'name':name,'cpu':g['cpu']})
    old=data['old_manifest'];old_text=reads.read(Path(data['old_experiment'])/'native_delay_cases.c',old['files']['native_delay_cases.c']).decode('utf-8');marker='static const IvnEvent delay_events_0[]='
    if old_text.count(marker)!=1:raise ValueError('retained case boundary differs')
    source=['#include "ivalice_native_delay_case.h"'];old_targets=data['old_targets'];new_targets=data['new_targets'];bindings=data['bindings']
    source+=['const IvnTarget ivnc_old_targets[]={'+','.join('{'+','.join(str(x)+'u' for x in t)+'}' for t in old_targets)+'};',
             'const IvnTarget ivnc_new_targets[]={'+','.join('{'+','.join(str(x)+'u' for x in t)+'}' for t in new_targets)+'};']
    for c in (0,1):
        records=[];catalog={int(pc):v for pc,v in data['catalog'][str(c)].items()};words=dict((pc,tuple(v)) for pc,v in data['words'][str(c)])
        for pc,m in sorted(catalog.items()):
            fn='NULL'
            if pc in words:
                fn=owners[(c,pc)]+'_instruction_'+format(pc,'08x');source.append('extern void '+fn+'(void);')
            records.append('{%du,%du,%du,%du,%du,IVNA_%s,%du,%s,%du}'%(pc,m['word'],m['reads'],m['writes'],m['flags'],m['kind'],m['registers'],fn,m['thumb']))
        source.append('static const IvnArmSite delay_cpu%d_sites[]={%s};'%(c,','.join(records)))
        source.append('static const IvnArmEdge delay_cpu%d_edges[]={%s};'%(c,','.join('{%du,%du}'%tuple(e) for e in data['edges'][str(c)])))
        names=[s['name'] for s in bank_specs if s['cpu']==c]
        for name in names:source.append('unsigned '+name+'_static_cpu(void);')
        source.append('static unsigned delay_cpu%d_identity(void){return (%s)?2u:%du;}'%(c,' || '.join(n+'_static_cpu()!=%du'%c for n in names),c))
        source.append('static const char* delay_cpu%d_sha(void){return "%s";}'%(c,bindings['bank_hashes'][c]))
    # Preserve the independently admitted port identity; CPU1 words are unchanged.
    source+=['const char ivn_delay_bank_sha256[]="%s";'%bindings['bank_hashes'][1],
        'const char ivn_delay_site_sha256[]="%s";'%bindings['site_hash'],
        'static const char* delay_site_sha(void){return ivn_delay_site_sha256;}',
        'const IvnPortDelaySite ivn_delay_site={1,1,%du,1,31,0xdf03,%du};'%(data['site'],data['duration']),
        'const uint64_t ivn_delay_limit=%dull;'%data['limit']]
    assign='void ivn_delay_banks(IvnArmBridge* b){'
    for c in (0,1):assign+='b->bank[%d]=(IvnArmBank){%d,delay_cpu%d_identity,delay_cpu%d_sites,sizeof(delay_cpu%d_sites)/sizeof(delay_cpu%d_sites[0]),delay_cpu%d_edges,sizeof(delay_cpu%d_edges)/sizeof(delay_cpu%d_edges[0])};b->compiled_bank_sha256[%d]=delay_cpu%d_sha;b->compiled_site_sha256[%d]=delay_site_sha;'%(c,c,c,c,c,c,c,c,c,c,c,c)
    source.append(assign+'b->world->targets=ivnc_old_targets;b->world->target_count=%du;b->port_bank_sha256=ivn_delay_bank_sha256;b->port_site_sha256=ivn_delay_site_sha256;b->port_pc_convention=1;}'%len(old_targets))
    (out/'native_delay_cases.c').write_text('\n'.join(source)+'\n'+marker+old_text.split(marker,1)[1],encoding='utf-8')
    bank_files={p.name:sha(p.read_bytes()) for p in directory.iterdir() if p.is_file()}
    required=dict(data['required_files']);required['native_delay_cases.c']=sha((out/'native_delay_cases.c').read_bytes())
    required.update({'banks/'+n:h for n,h in bank_files.items()})
    manifest={'schema':1,'profile':'native-record-clear-prepared-v1','scope':SCOPE,'run_gate':'disabled','original_execution':False,'live_gate':'UNSATISFIED',
        'bootstrap':old['bootstrap'],'checkpoint':old['checkpoint'],'legacy_cases':old['legacy_cases'],'banks':str(directory),
        'bank_specs':bank_specs,'bank_files':bank_files,'source_snapshot':SNAPSHOT,
        'source_hashes':{**SNAPSHOT['python']['sources'],**SNAPSHOT['support']},'required_files':required,
        'inputs':data['inputs'],'preparation_sha256':sha((out/'preparation-private.json').read_bytes()),
        'direct_keyset_complete':True,'retained_transitive_keyset':data['retained_transitive_input_keyset'],
        'historical_policy':data['historical_archive_policy'],'base_sha256':BASE_SHA,'source_review_sha256':REVIEW_SHA}
    metadata_verify(out,manifest,SNAPSHOT,authority)
    reads.stable();stable();write_json(out/'native-record-clear-experiment-private.json',manifest)
    print(json.dumps({'generation':'PASS','banks':len(bank_specs),'new_original_words':28,'stop_generated':False,'original_execution':False,'live_gate':'UNSATISFIED'}))


def verify(args):
    reads,out,data,authority=loaded(args);record,result=verified_manifest(reads,out,data,authority)
    if (out/'build-record-private.json').exists():
        build=reads.load(out/'build-record-private.json');exe=Path(build['executable'])
        private_path(reads.root,exe)
        if sha(exe.read_bytes())!=build['executable_sha256'] or build['run_gate']!='disabled' or build['original_execution'] is not False:raise ValueError('prepared executable identity/gate differs')
        if sha((out/'native-record-clear-experiment-private.json').read_bytes())!=build['manifest_sha256']:raise ValueError('manifest/executable binding differs')
    reads.stable();stable();print(json.dumps(result))


def build(args):
    reads,out,data,authority=loaded(args);manifest,_=verified_manifest(reads,out,data,authority)
    if not args.cmake or Path(args.cmake).name.lower() not in ('cmake.exe','cmake') or inside(Path(args.cmake).resolve(),reads.root) or inside(Path(args.cmake).resolve(),REPO):raise ValueError('installed CMake outside private/public inputs required')
    if (out/'build-record-private.json').exists():raise ValueError('preserve existing build record')
    directory=out/'cmake-build';cmake=str(Path(args.cmake).resolve());preset='windows' if os.name=='nt' else 'linux'
    command=[cmake,'--preset',preset,'-B',str(directory),'-DIVALICE_BUILD_UPSTREAM_TOOLS=ON','-DIVALICE_BUILD_TRANSLATED_CPU_TESTS=ON','-DIVALICE_UPSTREAM_SOURCE_DIR='+str(reads.source),'-DIVALICE_PRIVATE_RECORD_CLEAR_DIR='+str(out),'-DIVALICE_RECORD_CLEAR_ENABLE_RUN=OFF']
    for name in ('SYNC','DELAY','PROTOCOL','POST_SYNC','EXMEM','LEAF','MEMORY','PAIR','INIT'):command.append('-DIVALICE_PRIVATE_'+name+'_DIR=')
    reads.stable();stable();tool({},'cmake',command,out/'configure-private.log',180)
    command=[cmake,'--build',str(directory),'--config','Release','--parallel','2','--target','native_record_clear_test']
    if os.name=='nt':command+=['--','/nr:false']
    reads.stable();stable();tool({},'cmake',command,out/'build-private.log',180)
    found=[p for p in (directory/'Release/native_record_clear_test.exe',directory/'native_record_clear_test') if p.is_file()]
    if len(found)!=1:raise ValueError('one prepared linked executable required')
    exe=found[0];raw=exe.read_bytes();cache=(directory/'CMakeCache.txt').read_text(encoding='utf-8')
    if 'IVALICE_RECORD_CLEAR_ENABLE_RUN:BOOL=OFF' not in cache:raise ValueError('Decision A compile gate must be OFF')
    if os.name=='nt':
        pe=struct.unpack_from('<I',raw,0x3c)[0]
        if raw[pe:pe+4]!=b'PE\0\0' or struct.unpack_from('<H',raw,pe+4)[0]!=0x8664:raise ValueError('Windows AMD64 linked image required')
        project=(directory/'native_record_clear_test.vcxproj').read_text(encoding='utf-8')
        if 'IVNC_APPROVED_RUN=0' not in project or 'IVNC_APPROVED_RUN=1' in project:raise ValueError('compiled gate definition differs')
    reads.stable();stable()
    record={'schema':1,'profile':manifest['profile'],'generation':'PASS','compilation':'PASS','link':'PASS','platform':'Windows x86-64' if os.name=='nt' else 'POSIX compile only','run_gate':'disabled','original_execution':False,'live_gate':'UNSATISFIED','executable':str(exe),'executable_sha256':sha(raw),'manifest_sha256':sha((out/'native-record-clear-experiment-private.json').read_bytes()),'source_snapshot':SNAPSHOT,'cache_sha256':sha((directory/'CMakeCache.txt').read_bytes()),'jobs':2,'configure_log_sha256':sha((out/'configure-private.log').read_bytes()),'build_log_sha256':sha((out/'build-private.log').read_bytes())}
    write_json(out/'build-record-private.json',record)
    print(json.dumps({k:record[k] for k in ('generation','compilation','link','platform','run_gate','original_execution','live_gate','executable_sha256')}))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','source','out'):parser.add_argument('--'+name,type=Path,required=True)
    parser.add_argument('--cmake',type=Path);parser.add_argument('--stage',choices=('prepare','generate','build','verify'),required=True)
    args=parser.parse_args();global SNAPSHOT;SNAPSHOT=snapshot()
    {'prepare':prepare,'generate':generate,'build':build,'verify':verify}[args.stage](args)


if __name__=='__main__':main()
