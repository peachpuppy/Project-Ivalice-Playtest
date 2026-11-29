"""Fresh owner-approved EXMEM case/bank preparation. NEVER executes game code."""
import argparse
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
from reference_source_guard import capture

REPO=Path(__file__).resolve().parents[1]
ROOTS=('tools/prepare_native_exmem.py','tools/run_native_exmem.py',
       'tests/prepare_authored_exmem_cases.py','tests/test_exmem_proposal.py','tests/test_arm9_post_sync_result_review.py',
       'tools/prepare_authored_record_clear.py')
APPROVED_READINESS='5c3d45c6efab35f18b0fbdc90702b6148500e1b05b5a226b97b88dda15fa9c8b'
READINESS_CHANGES={'CMakeLists.txt','tests/native_exmem_stage_test.c'}
SCOPE={'cases':48,'post_sync_instructions':149,'cpu_instructions':[128,21],'new_instructions':[8,0],
       'new_io':4,'new_requests_after141':0,'completions_after141':0,'origin_limit':4096,
       'journal_lifetime':512,'world_batch':256,'process_timeout_seconds':40,'following_call':False}

def source_snapshot():
    python=capture(REPO,ROOTS)
    support={'.gitattributes','CMakeLists.txt','CMakePresets.json','tests/test_native_exmem.py',
             'tests/check_exmem_handoff.py','tests/check_exmem_stage.py','tests/test_exmem_stage.py',
             'tests/test_exmem_source_bindings.py','tests/run_exmem_proposal_tests.py','tests/test_exmem_proposal.py',
             'tests/prepare_authored_exmem_cases.py','tests/test_arm9_post_sync_result_review.py',
             'tests/check_record_clear.py','tests/test_record_clear.py','tests/RECORD_CLEAR_CASES.md'}
    for folder,patterns in (('runtime',('*.c','*.h')),('tests',('*.c','*.h','*.cpp','*.inc'))):
        for pattern in patterns:support.update(p.relative_to(REPO).as_posix() for p in (REPO/folder).glob(pattern))
    support.update(p.relative_to(REPO).as_posix() for p in (REPO/'tests/fixtures/exmem-source-bindings-v1').rglob('*') if p.is_file())
    table={}
    for n in sorted(support):
        p=(REPO/n).resolve()
        try:p.relative_to(REPO)
        except ValueError:raise ValueError('native EXMEM public source escapes repository')
        table[n]=hashlib.sha256(p.read_bytes()).hexdigest()
    return {'python':python,'support':table}
SNAPSHOT=source_snapshot() # Before semantic imports or private reads.
from prepare_exmem_proposal import Reads as LegacyReads,decode,sha,PARAMETERS,LIMITS,derive,matrix,strict_path
from native_arm_admission import metadata
from prepare_native_sync import KINDS
from prepare_native_sync_cases import vector
from prepare_native_protocol import cpu
from arm9_pair_probe import TRANSLATOR_SHA256
from probe_arm9_translation import UPSTREAM_COMMIT

def stable():
    if source_snapshot()!=SNAPSHOT:raise ValueError('native EXMEM source/import/support closure changed')

class Reads(LegacyReads):
    def __init__(self,root,source):super().__init__(strict_path(root),strict_path(source))
    def private(self,path):return super().private(strict_path(path))
    def read(self,path,expected=None,kind='private',strict=False):
        if kind!='tool':return super().read(path,expected,kind,strict)
        p=strict_path(path)
        if p!=self.source/'recompiler/build-ivalice/nds_recompile.exe':raise ValueError('translator escapes pinned tool scope')
        raw=p.read_bytes();h=sha(raw)
        if expected is not None and h!=expected:raise ValueError('translator input identity differs')
        item={'sha256':h,'kind':kind};key=str(p)
        if key in self.observed and self.observed[key]!=item:raise ValueError('translator changed between reads')
        self.observed[key]=item;self.strict_paths.add(key);return raw

def read_input(reads,path,h=None,kind='private'):
    return reads.read(path,h,kind,strict=True)

def private_json(reads,path,h=None):return decode(read_input(reads,path,h))

def readiness_input(reads,path,item,archive,sources):
    # Only the two explicitly extended files may have a newer public version.
    # Their old bytes must still match the pinned readiness source archive;
    # current bytes are captured separately by the new snapshot and first loop.
    if item['kind']=='public':
        p=strict_path(path)
        try:name=p.relative_to(REPO).as_posix()
        except ValueError:raise ValueError('readiness public input escapes repository')
        if name in READINESS_CHANGES:
            if sources.get(name)!=item['sha256']:raise ValueError('readiness archive/source relationship differs')
            return read_input(reads,Path(archive)/name,item['sha256'])
    return read_input(reads,path,item['sha256'],item['kind'])

def admitted_readiness(reads,path,expected=APPROVED_READINESS):
    raw=read_input(reads,path,expected);record=decode(raw)
    if record.get('case_count')!=48 or record.get('original_generation_build_execution') is not False or record.get('original_crossing_authorized') is not False:
        raise ValueError('approved readiness scope differs')
    old_sources=record['source_preservation']['files']
    if old_sources!={**record['current_source_snapshot']['python']['sources'],**record['current_source_snapshot']['support']} or len(old_sources)!=112:
        raise ValueError('approved readiness source inventory differs')
    for n,h in old_sources.items():
        read_input(reads,Path(path).parent/'public-sources'/n,h)
        current=read_input(reads,REPO/n,kind='public')
        if sha(current)!=h and n not in READINESS_CHANGES:raise ValueError('reviewed readiness source changed outside new integration files')
    resolution=record['historical_evidence']['explicit_source_resolution']
    if resolution['profile']!='ivalice-exmem-scheduler-bindings-v1' or resolution['current_sources_are_old_execution_identity'] is not False:
        raise ValueError('reviewed source policy absent')
    for n,item in record['captured_inputs'].items():readiness_input(reads,n,item,Path(path).parent/'public-sources',old_sources)
    for n,item in resolution['mappings'].items():read_input(reads,Path(path).parent/'historical-public-sources'/n,item['sha256'])
    read_input(reads,Path(path).parent/'historical-source-bindings-private.json',resolution['document_sha256'])
    return record

def validate_rows(rows):
    wanted={(c,f,q,x) for c in (0,1) for f in (0,1) for q in (1,2,4) for x in ('A','B','C','D')}
    keys=[]
    for r in rows:
        key=(r['case'],r['first'],r['quantum'],r['exmem_fixture'])
        if any(type(v) is not int for v in key[:3]):raise ValueError('typed EXMEM case key required')
        keys.append(key)
        if key[3] not in 'ABCD' or len(key[3])!=1:raise ValueError('unknown EXMEM fixture')
        pair=next(p for p in PARAMETERS if p[0]==key[3]);parameters=r['parameters']
        if parameters!={'profile':1,'cartridge_idle':1,'view':[pair[1],pair[2]],'physically_proved_boot_state':False} or type(parameters['profile']) is not int or type(parameters['cartridge_idle']) is not int:
            raise ValueError('complete supplied EXMEM parameters differ')
        if type(r['new_requests']) is not int or type(r['completions']) is not int:raise ValueError('typed request/completion counts required')
        if r['post_sync_total_steps']!=149 or r['additional_cpu_steps']!=[8,0] or r['additional_memory_ops']!=[4,0] or r['new_requests']!=0 or r['completions']!=0 or r['following_call_executed'] is not False or r['expectation_seed_permitted'] is not False or r['idle_advancement'] is not False:
            raise ValueError('EXMEM exact stage scope differs')
        for name,value in LIMITS.items():
            if r['limits'].get(name)!=value:raise ValueError('EXMEM origin bounds differ')
        if r['after']['now']!=r['before']['now']+8 or r['after']['turns']!=r['before']['turns']+8 or r['after']['pending']!=r['before']['pending'] or r['after']['pending']['deadline']<=r['after']['now']:
            raise ValueError('EXMEM pending/time relationship differs')
    if len(keys)!=48 or set(keys)!=wanted:raise ValueError('exact unique 48 EXMEM keys required')

def old_inputs(m,old_out,old_data,readiness_path,readiness_sha):
    result=dict(old_data['inputs']);result.update(m['inputs'])
    for folder,files in ((old_out,m['files']),(Path(m['banks']),m['bank_files'])):
        for n,h in files.items():
            if Path(n).name!=n or n in ('.','..'):raise ValueError('retained artifact basename differs')
            result[str((folder/n).resolve())]=h
    result[str(Path(readiness_path).resolve())]=readiness_sha
    return result

def verify_expectations(repo,data,private_root,approved_sha=APPROVED_READINESS):
    if Path(repo).resolve()!=REPO or data.get('native_exmem_sources')!=SNAPSHOT or data.get('native_exmem_scope')!=SCOPE:
        raise ValueError('fresh EXMEM expectation/source/scope binding required')
    stable();reads=Reads(private_root,data['native_exmem_upstream'])
    if data['native_exmem_readiness_sha256']!=approved_sha:raise ValueError('approved readiness identity differs')
    ready=private_json(reads,data['native_exmem_readiness'],approved_sha)
    if data['native_exmem_rows']!=ready['schedules']:raise ValueError('case observations differ from immutable approval')
    candidates=[Path(n) for n in ready['captured_inputs'] if Path(n).name=='native-post-sync-experiment-private.json']
    if len(candidates)!=1:raise ValueError('one approved retained manifest required')
    old_out=candidates[0].parent;m=private_json(reads,candidates[0],ready['captured_inputs'][str(candidates[0])]['sha256'])
    if m!=data['native_exmem_old_manifest'] or str(old_out)!=data['native_exmem_old_experiment']:raise ValueError('retained manifest relationship differs')
    old=private_json(reads,old_out/'expectations-private.json',m['files']['expectations-private.json'])
    changed={'inputs','reference_sources','reference_provenance','public_sources','original_execution'}
    if any(data.get(k)!=v for k,v in old.items() if k not in changed):raise ValueError('accepted setup/protocol/post observations changed')
    if data['inputs']!=old_inputs(m,old_out,old,data['native_exmem_readiness'],approved_sha):raise ValueError('mandatory expectation inputs omitted/changed')
    config_path=Path(m['bootstrap'])/'probe_config.h';config=read_input(reads,config_path,data['inputs'][str(config_path.resolve())]).decode()
    regions=re.findall(r'^#define INIT_REGION_COUNT\s+(\d+)u?\s*$',config,re.M)
    if len(regions)!=1 or data.get('native_exmem_bootstrap_regions')!=int(regions[0]):raise ValueError('bootstrap summary count relationship differs')
    if data['reference_sources']!=SNAPSHOT['python']['sources'] or data['reference_provenance']!={'schema':1,'roots':list(ROOTS)} or data['public_sources']!=SNAPSHOT['support']:
        raise ValueError('complete current native source tables differ')
    for n,h in data['inputs'].items():read_input(reads,n,h)
    validate_rows(data['native_exmem_rows']);reads.unchanged();stable()

def expectations(args):
    stable();reads=Reads(args.private_root,args.source);out=reads.private(args.out)
    if out.exists():raise ValueError('fresh EXMEM experiment directory required')
    readiness=admitted_readiness(reads,args.readiness)
    candidates=[Path(n) for n in readiness['captured_inputs'] if Path(n).name=='native-post-sync-experiment-private.json']
    if len(candidates)!=1:raise ValueError('one retained post-sync manifest required')
    old_out=candidates[0].parent;m=private_json(reads,candidates[0],readiness['captured_inputs'][str(candidates[0])]['sha256'])
    data=private_json(reads,old_out/'expectations-private.json',m['files']['expectations-private.json'])
    image_paths=[Path(n) for n in data['inputs'] if Path(n).name=='main-image-private.bin']
    if len(image_paths)!=1:raise ValueError('one retained main ARM9 image required')
    image=read_input(reads,image_paths[0],data['inputs'][str(image_paths[0])]);computed=[]
    matrix(data['post_sync_proposal']['schedules'])
    for old in data['post_sync_proposal']['schedules']:
        offset=old['stop_instruction']['pc']-0x02000000
        if offset<0 or offset+36>len(image):raise ValueError('prefix outside retained main ARM9')
        computed.extend(derive(old,image[offset:offset+36],p) for p in PARAMETERS)
    # Symbolic proof expressions use tuples in memory and arrays in retained
    # JSON. Compare the exact serialized values, without relaxing field checks.
    computed=decode(json.dumps(computed))
    if computed!=readiness['schedules']:raise ValueError('independent static prefix predictions differ')
    validate_rows(computed)
    inputs=dict(data['inputs'])
    for n,h in inputs.items():read_input(reads,n,h)
    # All old bank/case/bootstrap inputs stay under their existing approved scope.
    for directory,files in ((old_out,m['files']),(Path(m['banks']),m['bank_files'])):
        for n,h in files.items():
            if Path(n).name!=n:raise ValueError('retained artifact child escapes')
            path=directory/n;read_input(reads,path,h);inputs[str(path.resolve())]=h
    for n,h in m['inputs'].items():read_input(reads,n,h);inputs[n]=h
    read_input(reads,args.readiness,APPROVED_READINESS);inputs[str(Path(args.readiness).resolve())]=APPROVED_READINESS
    data=deepcopy(data);data.update(native_exmem_sources=SNAPSHOT,native_exmem_scope=SCOPE,
        native_exmem_readiness=str(Path(args.readiness).resolve()),native_exmem_readiness_sha256=APPROVED_READINESS,
        native_exmem_rows=computed,native_exmem_old_manifest=m,native_exmem_old_experiment=str(old_out),
        native_exmem_upstream=str(Path(args.source).resolve()),inputs=inputs,
        reference_sources=SNAPSHOT['python']['sources'],reference_provenance={'schema':1,'roots':list(ROOTS)},
        public_sources=SNAPSHOT['support'],original_execution=False)
    config_path=Path(m['bootstrap'])/'probe_config.h';config=read_input(reads,config_path,inputs[str(config_path.resolve())]).decode()
    region_count=re.findall(r'^#define INIT_REGION_COUNT\s+(\d+)u?\s*$',config,re.M)
    if len(region_count)!=1 or not 1<=int(region_count[0])<=1024:raise ValueError('bootstrap region count unavailable')
    data['native_exmem_bootstrap_regions']=int(region_count[0])
    verify_expectations(REPO,data,args.private_root);reads.unchanged();stable()
    out.mkdir(parents=True);(out/'expectations-private.json').write_text(json.dumps(data,indent=2)+'\n')
    print(json.dumps({'expectations_frozen':True,'cases':48,'original_execution':False}))

def bank_config(raw):
    text=raw.decode().replace('\r\n','\n');base=re.findall(r'^load_address=(\d+)$',text,re.M);cpu=re.findall(r'^cpu="arm([79])"$',text,re.M)
    entries=re.findall(r'\[\[entry_point\]\]\naddr=(\d+)\nmode="(arm|thumb)"\nname="[^"\n]+"\nsize=(\d+)',text.replace('\r\n','\n'))
    if len(base)!=1 or len(cpu)!=1 or not entries:raise ValueError('retained bank config schema differs')
    if any(int(n)!=(2 if mode=='thumb' else 4) for p,mode,n in entries) or len({p for p,mode,n in entries})!=len(entries):raise ValueError('bank config instruction size/duplicate differs')
    return int(base[0]),0 if cpu[0]=='9' else 1,{int(p):int(mode=='thumb') for p,mode,n in entries if int(n)==(2 if mode=='thumb' else 4)}

def generated_bank(body,dispatch,words):
    records=re.findall(r'/\* ([0-9a-fA-F]{8})\s+([0-9a-fA-F]{8}) ([AT]) ',body)
    if len(records)!=len(words) or {(int(p,16),int(t=='T')) for p,s,t in records}!={(p,t) for p,(w,t) in words.items()} or any(p.lower()!=s.lower() for p,s,t in records):raise ValueError('fresh generated ownership/mode differs')
    if 'runtime_unimplemented_op(' in re.sub(r'/\*.*?\*/','',body,flags=re.S):raise ValueError('unsupported generated operation')
    arrays={n:bytes(int(v,16) for v in re.findall(r'0x([0-9a-fA-F]{2})u',b)) for n,b in re.findall(r'static const uint8_t (\w+)_bytes\[\] = \{(.*?)\};',dispatch,re.S)}
    units=re.findall(r'static const NdsStaticValidation (\w+) = \{0x([0-9a-fA-F]+)u, (\d+)u,',dispatch)
    if len(units)!=len(words):raise ValueError('fresh dispatch coverage differs')
    seen=set()
    for unit,p,n in units:
        p=int(p,16)
        if p not in words or p in seen:raise ValueError('duplicate/unknown dispatch owner')
        seen.add(p);word,t=words[p]
        if int(n)!=(2 if t else 4) or arrays.get(unit)!=word.to_bytes(int(n),'little'):raise ValueError('fresh dispatch bytes differ')
    if seen!=set(words):raise ValueError('dispatch keyset differs')

def banks(args):
    stable();reads=Reads(args.private_root,args.source);out=reads.private(args.out)
    data=private_json(reads,out/'expectations-private.json');verify_expectations(REPO,data,args.private_root)
    m=data['native_exmem_old_manifest'];old=Path(data['native_exmem_old_experiment'])
    plan=private_json(reads,old/'banks-plan-private.json',data['inputs'][str((old/'banks-plan-private.json').resolve())])
    words={int(c):{p:tuple(v) for p,v in rows} for c,rows in plan['words'].items()}
    extra={int(c):{int(p):tuple(v) for p,v in rows.items()} for c,rows in plan['extra'].items()}
    edges={int(c):set(map(tuple,rows)) for c,rows in plan['edges'].items()};groups={};covered={0:set(),1:set()}
    for spec in m['bank_specs']:
        name=spec['name'];c=spec['cpu']
        if type(c) is not int or c not in (0,1) or not re.fullmatch('[a-z0-9_]+',name):raise ValueError('bank identity differs')
        image=read_input(reads,Path(m['banks'])/(name+'.bin'),m['bank_files'][name+'.bin'])
        base,config_cpu,entries=bank_config(read_input(reads,Path(m['banks'])/(name+'.toml'),m['bank_files'][name+'.toml']))
        if config_cpu!=c or any(p not in words[c] or words[c][p][1]!=t for p,t in entries.items()):raise ValueError('old bank ownership/mode differs')
        g={'cpu':c,'base':base,'image':image,'words':{p:words[c][p] for p in entries}}
        for p,(word,thumb) in g['words'].items():
            n=2 if thumb else 4
            if not 0<=p-base<=len(image)-n or int.from_bytes(image[p-base:p-base+n],'little')!=word:raise ValueError('old bank source bytes differ')
        if covered[c]&set(entries):raise ValueError('overlapping old bank ownership')
        covered[c].update(entries);groups[name]=g
    if any(covered[c]!=set(words[c]) for c in (0,1)):raise ValueError('old catalog coverage differs')
    rows=data['native_exmem_rows'];pc=rows[0]['before']['cpu'][0]['pc']
    if any(r['before']['cpu'][0]['pc']!=pc for r in rows):raise ValueError('one original prefix site required')
    candidates=[g for g in groups.values() if g['cpu']==0 and 0<=pc-g['base']<=len(g['image'])-36]
    if len(candidates)!=1:raise ValueError('prefix bank mapping differs')
    g=candidates[0];raw=g['image'][pc-g['base']:pc-g['base']+36]
    if sha(raw[:32])!=rows[0]['proof']['prefix_sha256'] or sha(raw[32:])!=rows[0]['proof']['excluded_call_sha256']:raise ValueError('prefix runtime provenance differs')
    for j in range(8):
        p=pc+4*j;word=int.from_bytes(raw[j*4:j*4+4],'little')
        if p in words[0] and words[0][p]!=(word,0):raise ValueError('prefix catalog conflicts')
        words[0][p]=g['words'][p]=(word,0);extra[0].pop(p,None);edges[0].add((p,p+4))
    extra[0][pc+32]=(int.from_bytes(raw[32:],'little'),0)
    if pc+32 in dict(plan['words']['0']):raise ValueError('following call already in translated catalog; scope requires review')
    translator=Path(args.source)/'recompiler/build-ivalice/nds_recompile.exe'
    if sha(read_input(reads,translator,TRANSLATOR_SHA256,'tool'))!=TRANSLATOR_SHA256 or subprocess.check_output(['git','-C',str(args.source),'rev-parse','HEAD'],text=True).strip()!=UPSTREAM_COMMIT:
        raise ValueError('pinned translator/upstream differs')
    directory=reads.private(out/'banks')
    if directory.exists():raise ValueError('bank generation already attempted')
    directory.mkdir();specs=[]
    for name,g in sorted(groups.items()):
        image=g['image'];(directory/(name+'.bin')).write_bytes(image)
        cfg='[program]\nname="bounded EXMEM continuation"\nid="%s"\ncpu="arm%d"\nload_address=%d\nsize=%d\nentry_pc=%d\nauthoritative_entry_points=true\n[identity]\nsha1="%s"\n'%(name,9 if g['cpu']==0 else 7,g['base'],len(image),min(g['words']),hashlib.sha1(image).hexdigest())
        for p,(word,t) in sorted(g['words'].items()):cfg+='[[entry_point]]\naddr=%d\nmode="%s"\nname="instruction_%08x"\nsize=%d\n'%(p,'thumb' if t else 'arm',p,2 if t else 4)
        (directory/(name+'.toml')).write_text(cfg)
        with (directory/(name+'-translation-private.log')).open('wb') as log:subprocess.run([str(translator),'--config',str(directory/(name+'.toml')),'--bin',str(directory/(name+'.bin')),'--out',str(directory),'--bank',name,'--validate-live-bytes','--inline-leaf-max-insns','0'],stdout=log,stderr=subprocess.STDOUT,check=True,timeout=60)
        generated_bank((directory/(name+'.c')).read_text(),(directory/(name+'_dispatch.c')).read_text(),g['words'])
        (directory/(name+'_identity.c')).write_text('#include "runtime_arm.h"\nunsigned %s_static_cpu(void){return NDS_STATIC_CPU;}\n'%name)
        specs.append({'name':name,'cpu':g['cpu']})
    result={'banks':specs,'words':{c:sorted(v.items()) for c,v in words.items()},'extra':extra,'edges':{c:sorted(v) for c,v in edges.items()},
        'identity':{c:sha(json.dumps(sorted(v.items()),separators=(',',':')).encode()) for c,v in words.items()},
        'site':data['site'],'site_sha256':data['site_sha256'],'generator':{'path':str(translator.resolve()),'sha256':TRANSLATOR_SHA256,'upstream':UPSTREAM_COMMIT},'files':{p.name:sha(p.read_bytes()) for p in directory.iterdir()},
        'expectations_sha256':sha(read_input(reads,out/'expectations-private.json'))}
    reads.unchanged();verify_expectations(REPO,data,args.private_root);(out/'banks-plan-private.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps({'banks_generated':True,'banks':len(specs),'new_ARM9_instructions':8,'original_execution':False}))

def emit_observations(rows,prefix_words):
    validate_rows(rows);source=['#include "ivalice_native_exmem_extension.h"'];entries=[]
    for r in rows:
        old,new=r['before'],r['after'];p=r['parameters'];pc=old['cpu'][0]['pc'];origin=r['post_sync_origin']
        if len(prefix_words)!=8:raise ValueError('eight prefix words required')
        values=[str(r['case'])+'u',str(r['first'])+'u',str(r['quantum'])+'u',str('ABCD'.index(r['exmem_fixture']))+'u',str(pc)+'u',str(pc+32)+'u',vector(prefix_words),
            '{1,'+vector(p['view'])+',1}',cpu(new['cpu'][0],new['memory_ops'][0]-origin['memory_ops'][0]),
            str(old['now'])+'u',str(old['turns'])+'u',str(new['now'])+'u',str(new['turns'])+'u',
            vector(old['cpu_steps']),vector(old['memory_ops']),vector(new['cpu_steps']),vector(new['memory_ops']),
            str(old['whole_history_events'])+'u',str(new['whole_history_events'])+'u',str(old['pending']['deadline'])+'u',
            str(r['scheduler_before']['next_cpu'])+'u',str(r['scheduler_before']['remaining'])+'u',
            str(r['scheduler_after']['next_cpu'])+'u',str(r['scheduler_after']['remaining'])+'u',
            '{'+','.join(vector(e) for e in r['new_io_events'])+'}']
        entries.append('{'+','.join(values)+'}')
    return '\n'.join(source+['const IvnExmemObservation ivn_exmem_observations[]={'+','.join(entries)+'};','const unsigned ivn_exmem_observation_count=48;'])+'\n'

def cases(args):
    reads=Reads(args.private_root,args.source);out=reads.private(args.out)
    data=private_json(reads,out/'expectations-private.json');verify_expectations(REPO,data,args.private_root)
    plan=private_json(reads,out/'banks-plan-private.json')
    if plan['expectations_sha256']!=sha(read_input(reads,out/'expectations-private.json')):raise ValueError('bank expectation binding differs')
    for n,h in plan['files'].items():read_input(reads,out/'banks'/n,h)
    if (out/'native_exmem_cases.c').exists():raise ValueError('cases already attempted')
    old=Path(data['native_exmem_old_experiment']);m=data['native_exmem_old_manifest']
    text=read_input(reads,old/'native_delay_cases.c',m['files']['native_delay_cases.c']).decode();marker='static const IvnEvent delay_events_0[]='
    if text.count(marker)!=1:raise ValueError('retained setup case data boundary differs')
    setup=marker+text.split(marker,1)[1];source=['#include "ivalice_native_delay_case.h"'];targets=[]
    for c in (0,1):
        records=[]
        for pc,(word,t) in plan['words'][str(c)]:
            candidates=[]
            for spec in plan['banks']:
                if spec['cpu']!=c:continue
                base,_,entries=bank_config(read_input(reads,out/'banks'/(spec['name']+'.toml'),plan['files'][spec['name']+'.toml']))
                if pc in entries:candidates.append(spec['name'])
            if len(candidates)!=1:raise ValueError('one compiled owner per site required')
            fn=candidates[0]+'_instruction_'+format(pc,'08x');source.append('extern void '+fn+'(void);')
            meta={'reads':0xe001 if pc==data['site'] else 0x6000,'writes':0,'flags_required':0,'kind':'service' if pc==data['site'] else 'return','register_list':0} if t else metadata(word)
            kind='SERVICE' if meta['kind']=='service' else KINDS[meta['kind']]
            records.append('{%du,%du,%du,%du,%du,IVNA_%s,%du,%s,%du}'%(pc,word,meta['reads'],meta['writes'],meta['flags_required'],kind,meta['register_list'],fn,t));targets.append([c,pc,t,31])
        for p,(word,t) in sorted((int(p),v) for p,v in plan['extra'][str(c)].items()):records.append('{%du,%du,0,0,0,IVNA_DATA,0,NULL,0}'%(p,word));targets.append([c,p,0,31])
        source.append('static const IvnArmSite delay_cpu%d_sites[]={%s};'%(c,','.join(records)))
        source.append('static const IvnArmEdge delay_cpu%d_edges[]={%s};'%(c,','.join(vector(e) for e in plan['edges'][str(c)])))
        banks=[b for b in plan['banks'] if b['cpu']==c]
        for b in banks:source.append('unsigned '+b['name']+'_static_cpu(void);')
        source.append('static unsigned delay_cpu%d_identity(void){return (%s)?2u:%du;}'%(c,' || '.join(b['name']+'_static_cpu()!=%du'%c for b in banks),c))
        source.append('static const char* delay_cpu%d_sha(void){return "%s";}'%(c,plan['identity'][str(c)]))
    source+=['static const IvnTarget delay_targets[]={'+','.join(vector(t) for t in targets)+'};',
        'const char ivn_delay_bank_sha256[]="%s";'%plan['identity']['1'],'const char ivn_delay_site_sha256[]="%s";'%data['site_sha256'],
        'static const char* delay_site_sha(void){return ivn_delay_site_sha256;}',
        'const IvnPortDelaySite ivn_delay_site={1,1,%du,1,31,0xdf03,%du};'%(data['site'],data['duration']),
        'const uint64_t ivn_delay_limit=%du;'%data['limit']]
    assign='void ivn_delay_banks(IvnArmBridge* b){'
    for c in (0,1):
        assign+='b->bank[%d]=(IvnArmBank){%d,delay_cpu%d_identity,delay_cpu%d_sites,sizeof(delay_cpu%d_sites)/sizeof(delay_cpu%d_sites[0]),delay_cpu%d_edges,sizeof(delay_cpu%d_edges)/sizeof(delay_cpu%d_edges[0])};'%(c,c,c,c,c,c,c,c,c)
        assign+='b->compiled_bank_sha256[%d]=delay_cpu%d_sha;b->compiled_site_sha256[%d]=delay_site_sha;'%(c,c,c)
    source.append(assign+'b->world->targets=delay_targets;b->world->target_count=sizeof(delay_targets)/sizeof(delay_targets[0]);b->port_bank_sha256=ivn_delay_bank_sha256;b->port_site_sha256=ivn_delay_site_sha256;b->port_pc_convention=1;}')
    (out/'native_delay_cases.c').write_text('\n'.join(source)+'\n'+setup)
    for name in ('native_protocol_cases.c','native_post_sync_cases.c','bootstrap_namespace.h'):(out/name).write_bytes(read_input(reads,old/name,m['files'][name]))
    pc=data['native_exmem_rows'][0]['before']['cpu'][0]['pc'];words=dict((p,w) for p,(w,t) in plan['words']['0'])
    (out/'native_exmem_cases.c').write_text(emit_observations(data['native_exmem_rows'],[words[pc+4*i] for i in range(8)]))
    headers={n:h for n,h in m['upstream_headers'].items()}
    for n,h in headers.items():read_input(reads,n,h,'header')
    files={n:sha((out/n).read_bytes()) for n in ('expectations-private.json','banks-plan-private.json','native_delay_cases.c','native_protocol_cases.c','native_post_sync_cases.c','native_exmem_cases.c','bootstrap_namespace.h')}
    manifest={'schema':1,'profile':'native-exmem-48-v1','source_snapshot':SNAPSHOT,'scope':SCOPE,'approved_readiness_sha256':APPROVED_READINESS,
        'bootstrap':m['bootstrap'],'checkpoint':m['checkpoint'],'legacy_cases':m['legacy_cases'],'banks':str(out/'banks'),
        'bank_specs':plan['banks'],'bank_files':plan['files'],'inputs':data['inputs'],'upstream_headers':headers,'files':files,'original_execution':False}
    reads.unchanged();verify_expectations(REPO,data,args.private_root)
    (out/'native-exmem-experiment-private.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print(json.dumps({'cases_generated':True,'cases':48,'original_execution':False}))

def build(args):
    stable();reads=Reads(args.private_root,args.source);out=reads.private(args.out)
    path=out/'native-exmem-experiment-private.json';raw=read_input(reads,path);m=decode(raw)
    data=private_json(reads,out/'expectations-private.json',m['files']['expectations-private.json']);verify_expectations(REPO,data,args.private_root)
    if not args.cmake:raise ValueError('supply the existing installed CMake executable')
    if (out/'build-record-private.json').exists():raise ValueError('build already recorded; preserve it')
    import os
    directory=reads.private(out/'cmake-build');preset='windows' if os.name=='nt' else 'linux'
    command=[str(args.cmake),'--preset',preset,'-B',str(directory),'-DIVALICE_BUILD_UPSTREAM_TOOLS=ON','-DIVALICE_BUILD_TRANSLATED_CPU_TESTS=ON','-DIVALICE_UPSTREAM_SOURCE_DIR='+str(args.source)]
    for name in ('SYNC','DELAY','PROTOCOL','POST_SYNC','LEAF','MEMORY','PAIR','INIT'):command.append('-DIVALICE_PRIVATE_'+name+'_DIR=')
    command.append('-DIVALICE_PRIVATE_EXMEM_DIR='+str(out))
    cfg=out/'configure-private.log';log=out/'build-private.log'
    with cfg.open('wb') as f:configured=subprocess.run(command,cwd=REPO,stdout=f,stderr=subprocess.STDOUT,timeout=180).returncode
    if configured!=0:raise ValueError('private CMake configure failed; retain log')
    with log.open('wb') as f:code=subprocess.run([str(args.cmake),'--build',str(directory),'--config','Release','--parallel','2','--target','native_exmem_test'],cwd=REPO,stdout=f,stderr=subprocess.STDOUT,timeout=180).returncode
    if code!=0:raise ValueError('private native compilation failed; retain log')
    candidates=[directory/'Release/native_exmem_test.exe',directory/'native_exmem_test'];found=[p for p in candidates if p.is_file()]
    if len(found)!=1:raise ValueError('one built original executable required')
    reads.unchanged();verify_expectations(REPO,data,args.private_root)
    record={'schema':1,'target':'native_exmem_test','jobs':2,'configure_exit':configured,'build_exit':code,
        'manifest_sha256':sha(raw),'source_snapshot':SNAPSHOT,'cache_sha256':sha((directory/'CMakeCache.txt').read_bytes()),
        'executable_sha256':sha(found[0].read_bytes()),'configure_log_sha256':sha(cfg.read_bytes()),'build_log_sha256':sha(log.read_bytes()),
        'original_execution':False,'platform':'Windows x86-64' if os.name=='nt' else 'local POSIX'}
    (out/'build-record-private.json').write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({'compiled':True,'original_execution':False,'platform':record['platform']}))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','source','out','readiness'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--cmake',type=Path)
    p.add_argument('--stage',choices=('expectations','banks','cases','build'),required=True);a=p.parse_args()
    {'expectations':expectations,'banks':banks,'cases':cases,'build':build}[a.stage](a)
