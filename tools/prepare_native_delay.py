"""Private one-delay admission, independent expectations and bank preparation.

No ROM/BIOS access or native execution. All recovered bytes/cases remain private.
"""
import argparse
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
from types import SimpleNamespace
from reference_source_guard import capture,verify_snapshot,verify_record,provenance
# Capture before importing the local semantic references in a fresh CLI process;
# reject later changes rather than recapture and silently credit a new version.
REPO=Path(__file__).resolve().parents[1]
REFERENCE_IMPORT_SNAPSHOT=capture(REPO)
from arm9_memory_probe import private_paths
from copied_word_provenance import copied_word_sources
from inspect_following_sync import Investigation
from native_delay_reference import run
from native_arm_admission import metadata
from prepare_native_sync import KINDS
from prepare_native_sync_cases import key
from prepare_native_sync_cases import vector,PHYSICAL,SIZES
from probe_arm9_translation import digest,UPSTREAM_COMMIT,inside
from arm9_pair_probe import TRANSLATOR_SHA256
from prepare_arm9_ipc import c_state

NAMES={'meta':'ipc-arm7-analysis-20261102-01/startup-ipc-private.json',
 'arm7':'ipc-arm7-analysis-20261102-01/main-arm7-private.bin','arm9':'ipc-arm9-native-20261102-02/main-image-private.bin',
 'prov':'arm7-entry-provenance-20261102-03/entry-provenance-private.json',
 'peer':'arm7-sync-entry-20261102-04/sync-entry-private.json','order':'native-sync-order-20261102-02/sync-order-private.json',
 'accepted':'ipc-arm9-native-20261102-02/loader-reference-private.json',
 'following':'following-sync-analysis-20261102-05/following-sync-private.json',
 'proposal':'port-delay-admission-20261102-03/proposal-private.json',
 'bankfacts':'following-sync-analysis-20261102-05/bank-evidence-private.json'}

class SourceBoundReference(Investigation):
    def __init__(self,args,case,*values):
        if hasattr(args,'protocol_private_root'):
            for suffix in ('bytes','state'):
                private_item(args.protocol_private_root,args.checkpoint/('case%d-final-%s.bin'%(case,suffix)))
        super().__init__(args,case,*values)
    def fact(self,c,pc,n):return {'pc':pc,'raw':self.word(c,pc,n)}

def private_item(root,path):
    """Validate each resolved child immediately before data access, not its parent."""
    path=Path(path);private_paths(root,[path]);return path

def private_json(root,path):return json.loads(private_item(root,path).read_text())

def private_digest(root,path):return digest(private_item(root,path))

def private_files(root,directory):
    for path in private_item(root,directory).iterdir():
        private_item(root,path)
        if path.is_file():yield path

def external_item(source,path):
    path=Path(path)
    if not inside(path.resolve(),Path(source).resolve()) or inside(path.resolve(),REPO):
        raise ValueError('external input escapes approved checkout')
    return path

def expectations(args):
    references=verify_snapshot(REPO,REFERENCE_IMPORT_SNAPSHOT)
    out=args.out;root=args.saved_root;paths={k:root/v for k,v in NAMES.items()}
    private_paths(args.private_root,list(paths.values())+[out,args.checkpoint])
    if out.exists():raise ValueError('fresh private preparation required')
    hashes={str(p):digest(p) for p in paths.values()};load=lambda k:json.loads(paths[k].read_text())
    proposal=load('proposal')
    for p,sha in proposal['inputs'].items():
        p=Path(p);private_paths(args.private_root,[p])
        if digest(p)!=sha:raise ValueError('proposal evidence changed')
    # Current implementation must be the reviewed, authored-tested contract.
    for name in ('runtime/ivalice_native_context.c','runtime/ivalice_native_context.h',
                 'runtime/ivalice_native_arm_bridge.c','runtime/ivalice_native_arm_bridge.h','runtime/ivalice_native_schedule.c'):
        if digest(REPO/name)!=proposal['public_sources'][name]:raise ValueError('reviewed runtime changed')
    seal=json.loads((args.checkpoint/'execution-seal-private.json').read_text())
    result=json.loads((args.checkpoint/'execution-result-private.json').read_text())
    if not result['native_verified'] or result['checked']!=seal['checked']:raise ValueError('accepted seal/result mismatch')
    for path,sha in seal['checked'].items():
        p=Path(path).resolve()
        if not inside(p,REPO):
            private_paths(args.private_root,[p])
            if digest(p)!=sha:raise ValueError('immutable accepted private input changed')
            hashes[str(p)]=sha
    meta=load('meta');prov=load('prov');arm7=paths['arm7'].read_bytes();arm9=paths['arm9'].read_bytes()
    if digest(paths['arm7'])!=meta['image_sha256'] or digest(paths['arm7'])!=prov['source_image_sha256']:raise ValueError('image provenance mismatch')
    mapping,_=copied_word_sources(prov['second_audit'],arm7,meta['image_base'])
    bankfacts=load('bankfacts')
    refargs=SimpleNamespace(checkpoint=args.checkpoint,copy_mapping=mapping,decode_cache={})
    peer=load('peer');order=load('order');accepted=load('accepted');reports=[]
    site=proposal['profile']['pc'];limit=proposal['proposed_schedules']['logical_turn_and_time_limit']
    for case in range(2):
        host=next(r for r in order['reports'] if r['case']==case and r['order']=='baseline-before-peer')
        for first in (0,1):
            for quantum in (1,2,4):
                engine=SourceBoundReference(refargs,case,peer['reports'][case],host,accepted['cases'][case],prov,meta,arm7,arm9,bankfacts)
                report=run(engine,first,quantum,site,limit)
                report['case']=case;report['trace']=deepcopy(engine.trace)
                report['patches']=[{'offset':e['physical_address']-0x10000000,'width':e['width'],
                    'value':e.get('value',0),'state':2 if e['kind']=='opaque_stack_write' else 1}
                    for e in engine.trace if e['kind'] in ('write','opaque_stack_write')]
                reports.append(report);del engine
    if any(digest(Path(p))!=sha for p,sha in hashes.items()):raise ValueError('evidence changed during preparation')
    verify_snapshot(REPO,references) # BEFORE publishing any prepared result.
    out.mkdir(parents=True)
    data={'inputs':hashes,'site':site,'site_sha256':proposal['profile']['site_sha256'],
        'duration':proposal['profile']['max_ticks'],'limit':limit,'reports':reports,
        'checkpoint':str(args.checkpoint),'saved_root':str(root),'original_execution':False,
        'owner_approval':'Planning Chat 03 owner ok: one conditional IvalicePortDelayV1 crossing',
        'reference_sources':references['sources'],'reference_provenance':provenance(references)}
    (out/'expectations-private.json').write_text(json.dumps(data,indent=2)+'\n')
    print(json.dumps({'independent_expectations':True,'schedules':len(reports),'all_connected':True,'original_execution':False}))

def prepare_banks(args,reference_verifier=verify_record):
    out=args.out;scope=args.private_root;private_paths(scope,[out,args.saved_root]);record=private_json(scope,out/'expectations-private.json')
    reference_verifier(REPO,record)
    for path,sha in record['inputs'].items():
        if private_digest(scope,path)!=sha:raise ValueError('expectation input changed')
    source=args.source
    if subprocess.check_output(['git','-C',str(source),'rev-parse','HEAD'],text=True).strip()!=UPSTREAM_COMMIT:raise ValueError('upstream differs')
    translator=external_item(source,source/'recompiler/build-ivalice/nds_recompile.exe')
    if digest(translator)!=TRANSLATOR_SHA256:raise ValueError('translator differs')
    directory=private_item(scope,out/'banks')
    if directory.exists():raise ValueError('bank generation already attempted')
    directory.mkdir()
    root=args.saved_root;oldplan=private_json(scope,root/'native-sync-20261102-02/native-sync-plan-private.json')
    words={c:{pc:(w,0) for pc,w in oldplan['words'][str(c)]} for c in (0,1)}
    edges={c:set(tuple(e) for e in oldplan['edges'][str(c)]) for c in (0,1)}
    for r in record['reports']:
        trace=r['trace'];pcs={c:[] for c in (0,1)}
        for e in trace:
            if e['kind']!='instruction':continue
            c=e['cpu'];pc=e['pc'];item=(e['raw'],int(e['mode']=='thumb'))
            if pc in words[c] and words[c][pc]!=item:raise ValueError('changing runtime bytes')
            words[c][pc]=item;pcs[c].append(pc)
        for c in (0,1):
            sequence=pcs[c]+[r['cpu'][c]['pc']];edges[c].update(zip(sequence,sequence[1:]))
    meta=private_json(scope,root/NAMES['meta']);prov=private_json(scope,root/NAMES['prov'])
    arm7=private_item(scope,root/NAMES['arm7']).read_bytes();arm9=private_item(scope,root/NAMES['arm9']).read_bytes()
    mapping,_=copied_word_sources(prov['second_audit'],arm7,meta['image_base'])
    def raw_bytes(c,pc,n):
        if c==0:
            if not 0x02000000<=pc<=0x02000000+len(arm9)-n:raise ValueError('ARM9 source outside main image')
            return arm9[pc-0x02000000:pc-0x02000000+n]
        if meta['image_base']<=pc<=meta['image_base']+len(arm7)-n:return arm7[pc-meta['image_base']:pc-meta['image_base']+n]
        if any(pc+i not in mapping for i in range(n)):raise ValueError('copied bytes lack verified mapping')
        return bytes(arm7[mapping[pc+i]['source']-meta['image_base']] for i in range(n))
    if hashlib.sha256(raw_bytes(1,record['site'],4)).hexdigest()!=record['site_sha256']:raise ValueError('site hash differs')
    extra={c:{} for c in (0,1)}
    for c in (0,1):
        for pc,(word,thumb) in list(words[c].items()):
            if not thumb and metadata(word)['kind']=='call' and pc+4 not in words[c]:extra[c][pc+4]=(int.from_bytes(raw_bytes(c,pc+4,4),'little'),0)
    for target in record.get('stop_targets',[]):
        c,pc,thumb=target
        if c not in (0,1) or thumb!=0 or pc&3:raise ValueError('unsupported declared stop continuation')
        if pc not in words[c]:extra[c][pc]=(int.from_bytes(raw_bytes(c,pc,4),'little'),0)
    groups={}
    for c in (0,1):
        for pc,(word,thumb) in words[c].items():
            n=2 if thumb else 4
            if int.from_bytes(raw_bytes(c,pc,n),'little')!=word:raise ValueError('runtime/source identity differs')
            if c==0:name='arm9_wait';base=0x02000000;image=arm9
            elif meta['image_base']<=pc<meta['image_base']+len(arm7):name='arm7_main';base=meta['image_base'];image=arm7
            else:name='arm7_copied_'+format(pc&~0x7fff,'08x');base=pc&~0x7fff;image=None
            g=groups.setdefault(name,{'cpu':c,'base':base,'image':image,'words':{}});g['words'][pc]=(word,thumb)
    identities={c:hashlib.sha256(json.dumps(sorted(words[c].items()),separators=(',',':')).encode()).hexdigest() for c in (0,1)}
    banks=[]
    for name,g in sorted(groups.items()):
        image=g['image']
        if image is None:
            image=bytearray(0x8000)
            for pc,(w,t) in g['words'].items():image[pc-g['base']:pc-g['base']+(2 if t else 4)]=w.to_bytes(2 if t else 4,'little')
        private_item(scope,directory/(name+'.bin')).write_bytes(image)
        config='[program]\nname="one-delay admitted instructions"\nid="%s"\ncpu="arm%d"\nload_address=%d\nsize=%d\nentry_pc=%d\nauthoritative_entry_points=true\n[identity]\nsha1="%s"\n'%(name,9 if g['cpu']==0 else 7,g['base'],len(image),min(g['words']),hashlib.sha1(image).hexdigest())
        for pc,(w,t) in sorted(g['words'].items()):config+='[[entry_point]]\naddr=%d\nmode="%s"\nname="instruction_%08x"\nsize=%d\n'%(pc,'thumb' if t else 'arm',pc,2 if t else 4)
        private_item(scope,directory/(name+'.toml')).write_text(config)
        with private_item(scope,directory/(name+'-translation-private.log')).open('wb') as log:
            subprocess.run([str(translator),'--config',str(directory/(name+'.toml')),'--bin',str(directory/(name+'.bin')),'--out',str(directory),'--bank',name,'--validate-live-bytes','--inline-leaf-max-insns','0'],stdout=log,stderr=subprocess.STDOUT,check=True,timeout=60)
        body=private_item(scope,directory/(name+'.c')).read_text();records=re.findall(r'/\* ([0-9a-fA-F]{8})\s+([0-9a-fA-F]{8}) ([AT]) ',body)
        if len(records)!=len(g['words']) or {(int(p,16),int(m=='T')) for p,s,m in records}!={(p,t) for p,(w,t) in g['words'].items()} or any(p.lower()!=s.lower() for p,s,m in records):raise ValueError('generated ownership/mode differs')
        if 'runtime_unimplemented_op(' in re.sub(r'/\*.*?\*/','',body,flags=re.S):raise ValueError('unsupported generated operation')
        # Check exact dispatch bytes for both modes and all units.
        dispatch=private_item(scope,directory/(name+'_dispatch.c')).read_text()
        arrays={n:bytes(int(v,16) for v in re.findall(r'0x([0-9a-fA-F]{2})u',b)) for n,b in re.findall(r'static const uint8_t (\w+)_bytes\[\] = \{(.*?)\};',dispatch,re.S)}
        units=re.findall(r'static const NdsStaticValidation (\w+) = \{0x([0-9a-fA-F]+)u, (\d+)u,',dispatch)
        if len(units)!=len(g['words']):raise ValueError('dispatch coverage differs')
        for unit,p,n in units:
            pc=int(p,16);w,t=g['words'][pc]
            if int(n)!=(2 if t else 4) or arrays[unit]!=raw_bytes(g['cpu'],pc,int(n)):raise ValueError('dispatch bytes differ')
        private_item(scope,directory/(name+'_identity.c')).write_text('#include "runtime_arm.h"\nunsigned %s_static_cpu(void){return NDS_STATIC_CPU;}\n'%name)
        banks.append({'name':name,'cpu':g['cpu']})
    plan={'banks':banks,'words':{c:sorted(v.items()) for c,v in words.items()},'extra':extra,
        'edges':{c:sorted(v) for c,v in edges.items()},'identity':identities,'site':record['site'],'site_sha256':record['site_sha256'],
        'files':{p.name:private_digest(scope,p) for p in private_files(scope,directory)},'expectations_sha256':private_digest(scope,out/'expectations-private.json')}
    reference_verifier(REPO,record)
    private_item(scope,out/'banks-plan-private.json').write_text(json.dumps(plan,indent=2)+'\n')
    print(json.dumps({'banks_generated':True,'bank_count':len(banks),'original_execution':False}))

def prepare_cases(args,reference_verifier=verify_record):
    out=args.out;scope=args.private_root;private_paths(scope,[out,args.checkpoint,args.saved_root]);directory=private_item(scope,out/'banks')
    data=private_json(scope,out/'expectations-private.json');plan=private_json(scope,out/'banks-plan-private.json')
    reference_verifier(REPO,data)
    if private_digest(scope,out/'expectations-private.json')!=plan['expectations_sha256']:raise ValueError('expectations changed')
    if (out/'native_delay_cases.c').exists():raise ValueError('case preparation already attempted')
    for name,sha in plan['files'].items():
        if private_digest(scope,directory/name)!=sha:raise ValueError('generated bank changed')
    source=['#include "ivalice_native_delay_case.h"']
    words={int(c):{int(p):(w,t) for p,(w,t) in rows} for c,rows in plan['words'].items()}
    targets=[]
    meta=private_json(scope,args.saved_root/NAMES['meta'])
    for c in (0,1):
        records=[]
        for pc,(w,t) in sorted(words[c].items()):
            name='arm9_wait' if c==0 else 'arm7_main' if meta['image_base']<=pc<meta['image_base']+meta['image_size'] else 'arm7_copied_'+format(pc&~0x7fff,'08x')
            fn=name+'_instruction_'+format(pc,'08x');source.append('extern void '+fn+'(void);')
            if t:m={'reads':0xe001 if pc==data['site'] else 0x6000,'writes':0,'flags_required':0,'kind':'service' if pc==data['site'] else 'return','register_list':0}
            else:m=metadata(w)
            kind='SERVICE' if m['kind']=='service' else KINDS[m['kind']]
            records.append('{%du,%du,%du,%du,%du,IVNA_%s,%du,%s,%du}'%(pc,w,m['reads'],m['writes'],m['flags_required'],kind,m['register_list'],fn,t))
            targets.append([c,pc,t,31])
        for pc,(w,t) in sorted((int(p),v) for p,v in plan['extra'][str(c)].items()):
            records.append('{%du,%du,0,0,0,IVNA_DATA,0,NULL,0}'%(pc,w));targets.append([c,pc,0,31])
        source.append('static const IvnArmSite delay_cpu%d_sites[]={%s};'%(c,','.join(records)))
        source.append('static const IvnArmEdge delay_cpu%d_edges[]={%s};'%(c,','.join(vector(e) for e in plan['edges'][str(c)])))
        for bank in plan['banks']:
            if bank['cpu']==c:source.append('unsigned '+bank['name']+'_static_cpu(void);')
        check=' || '.join(bank['name']+'_static_cpu()!=%du'%c for bank in plan['banks'] if bank['cpu']==c)
        source.append('static unsigned delay_cpu%d_identity(void){return (%s)?2u:%du;}'%(c,check,c))
        source.append('static const char* delay_cpu%d_sha(void){return "%s";}'%(c,plan['identity'][str(c)]))
    source+=['static const IvnTarget delay_targets[]={'+','.join(vector(t) for t in targets)+'};',
        'const char ivn_delay_bank_sha256[]="%s";'%plan['identity']['1'],
        'const char ivn_delay_site_sha256[]="%s";'%data['site_sha256'],
        'static const char* delay_site_sha(void){return ivn_delay_site_sha256;}',
        'const IvnPortDelaySite ivn_delay_site={1,1,%du,1,31,0xdf03,%du};'%(data['site'],data['duration']),
        'const uint64_t ivn_delay_limit=%du;'%data['limit']]
    setup='void ivn_delay_banks(IvnArmBridge* b){'
    for c in (0,1):
        setup+='b->bank[%d]=(IvnArmBank){%d,delay_cpu%d_identity,delay_cpu%d_sites,sizeof(delay_cpu%d_sites)/sizeof(delay_cpu%d_sites[0]),delay_cpu%d_edges,sizeof(delay_cpu%d_edges)/sizeof(delay_cpu%d_edges[0])};'%(c,c,c,c,c,c,c,c,c)
        setup+='b->compiled_bank_sha256[%d]=delay_cpu%d_sha;b->compiled_site_sha256[%d]=delay_site_sha;'%(c,c,c)
    setup+='b->world->targets=delay_targets;b->world->target_count=sizeof(delay_targets)/sizeof(delay_targets[0]);b->port_bank_sha256=ivn_delay_bank_sha256;b->port_site_sha256=ivn_delay_site_sha256;b->port_pc_convention=1;}'
    source.append(setup)
    def cpu(p,memory=0):
        pending=p['pending'];known=sum(1<<r for r in p['known_registers'])
        return '{'+','.join([vector(p['registers']),str(known)+'u',str(p['flags'])+'u',str(p['flags_known'])+'u',str(len(pending))+'u',
          '{'+','.join(vector(f) for f in pending)+'}' if pending else '{{0}}',str(p['steps'])+'u',str(memory)+'u'])+'}'
    cases=[]
    for i,r in enumerate(data.get('setup_reports',data['reports'])):
        source+=['static const IvnEvent delay_events_%d[]={%s};'%(i,','.join(vector(v) for v in r['events'])),
            'static const IvnDelayRetirement delay_retired_%d[]={%s};'%(i,','.join(vector(v) for v in r['retired'])),
            'static const IvnDelayPatch delay_patches_%d[]={%s};'%(i,','.join(vector([v['offset'],v['width'],v['value'],v['state']]) for v in r['patches']) or '{0}'),
            'static const IvnDelayCheckpoint delay_checkpoints_%d[]={%s};'%(i,','.join('{%du,%du,{%s,%s}}'%({'request':0,'completion':1,'wrapper-return':2}[x['why']],x['time'],cpu(x['cpu'][0]),cpu(x['cpu'][1])) for x in r['checkpoints']))]
        cases.append('{%du,%du,%du,%du,{%s,%s},%s,delay_events_%d,%du,delay_retired_%d,%du,delay_patches_%d,%du,delay_checkpoints_%d,%du}'%
            (r['case'],r['first'],r['quantum'],r['time'],cpu(r['cpu'][0],r['memory_ops'][0]),cpu(r['cpu'][1],r['memory_ops'][1]),c_state(r['ipc']),i,len(r['events']),i,len(r['retired']),i,len(r['patches']),i,len(r['checkpoints'])))
    source+=['const IvnDelaySchedule ivn_delay_schedules[]={'+','.join(cases)+'};','const unsigned ivn_delay_schedule_count=%du;'%len(cases)]
    private_item(scope,out/'native_delay_cases.c').write_text('\n'.join(source)+'\n')
    legacy=args.checkpoint
    private_item(scope,out/'bootstrap_namespace.h').write_bytes(private_item(scope,legacy/'bootstrap_namespace.h').read_bytes())
    old=private_json(scope,legacy/'native-sync-experiment-private.json')
    names=['CMakeLists.txt','CMakePresets.json','tests/arm9_init_harness.c','tests/native_sync_harness.c','tests/native_delay_harness.c',
        'runtime/ivalice_native_context.c','runtime/ivalice_native_context.h','runtime/ivalice_native_arm_bridge.c','runtime/ivalice_native_arm_bridge.h',
        'runtime/ivalice_native_schedule.c','runtime/ivalice_native_schedule.h','runtime/ivalice_native_delay_case.h','runtime/ivalice_native_sync_case.h',
        'runtime/ivalice_native_handoff.h','runtime/ivalice_ipc.c','runtime/ivalice_ipc.h','tools/prepare_native_delay.py','tools/native_delay_reference.py']
    manifest={'schema':1,'bootstrap':old['bootstrap'],'banks':str(directory),'bank_specs':plan['banks'],
        'legacy_cases':str(legacy/'native_sync_cases.c'),'checkpoint':str(legacy),
        'public_sources':{n:digest(REPO/n) for n in names},'inputs':data['inputs'],
        'reference_sources':data['reference_sources'],'reference_provenance':data['reference_provenance'],
        'files':{p.name:private_digest(scope,p) for p in private_files(scope,out)},
        'bank_files':plan['files'],'original_execution':False,'conditional_port_api':'IvalicePortDelayV1'}
    reference_verifier(REPO,data)
    private_item(scope,out/'native-delay-experiment-private.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print(json.dumps({'cases_frozen':True,'schedules':len(cases),'original_execution':False}))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','saved-root','checkpoint','out','source'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--stage',choices=['expectations','banks','cases'],required=True)
    a=p.parse_args();{'expectations':expectations,'banks':prepare_banks,'cases':prepare_cases}[a.stage](a)
