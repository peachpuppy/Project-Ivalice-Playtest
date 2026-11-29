"""Authored native EXMEM admission/driver regressions; no private game inputs."""
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import re
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_native_exmem as prep
import run_native_exmem as driver
from prepare_authored_exmem_cases import rows as authored_rows
from probe_arm9_function import abi_globals

def save(path,value):
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_bytes(json.dumps(value).encode() if isinstance(value,dict) else value.encode() if isinstance(value,str) else value)
    return hashlib.sha256(path.read_bytes()).hexdigest()

def config(name,c,base,words):
    text='[program]\nload_address=%d\ncpu="arm%d"\n'%(base,9 if not c else 7)
    for pc,(word,t) in words.items():text+='[[entry_point]]\naddr=%d\nmode="%s"\nname="instruction_%08x"\nsize=%d\n'%(pc,'thumb' if t else 'arm',pc,2 if t else 4)
    return text

def generated(words):
    body='';dispatch=''
    for i,(pc,(word,t)) in enumerate(words.items()):
        body+='/* %08x %08x %s */\n'%(pc,pc,'T' if t else 'A')
        n=2 if t else 4
        dispatch+='static const uint8_t u%d_bytes[] = {%s};\n'%(i,','.join('0x%02xu'%v for v in word.to_bytes(n,'little')))
        dispatch+='static const NdsStaticValidation u%d = {0x%08xu, %du, 0};\n'%(i,pc,n)
    return body,dispatch

def fixture(root):
    root=root.resolve();out=root/'new';old_out=root/'old';source=root/'upstream';bootstrap=root/'bootstrap';checkpoint=root/'checkpoint'
    observations=authored_rows();pc=observations[0]['before']['cpu'][0]['pc'];base=0x02000000
    from test_exmem_proposal import RAW
    image=bytearray(pc-base+36);image[pc-base:pc-base+36]=RAW;image[pc-base-4:pc-base]=(0xe1a00000).to_bytes(4,'little')
    for i in range(3):image[0x200+i*4:0x204+i*4]=(0xe1a00000).to_bytes(4,'little')
    image_path=root/'main-image-private.bin';inputs={str(image_path):save(image_path,bytes(image))}
    for name in ('native_arm9_init.c','native_arm9_init_dispatch.c','abi_globals.inc'):
        p=bootstrap/name;inputs[str(p)]=save(p,'/* authored placeholder; never compiled */\n')
    p=bootstrap/'probe_config.h';inputs[str(p)]=save(p,'#define INIT_REGION_COUNT 11u\n')
    p=checkpoint/'native_sync_cases.c';inputs[str(p)]=save(p,'/* authored legacy data */\n')
    header=source/'recompiler/armv4t/runtime_arm.h';headers={str(header):save(header,'extern unsigned g_cpu[2];\n')}
    translator=source/'recompiler/build-ivalice/nds_recompile.exe';translator_sha=save(translator,b'authored tool identity; never launched')
    specs=[{'name':'authored_arm9','cpu':0},{'name':'authored_arm7_a','cpu':1},{'name':'authored_arm7_b','cpu':1},{'name':'authored_arm7_c','cpu':1}]
    old_words={'0':[[pc-4,[0xe1a00000,0]]],'1':[[base+0x200+i*4,[0xe1a00000,0]] for i in range(3)]}
    old_bank_files={};old_groups={}
    for spec in specs:
        name=spec['name'];c=spec['cpu'];words={pc-4:(0xe1a00000,0)} if not c else {base+0x200+(ord(name[-1])-ord('a'))*4:(0xe1a00000,0)}
        old_groups[name]=(c,words);body,dispatch=generated(words)
        values={'.bin':bytes(image),'.toml':config(name,c,base,words),'.c':body,'_dispatch.c':dispatch,'.h':'/* authored */\n',
                '_identity.c':'#include "runtime_arm.h"\nunsigned %s_static_cpu(void){return NDS_STATIC_CPU;}\n'%name,'-translation-private.log':'authored generation log\n'}
        for suffix,value in values.items():old_bank_files[name+suffix]=save(old_out/'banks'/(name+suffix),value)
    schedules=[];protocol=[];setup=[]
    for c in (0,1):
        for first in (0,1):
            for q in (1,2,4):
                r=next(r for r in observations if (r['case'],r['first'],r['quantum'],r['exmem_fixture'])==(c,first,q,'A'))
                schedules.append({'case':c,'first':first,'quantum':q,'start_accounting':r['post_sync_origin']})
                protocol.append({'case':c,'first':first,'quantum':q,'retired':[[0,0]]*2040,'events':[]})
                setup.append({'case':c,'first':first,'quantum':q,'retired':[[0,0]]*300})
    old_data={'inputs':inputs,'post_sync_proposal':{'schedules':schedules},'protocol_reports':protocol,'setup_reports':setup,
              'prefix_counts':[4,4],'site':base+0x200,'site_sha256':'1'*64,'duration':1024,'limit':1024,'original_execution':False}
    old_files={'expectations-private.json':save(old_out/'expectations-private.json',old_data)}
    old_plan={'banks':specs,'words':old_words,'edges':{'0':[[pc-4,pc]],'1':[]},'extra':{'0':{str(pc):[int.from_bytes(RAW[:4],'little'),0]},'1':{}},
              'files':old_bank_files,'expectations_sha256':old_files['expectations-private.json'],'identity':{'0':'0'*64,'1':'1'*64}}
    old_files['banks-plan-private.json']=save(old_out/'banks-plan-private.json',old_plan)
    for name in ('native_delay_cases.c','native_protocol_cases.c','native_post_sync_cases.c','bootstrap_namespace.h','native-delay-experiment-private.json'):
        old_files[name]=save(old_out/name,'/* authored retained placeholder */\n')
    old_manifest={'schema':1,'bootstrap':str(bootstrap),'checkpoint':str(checkpoint),'legacy_cases':str(checkpoint/'native_sync_cases.c'),
       'banks':str(old_out/'banks'),'bank_specs':specs,'bank_files':old_bank_files,'files':old_files,'inputs':inputs,'upstream_headers':headers}
    old_manifest_path=old_out/'native-post-sync-experiment-private.json';old_manifest_sha=save(old_manifest_path,old_manifest)
    ready={'schedules':observations,'captured_inputs':{str(old_manifest_path):{'sha256':old_manifest_sha,'kind':'private'}}}
    ready_path=root/'approved-authored-readiness.json';approved_sha=save(ready_path,ready)
    data=deepcopy(old_data);data.update(native_exmem_sources=prep.SNAPSHOT,native_exmem_scope=prep.SCOPE,
        native_exmem_readiness=str(ready_path),native_exmem_readiness_sha256=approved_sha,native_exmem_rows=observations,
        native_exmem_old_manifest=old_manifest,native_exmem_old_experiment=str(old_out),native_exmem_upstream=str(source),
        native_exmem_bootstrap_regions=11,reference_sources=prep.SNAPSHOT['python']['sources'],reference_provenance={'schema':1,'roots':list(prep.ROOTS)},
        public_sources=prep.SNAPSHOT['support'],inputs=prep.old_inputs(old_manifest,old_out,old_data,ready_path,approved_sha))
    files={'expectations-private.json':save(out/'expectations-private.json',data)}
    words=deepcopy(old_words);catalog=dict(words['0'])
    for i in range(8):catalog[pc+4*i]=[int.from_bytes(RAW[4*i:4*i+4],'little'),0]
    words['0']=[[p,v] for p,v in sorted(catalog.items())]
    extra={'0':{str(pc+32):[int.from_bytes(RAW[32:],'little'),0]},'1':{}};edges={'0':[[pc-4,pc]]+[[pc+i*4,pc+i*4+4] for i in range(8)],'1':[]}
    bank_files={}
    for spec in specs:
        name=spec['name'];c=spec['cpu'];selected=dict((p,tuple(v)) for p,v in words[str(c)]) if not c else old_groups[name][1]
        body,dispatch=generated(selected)
        values={'.bin':bytes(image),'.toml':config(name,c,base,selected),'.c':body,'_dispatch.c':dispatch,'.h':'/* authored */\n',
                '_identity.c':'#include "runtime_arm.h"\nunsigned %s_static_cpu(void){return NDS_STATIC_CPU;}\n'%name,'-translation-private.log':'authored generation log\n'}
        for suffix,value in values.items():bank_files[name+suffix]=save(out/'banks'/(name+suffix),value)
    plan={'banks':specs,'words':words,'extra':extra,'edges':edges,'files':bank_files,'expectations_sha256':files['expectations-private.json'],
          'generator':{'path':str(translator),'sha256':translator_sha,'upstream':prep.UPSTREAM_COMMIT},
          'identity':{c:hashlib.sha256(json.dumps(v,separators=(',',':')).encode()).hexdigest() for c,v in words.items()},'site':old_data['site'],'site_sha256':old_data['site_sha256']}
    files['banks-plan-private.json']=save(out/'banks-plan-private.json',plan)
    for n in driver.FILES-{'expectations-private.json','banks-plan-private.json'}:files[n]=save(out/n,'/* authored cases; never original */\n')
    m={'schema':1,'profile':'native-exmem-48-v1','scope':prep.SCOPE,'source_snapshot':prep.SNAPSHOT,'approved_readiness_sha256':approved_sha,
       'bootstrap':str(bootstrap),'checkpoint':str(checkpoint),'legacy_cases':str(checkpoint/'native_sync_cases.c'),'banks':str(out/'banks'),
       'bank_specs':specs,'bank_files':bank_files,'inputs':data['inputs'],'upstream_headers':headers,'files':files,'original_execution':False}
    mh=save(out/'native-exmem-experiment-private.json',m)
    exe=out/'cmake-build/Release/native_exmem_test.exe';eh=save(exe,b'authored executable identity placeholder; never launched')
    cache=''.join('IVALICE_PRIVATE_%s_DIR:PATH=%s\n'%(n,out.as_posix() if n=='EXMEM' else '') for n in driver.PRIVATE_OPTIONS)
    ch=save(out/'cmake-build/CMakeCache.txt',cache.replace('\n','\r\n'))
    save(out/'cmake-build/authored-cpu-fixture/abi_globals.inc',abi_globals(header.read_text()))
    build={'schema':1,'manifest_sha256':mh,'source_snapshot':prep.SNAPSHOT,'configure_exit':0,'build_exit':0,'target':'native_exmem_test','jobs':2,
           'executable_sha256':eh,'cache_sha256':ch,'configure_log_sha256':save(out/'configure-private.log','authored config\n'),
           'build_log_sha256':save(out/'build-private.log','authored build\n')}
    save(out/'build-record-private.json',build)
    args=SimpleNamespace(private_root=root,source=source,experiment=out,run=False,freeze=False,reviewed_admission_sha256=None)
    return args,approved_sha,translator_sha,data

def transcript(data):
    lines=[]
    for c in (0,1):
        lines.append('NATIVE_DELAY_CASE_PASS case=%d first=0 quantum=1 continued_steps=300'%c)
        for first in (0,1):
            for q in (1,2,4):
                lines.append('NATIVE_PROTOCOL_CASE_PASS case=%d first=%d quantum=%d steps=2040 events=4'%(c,first,q))
                for f in range(4):
                    r=next(r for r in data['native_exmem_rows'] if (r['case'],r['first'],r['quantum'],r['exmem_fixture'])==(c,first,q,'ABCD'[f]))
                    lines.append('NATIVE_EXMEM_OLD_CHECKPOINT_PASS case=%d first=%d quantum=%d fixture=%d steps=141 history=6 now=1143 deadline=%d pending=1'%(c,first,q,f,r['before']['pending']['deadline']))
                    lines.append('NATIVE_EXMEM_CASE_PASS case=%d first=%d quantum=%d fixture=%d steps=149 cpu0=128 cpu1=21 io=4 history=10 now=1151 deadline=%d pending=1'%(c,first,q,f,r['after']['pending']['deadline']))
        lines.append('NATIVE_SYNC_CASE_PASS case=%d order=0 peer_steps=21 host_steps=11'%c)
    lines+=['POST_INIT_PASS pending_frames=3 '*data['native_exmem_bootstrap_regions']+'NATIVE_INIT_PASS LOADER_CONNECTED_PASS cases=2 checked_memory=1 strict_returns=1 compact_checkpoints=1 interpreter_linked=0',driver.FINAL]
    return '\n'.join(lines)+'\n'

def rebind(args,mutate):
    out=args.experiment;m=json.loads((out/'native-exmem-experiment-private.json').read_bytes())
    data=json.loads((out/'expectations-private.json').read_bytes());plan=json.loads((out/'banks-plan-private.json').read_bytes())
    mutate(m,data,plan)
    m['files']['expectations-private.json']=save(out/'expectations-private.json',data);plan['expectations_sha256']=m['files']['expectations-private.json']
    m['files']['banks-plan-private.json']=save(out/'banks-plan-private.json',plan)
    build=json.loads((out/'build-record-private.json').read_bytes());build['manifest_sha256']=save(out/'native-exmem-experiment-private.json',m)
    save(out/'build-record-private.json',build)

class NativeExmemTests(unittest.TestCase):
    def verified(self,args,pin,tool):
        with patch('subprocess.run',side_effect=AssertionError('verification must never launch')):
            return driver.verify(args,pin,tool)
    def test_real_entry_complete_and_default_never_launches(self):
        with TemporaryDirectory() as d:
            a,p,t,data=fixture(Path(d));exe,checked,mh,result=self.verified(a,p,t)
            self.assertIn(str(exe),checked);self.assertEqual(result['native_exmem_rows'],json.loads(json.dumps(data['native_exmem_rows'])))
            with patch('subprocess.run') as process,patch('builtins.print'):driver.run(a,p,t)
            process.assert_not_called();self.assertFalse((a.experiment/'execution-seal-private.json').exists())
            with self.assertRaises(ValueError):driver.verify(a) # Authored trust pin cannot select production approval.
    def test_real_entry_required_identity_and_scope_controls(self):
        kinds=('missing_case','missing_input','extra_private','changed_bound','bool_bound','unknown_bank','extra_word','wrong_mode','changed_observation','wrong_header','missing_generator','wrong_cpu')
        for kind in kinds:
            with self.subTest(kind=kind),TemporaryDirectory() as d:
                a,p,t,_=fixture(Path(d))
                def mutate(m,data,plan):
                    if kind=='missing_case':m['files'].pop('native_exmem_cases.c')
                    if kind=='missing_input':m['inputs'].pop(next(iter(m['inputs'])))
                    if kind=='extra_private':m['inputs'][str(a.private_root/'unrelated.txt')]='0'*64
                    if kind=='changed_bound':m['scope']=deepcopy(m['scope']);m['scope']['origin_limit']=8192
                    if kind=='bool_bound':m['scope']=deepcopy(m['scope']);m['scope']['new_requests_after141']=False
                    if kind=='unknown_bank':m['bank_specs']=m['bank_specs'][:-1]
                    if kind=='extra_word':plan['words']['0'].append([0x2008000,[0xe1a00000,0]])
                    if kind=='wrong_mode':plan['words']['0'][0][1][1]=1
                    if kind=='changed_observation':data['native_exmem_rows'][0]['after']['cpu'][0]['registers'][1]^=1
                    if kind=='wrong_header':m['upstream_headers']={}
                    if kind=='missing_generator':plan.pop('generator')
                    if kind=='wrong_cpu':m['bank_specs']=deepcopy(m['bank_specs']);m['bank_specs'][0]['cpu']=1
                rebind(a,mutate)
                with self.assertRaises((ValueError,KeyError)):self.verified(a,p,t)
    def test_outcome_exact_matrices_payloads_and_typed_flags(self):
        data={'native_exmem_rows':authored_rows(),'native_exmem_bootstrap_regions':1,'prefix_counts':[4,4],
          'protocol_reports':[{'case':c,'first':f,'quantum':q,'retired':[[0,0]]*2040,'events':[]} for c in (0,1) for f in (0,1) for q in (1,2,4)],
          'setup_reports':[{'case':c,'first':0,'quantum':1,'retired':[[0,0]]*300} for c in (0,1)],
          'post_sync_proposal':{'schedules':[{'case':c,'first':f,'quantum':q,'start_accounting':{'cpu_steps':[11,21]}} for c in (0,1) for f in (0,1) for q in (1,2,4)]}}
        good=transcript(data);self.assertTrue(driver.successful(good,0,False,True,data))
        variants=[good.replace('io=4','io=3',1),good.replace('steps=149','steps=150',1),good.replace('pending=1','pending=0',1),
          good.replace('now=1151','now=1152',1),good.replace('cpu1=21','cpu1=22',1),good.replace('fixture=0','fixture=1',1),
          '\n'.join(good.splitlines()[1:]),good+'unexpected\n',good.replace(driver.FINAL,driver.FINAL+'\n'+driver.FINAL)]
        for value in variants:self.assertFalse(driver.successful(value,0,False,True,data))
        for code,timeout,unchanged in ((False,False,True),(0,0,True),(0,False,1),(0,True,True),(2,False,True),(None,True,True)):
            self.assertFalse(driver.successful(good,code,timeout,unchanged,data))
    def test_freeze_is_explicit_and_run_requires_reviewed_identity(self):
        with TemporaryDirectory() as d:
            a,p,t,_=fixture(Path(d));a.freeze=True
            with patch('subprocess.run') as process,patch('builtins.print'):driver.run(a,p,t)
            process.assert_not_called();f=a.experiment/'admission-frozen-private.json';before=f.read_bytes()
            with self.assertRaisesRegex(ValueError,'already'):driver.run(a,p,t)
            self.assertEqual(f.read_bytes(),before);a.freeze=False;a.run=True
            with patch('subprocess.run') as process:
                with self.assertRaisesRegex(ValueError,'reviewed'):driver.run(a,p,t)
            process.assert_not_called();self.assertFalse((a.experiment/'execution-seal-private.json').exists())
    def test_generated_byte_mode_and_unsupported_controls(self):
        words={0x2000000:(0xe1a00000,0)};body,dispatch=generated(words);prep.generated_bank(body,dispatch,words)
        text=config('authored',0,0x2000000,words)
        self.assertEqual(prep.bank_config(text.encode()),prep.bank_config(text.replace('\n','\r\n').encode()))
        for bad in (text+text,text.replace('size=4','size=8'),text.replace('load_address=33554432','load_address=bad')):
            with self.assertRaises(ValueError):prep.bank_config(bad.encode())
        for b,d in ((body.replace(' A ',' T '),dispatch),(body,dispatch.replace('0x00u','0x01u',1)),(body+'runtime_unimplemented_op("bad",0);',dispatch),(body+body,dispatch)):
            with self.assertRaises(ValueError):prep.generated_bank(b,d,words)
    def test_single_mock_attempt_and_saved_result_controls(self):
        with TemporaryDirectory() as d:
            a,p,t,_=fixture(Path(d));verified=self.verified(a,p,t)
            # Real admission is verified above. Reuse its immutable observation
            # for driver-only controls; the dummy .exe is never launched.
            with patch.object(driver,'verify',return_value=verified),patch('builtins.print'):
                a.freeze=True;driver.run(a,p,t);a.freeze=False;a.run=True
                a.reviewed_admission_sha256=hashlib.sha256((a.experiment/'admission-frozen-private.json').read_bytes()).hexdigest()
                def pretend(command,**kw):
                    self.assertEqual(command,[str(verified[0])]);self.assertEqual(kw['timeout'],40)
                    kw['stdout'].write(transcript(verified[3]).encode());return SimpleNamespace(returncode=0)
                with patch('subprocess.run',side_effect=pretend) as process:driver.run(a,p,t)
                self.assertEqual(process.call_count,1)
                with patch('subprocess.run',side_effect=AssertionError('no retry')):
                    with self.assertRaisesRegex(ValueError,'already'):driver.run(a,p,t)
                a.run=False
                with patch('subprocess.run',side_effect=AssertionError('saved review cannot launch')):driver.run(a,p,t)
                path=a.experiment/'execution-result-private.json';raw=path.read_bytes();good=json.loads(raw)
                for field,value in (('exit_code',False),('timed_out',0),('inputs_unchanged',1),('native_verified',1),
                                    ('admission_unchanged',1),('process_started',1),
                                    ('scope',{}),('checked',{}),('interpreter_linked',True),('game_booted',True)):
                    bad=deepcopy(good);bad[field]=value;save(path,bad)
                    with self.subTest(field=field),self.assertRaises(ValueError):driver.run(a,p,t)
                path.write_bytes(raw)
                log=a.experiment/'native-execution-private.log';log.write_text(transcript(verified[3]).replace('io=4','io=9',1))
                bad=deepcopy(good);bad['execution_log_sha256']=hashlib.sha256(log.read_bytes()).hexdigest();save(path,bad)
                with self.assertRaises(ValueError):driver.run(a,p,t)
    def test_scope_link_and_replacement_fail_before_read(self):
        with TemporaryDirectory() as d:
            reads=prep.Reads(prep.REPO.parent,Path(d)/'upstream')
            with patch.object(Path,'read_bytes',side_effect=AssertionError('out-of-scope read')):
                with self.assertRaises(ValueError):prep.read_input(reads,prep.REPO/'dummy-private.json')
                with self.assertRaises(ValueError):prep.read_input(reads,Path(d)/'unrelated.exe',kind='tool')
            p=Path(d)/'canonical'
            with patch.object(Path,'resolve',return_value=Path(d)/'different'):
                with self.assertRaises(ValueError):prep.strict_path(p)
            with patch.object(prep,'source_snapshot',return_value={}):
                with self.assertRaisesRegex(ValueError,'changed'):prep.stable()
    def test_reviewed_admission_changed_by_mock_process_retains_failure(self):
        for mutation in ('space','deleted','noncanonical'):
          with self.subTest(mutation=mutation),TemporaryDirectory() as d:
            a,p,t,_=fixture(Path(d));verified=self.verified(a,p,t)
            with patch.object(driver,'verify',return_value=verified),patch('builtins.print'):
                a.freeze=True;driver.run(a,p,t);a.freeze=False;a.run=True
                admission=a.experiment/'admission-frozen-private.json';raw=admission.read_bytes()
                a.reviewed_admission_sha256=hashlib.sha256(raw).hexdigest()
                good=transcript(verified[3]);self.assertTrue(driver.successful(good,0,False,True,verified[3]))
                after=False;original_path=driver.strict_path
                def checked_path(path):
                    if after and Path(path)==admission and mutation=='noncanonical':raise ValueError('simulated noncanonical admission')
                    return original_path(path)
                def pretend(command,**kw):
                    nonlocal after
                    self.assertEqual(command,[str(verified[0])]);self.assertEqual(kw['timeout'],40)
                    kw['stdout'].write(good.encode());after=True
                    if mutation=='space':admission.write_bytes(raw+b' ')
                    if mutation=='deleted':admission.unlink()
                    return SimpleNamespace(returncode=0)
                with patch.object(driver,'strict_path',side_effect=checked_path),patch('subprocess.run',side_effect=pretend) as process:
                    with self.assertRaises(SystemExit) as stopped:driver.run(a,p,t)
                self.assertEqual(stopped.exception.code,1);self.assertEqual(process.call_count,1)
                result_path=a.experiment/'execution-result-private.json';result_raw=result_path.read_bytes();result=json.loads(result_raw)
                self.assertIs(result['native_verified'],False);self.assertIs(result['inputs_unchanged'],False)
                self.assertIs(result['admission_unchanged'],False);self.assertIs(result['process_started'],True)
                self.assertEqual(result['exit_code'],0);self.assertIs(result['timed_out'],False)
                self.assertEqual(result['reviewed_admission_sha256'],a.reviewed_admission_sha256)
                self.assertEqual((a.experiment/'native-execution-private.log').read_bytes(),good.encode())
                self.assertTrue(driver.unchanged(verified[1])) # Only admission stability caused this rejection.
                a.run=False
                with patch('subprocess.run',side_effect=AssertionError('saved failure cannot launch')):
                    with self.assertRaises((ValueError,OSError)):driver.run(a,p,t)
                    admission.write_bytes(raw) # Restoring bytes cannot turn a recorded failure into success.
                    with self.assertRaises(ValueError):driver.run(a,p,t)
                    a.run=True
                    with self.assertRaisesRegex(ValueError,'already'):driver.run(a,p,t)
                self.assertEqual(result_path.read_bytes(),result_raw)
    def test_admission_change_before_launch_and_same_buffer_parse(self):
        for phase in ('read','parse','seal'):
          with self.subTest(phase=phase),TemporaryDirectory() as d:
            a,p,t,_=fixture(Path(d));verified=self.verified(a,p,t)
            with patch.object(driver,'verify',return_value=verified),patch('builtins.print'):
                a.freeze=True;driver.run(a,p,t);a.freeze=False;a.run=True
                admission=a.experiment/'admission-frozen-private.json';raw=admission.read_bytes()
                a.reviewed_admission_sha256=hashlib.sha256(raw).hexdigest();read_buffers=[];parse_buffers=[]
                original_read=driver.read_input;original_decode=driver.decode;original_create=driver.create_json
                def observed_read(reads,path,h=None,kind='private'):
                    value=original_read(reads,path,h,kind)
                    if Path(path)==admission:
                        self.assertEqual(h,a.reviewed_admission_sha256);read_buffers.append(value)
                        if phase=='read':admission.write_bytes(raw+b' ')
                    return value
                def parse(value):
                    parse_buffers.append(value);answer=original_decode(value)
                    if phase=='parse':admission.write_bytes(raw+b' ')
                    return answer
                def create(path,record):
                    original_create(path,record)
                    if Path(path).name=='execution-seal-private.json' and phase=='seal':admission.write_bytes(raw+b' ')
                with patch.object(driver,'read_input',side_effect=observed_read),patch.object(driver,'decode',side_effect=parse),patch.object(driver,'create_json',side_effect=create),patch('subprocess.run') as process:
                    if phase=='seal':
                        with self.assertRaises(SystemExit):driver.run(a,p,t)
                    else:
                        with self.assertRaisesRegex(ValueError,'pre-entry'):driver.run(a,p,t)
                process.assert_not_called();self.assertEqual(read_buffers,[raw]);self.assertEqual(parse_buffers,[raw])
                seal=a.experiment/'execution-seal-private.json';result=a.experiment/'execution-result-private.json'
                if phase=='seal':
                    value=json.loads(result.read_bytes());self.assertIs(value['process_started'],False)
                    self.assertIsNone(value['exit_code']);self.assertIs(value['timed_out'],False)
                    for key in ('native_verified','inputs_unchanged','admission_unchanged'):self.assertIs(value[key],False)
                    self.assertEqual((a.experiment/'native-execution-private.log').read_bytes(),b'')
                else:self.assertFalse(seal.exists());self.assertFalse(result.exists())
    def test_mock_timeout_and_launch_failure_are_retained(self):
        import subprocess
        for failure in (subprocess.TimeoutExpired('authored',40),OSError('authored launch failure')):
          with self.subTest(failure=type(failure).__name__),TemporaryDirectory() as d:
            a,p,t,_=fixture(Path(d));verified=self.verified(a,p,t)
            with patch.object(driver,'verify',return_value=verified),patch('builtins.print'):
                a.freeze=True;driver.run(a,p,t);a.freeze=False;a.run=True
                admission=a.experiment/'admission-frozen-private.json';a.reviewed_admission_sha256=hashlib.sha256(admission.read_bytes()).hexdigest()
                with patch('subprocess.run',side_effect=failure) as process:
                    with self.assertRaises(SystemExit):driver.run(a,p,t)
                self.assertEqual(process.call_count,1);result=json.loads((a.experiment/'execution-result-private.json').read_bytes())
                timeout=isinstance(failure,subprocess.TimeoutExpired)
                self.assertIs(result['timed_out'],timeout);self.assertIs(result['process_started'],timeout)
                self.assertIs(result['native_verified'],False);self.assertIsNone(result['exit_code'])
                self.assertIs(result['admission_unchanged'],True);self.assertIs(result['inputs_unchanged'],True)
    def test_readiness_old_source_binding_is_exact_and_narrow(self):
        with TemporaryDirectory() as d:
            root=Path(d).resolve();reads=prep.Reads(root,root/'upstream');archive=root/'archive'
            h=save(archive/'CMakeLists.txt','authored historical source; not executed')
            item={'sha256':h,'kind':'public'}
            raw=prep.readiness_input(reads,prep.REPO/'CMakeLists.txt',item,archive,{'CMakeLists.txt':h})
            self.assertEqual(hashlib.sha256(raw).hexdigest(),h)
            with self.assertRaises(ValueError):prep.readiness_input(reads,prep.REPO/'CMakeLists.txt',item,archive,{'CMakeLists.txt':'0'*64})
            with self.assertRaises(ValueError):prep.readiness_input(reads,prep.REPO/'CMakePresets.json',item,archive,{'CMakePresets.json':h})
            (archive/'CMakeLists.txt').write_text('changed')
            with self.assertRaises(ValueError):prep.readiness_input(reads,prep.REPO/'CMakeLists.txt',item,archive,{'CMakeLists.txt':h})
    def test_serializer_and_model_scope_controls(self):
        from test_exmem_proposal import WORDS
        rows=authored_rows();text=prep.emit_observations(rows,WORDS[:8]);self.assertIn('ivn_exmem_observation_count=48',text)
        for kind in ('missing','duplicate','cartridge','following','bounds'):
            bad=deepcopy(rows)
            if kind=='missing':bad.pop()
            if kind=='duplicate':bad[-1]=bad[0]
            if kind=='cartridge':bad[0]['parameters']['cartridge_idle']=0
            if kind=='following':bad[0]['following_call_executed']=True
            if kind=='bounds':bad[0]['limits']['process_timeout_seconds']=80
            with self.assertRaises(ValueError):prep.emit_observations(bad,WORDS[:8])

if __name__=='__main__':unittest.main()
