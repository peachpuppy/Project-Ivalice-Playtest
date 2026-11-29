"""Authored Decision B metadata/process controls. Dummy images never execute.

Only the pinned-private-candidate boundary is replaced by authored authority;
real manifest/build/admission/entry/result validators execute below that boundary.
"""
from copy import deepcopy
import io
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
import xml.etree.ElementTree as ET
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_record_clear_run as prep
import run_native_record_clear as driver
import test_record_clear_preparation as metadata_fixture
from test_native_exmem import authored_rows,transcript,save

MSBUILD_NS='{http://schemas.microsoft.com/developer/msbuild/2003}'


def authored_compiler_project(includes,manifest_hash):
    root=ET.Element(MSBUILD_NS+'Project',DefaultTargets='Build',ToolsVersion='18.0')
    for name in ('Microsoft.Cpp.Default.props','Microsoft.Cpp.props'):
        ET.SubElement(root,MSBUILD_NS+'Import',Project='$(VCTargetsPath)\\'+name)
    ET.SubElement(root,MSBUILD_NS+'ImportGroup',Label='ExtensionSettings')
    properties=ET.SubElement(root,MSBUILD_NS+'ImportGroup',Label='PropertySheets')
    ET.SubElement(properties,MSBUILD_NS+'Import',Project='$(UserRootDir)\\Microsoft.Cpp.$(Platform).user.props',
        Condition="exists('$(UserRootDir)\\Microsoft.Cpp.$(Platform).user.props')",Label='LocalAppDataPlatform')
    for configuration in ('Debug','Release','MinSizeRel','RelWithDebInfo'):
        group=ET.SubElement(root,MSBUILD_NS+'ItemDefinitionGroup',Condition="'$(Configuration)|$(Platform)'=='%s|x64'"%configuration)
        compiler=ET.SubElement(group,MSBUILD_NS+'ClCompile')
        ET.SubElement(compiler,MSBUILD_NS+'PrecompiledHeader').text='NotUsing'
        definitions=['%(PreprocessorDefinitions)','WIN32','_WINDOWS']
        if configuration!='Debug':definitions.append('NDEBUG')
        definitions+=['IVNC_APPROVED_RUN=1','IVNC_ENTRY_TOKEN="'+manifest_hash+'"','CMAKE_INTDIR="'+configuration+'"']
        ET.SubElement(compiler,MSBUILD_NS+'PreprocessorDefinitions').text=';'.join(definitions)
    files=ET.SubElement(root,MSBUILD_NS+'ItemGroup')
    for path in includes:ET.SubElement(files,MSBUILD_NS+'ClCompile',Include=path)
    ET.SubElement(root,MSBUILD_NS+'Import',Project='$(VCTargetsPath)\\Microsoft.Cpp.targets')
    ET.SubElement(root,MSBUILD_NS+'ImportGroup',Label='ExtensionTargets')
    return ET.tostring(root,encoding='utf-8')


def authored_expectations():
    return {'native_exmem_rows':authored_rows(),'native_exmem_bootstrap_regions':1,'prefix_counts':[4,4],
        'protocol_reports':[{'case':c,'first':f,'quantum':q,'retired':[[0,0]]*2040,'events':[]} for c in (0,1) for f in (0,1) for q in (1,2,4)],
        'setup_reports':[{'case':c,'first':0,'quantum':1,'retired':[[0,0]]*300} for c in (0,1)],
        'post_sync_proposal':{'schedules':[{'case':c,'first':f,'quantum':q,'start_accounting':{'cpu_steps':[11,21]}} for c in (0,1) for f in (0,1) for q in (1,2,4)]}}


def clear_transcript(approved):
    profiles={tuple(p['key'][:3])+('ABCD'.index(p['key'][3]),):p for p in approved['profiles']};lines=[]
    for line in transcript(approved['expected']).splitlines():
        if line==driver.PREDECESSOR_FINAL:lines.append(driver.FINAL);continue
        lines.append(line)
        if not line.startswith('NATIVE_EXMEM_CASE_PASS '):continue
        key=tuple(map(int,re.search(r'case=(\d+) first=(\d+) quantum=(\d+) fixture=(\d+)',line).groups()));e=profiles[key]['entry']
        lines.append('NATIVE_CLEAR_ENTRY_PASS case=%d first=%d quantum=%d fixture=%d old=149 history=%d now=%d deadline=%d pending=1'%(
            *key,e['whole_history_events'],e['now'],e['pending']['deadline']))
        lines.append('NATIVE_CLEAR_CASE_PASS case=%d first=%d quantum=%d fixture=%d retired=39 data=16 events=7 history=%d now=%d deadline=%d cpu0_steps=%d cpu1_steps=%d witness=full pending=1'%(
            *key,e['whole_history_events']+7,e['now']+39,e['pending']['deadline'],e['cpu_steps'][0]+39,e['cpu_steps'][1]))
    return ('\n'.join(lines)+'\n').encode()


def fixture(directory):
    root=Path(directory).resolve();private=root/'private';private.mkdir();candidate=private/'candidate';candidate.mkdir()
    old,source,ignored=metadata_fixture.PreparationChecks().fixture(candidate)
    source={'python':{'schema':1,'roots':['tools/run_native_record_clear.py'],
        'sources':{'tools/run_native_record_clear.py':prep.sha((prep.REPO/'tools/run_native_record_clear.py').read_bytes())}},
        'support':{'tests/native_record_clear_harness.c':prep.sha((prep.REPO/'tests/native_record_clear_harness.c').read_bytes())}}
    old.update(source_snapshot=source,source_hashes={**source['python']['sources'],**source['support']})
    upstream=root/'upstream';header=upstream/'recompiler/armv4t/runtime_arm.h';header.parent.mkdir(parents=True)
    header_sha=save(header,'extern unsigned g_cpu[2];\n')
    predecessor={'bootstrap':old['bootstrap'],'legacy_cases':old['legacy_cases'],'upstream_headers':{str(header):header_sha}}
    approved={'manifest':old,'predecessor':predecessor,'candidate':candidate,
        'catalog':{'groups':{'authored':{'cpu':0}}},'authority_inputs':deepcopy(old['inputs'])}
    expected=authored_expectations();approved['expected']=expected
    approved['profiles']=[{'key':[r['case'],r['first'],r['quantum'],r['exmem_fixture']],'entry':r['after']} for r in expected['native_exmem_rows']]
    ids={**old['inputs'],str(header):header_sha}
    def boundary(args):
        reads=prep.prepared.Reads(private,upstream)
        for name,digest in ids.items():prep.read_bound(reads,name,digest)
        return reads,approved
    args=SimpleNamespace(private_root=private,source=upstream,experiment=private/'experiment',
        cmake=Path('/installed/cmake.exe'),freeze=False,run=False,reviewed_admission_sha256=None)
    with patch.object(prep,'load_candidate',side_effect=boundary),patch.object(prep,'SNAPSHOT',source),patch.object(prep,'stable'),patch('builtins.print'):
        prep.prepare(args)
        reads,out,model,record,authority=prep.verify_files(args)
        directory=out/'cmake-build';directory.mkdir()
        cache='IVALICE_RECORD_CLEAR_ENABLE_RUN:BOOL=ON\n'
        for option in ('SYNC','DELAY','PROTOCOL','POST_SYNC','EXMEM','LEAF','MEMORY','PAIR','INIT','RECORD_CLEAR'):
            cache+='IVALICE_PRIVATE_%s_DIR:PATH=%s\n'%(option,out.as_posix() if option=='RECORD_CLEAR' else '')
        save(directory/'CMakeCache.txt',cache)
        mh=prep.sha((out/prep.MANIFEST_NAME).read_bytes())
        consumed=set(authority['compiled_inputs'])|{str((prep.REPO/n).resolve()) for n in ('tests/native_record_clear_harness.c','tests/arm9_init_harness.c')}
        consumed|={str((out/n).resolve()) for n in ('native_delay_cases.c','native_protocol_cases.c','native_post_sync_cases.c','native_exmem_cases.c','native_record_clear_cases.c')}
        consumed|={str((out/'banks'/('authored'+s)).resolve()) for s in ('.c','_dispatch.c','_identity.c')}
        for name in ('native_record_clear_test','sync_bootstrap_bank','sync_authored'):
            save(directory/(name+'.vcxproj'),authored_compiler_project(sorted(consumed) if name=='native_record_clear_test' else [],mh))
        image=bytearray(144);image[:2]=b'MZ';struct.pack_into('<I',image,0x3c,128);image[128:134]=b'PE\0\0\x64\x86'
        save(directory/'Release/native_record_clear_test.exe',image)
        save(directory/'authored-cpu-fixture/abi_globals.inc',prep.abi_globals(header.read_text()))
        save(out/'configure-private.log','authored configure, no process');save(out/'build-private.log','authored build, no process')
        exe,projects,sources,abi,abi_sha=prep.build_checks(reads,out,model,record,authority)
        build={'schema':1,'profile':prep.PROFILE,'source_snapshot':source,'manifest_sha256':mh,'executable':str(exe),
            'executable_sha256':prep.sha(exe.read_bytes()),'cache_sha256':prep.sha((directory/'CMakeCache.txt').read_bytes()),
            'configure_log_sha256':prep.sha((out/'configure-private.log').read_bytes()),'build_log_sha256':prep.sha((out/'build-private.log').read_bytes()),
            'configure_exit':0,'build_exit':0,'jobs':2,'run_gate':'enabled','original_execution':False,
            'projects':projects,'compiled_sources':sources,'abi_include':str(abi),'abi_sha256':abi_sha}
        save(out/'build-record-private.json',build)
    return args,approved,source,boundary


class NativeRecordClearTests(unittest.TestCase):
    def scope(self,source,boundary):
        from contextlib import ExitStack
        stack=ExitStack();stack.enter_context(patch.object(prep,'load_candidate',side_effect=boundary))
        stack.enter_context(patch.object(prep,'SNAPSHOT',source));stack.enter_context(patch.object(prep,'stable'))
        stack.enter_context(patch('builtins.print'));return stack

    def freeze(self,args):
        args.freeze=True;driver.run(args);args.freeze=False
        path=args.experiment/'admission-frozen-private.json';args.reviewed_admission_sha256=prep.sha(path.read_bytes())

    def test_real_verification_default_and_freeze_never_launch(self):
        with TemporaryDirectory() as directory:
            args,approved,source,boundary=fixture(directory)
            with self.scope(source,boundary),patch.object(driver.subprocess,'run',side_effect=AssertionError('no launch')):
                exe,checked,mh,model=prep.verify(args);self.assertIn(str(exe),checked)
                driver.run(args);self.freeze(args)
                with self.assertRaisesRegex(ValueError,'already frozen'):self.freeze(args)
                self.assertFalse((args.experiment/'execution-seal-private.json').exists())

    def test_real_manifest_and_identity_corruptions_before_tools(self):
        with TemporaryDirectory() as directory:
            args,approved,source,boundary=fixture(directory);path=args.experiment/prep.MANIFEST_NAME;raw=path.read_bytes();good=json.loads(raw)
            changes=[('banks',str(args.private_root/'redirect')),('bootstrap',str(args.private_root/'redirect')),
                ('legacy_cases',str(args.private_root/'redirect.c')),('bank_specs',[]),('bank_specs',[{'name':'authored','cpu':1}]),
                ('bank_specs',[{'name':'other','cpu':0}]),('bank_specs',[{'name':'authored','cpu':False}]),
                ('inputs',{}),('source_hashes',{}),('decision','A'),('run_gate','disabled'),('scope',{}),
                ('prepared_candidate_manifest_sha256','0'*64),('preparation_sha256','0'*64)]
            with self.scope(source,boundary),patch.object(prep.prepared,'tool',side_effect=AssertionError('no tool')),patch.object(driver.subprocess,'run',side_effect=AssertionError('no process')):
                for key,value in changes:
                    bad=deepcopy(good);bad[key]=value;save(path,bad)
                    with self.subTest(key=key),self.assertRaises(ValueError):prep.verify(args)
                path.write_bytes(raw)
                target=args.experiment/'banks/authored.c';target.write_text('different copied code')
                bad=deepcopy(good);digest=prep.sha(target.read_bytes());bad['required_files']['banks/authored.c']=digest;bad['bank_files']['authored.c']=digest;save(path,bad)
                with self.assertRaises(ValueError):prep.verify(args) # Self-consistent hashes cannot replace reviewed outputs.

    def test_real_build_gate_token_abi_project_and_typed_record_controls(self):
        with TemporaryDirectory() as directory:
            args,approved,source,boundary=fixture(directory);root=args.experiment;buildpath=root/'build-record-private.json';raw=buildpath.read_bytes();good=json.loads(raw)
            with self.scope(source,boundary),patch.object(driver.subprocess,'run',side_effect=AssertionError('no launch')):
                for key,value in [('run_gate','disabled'),('configure_exit',False),('jobs',True),('executable_sha256','0'*64),('compiled_sources',{}),('abi_sha256','0'*64),('source_snapshot',{})]:
                    bad=deepcopy(good);bad[key]=value;save(buildpath,bad)
                    with self.subTest(key=key),self.assertRaises(ValueError):prep.verify(args)
                buildpath.write_bytes(raw)
                for name,old,new in [('cmake-build/CMakeCache.txt','ENABLE_RUN:BOOL=ON','ENABLE_RUN:BOOL=OFF'),
                    ('cmake-build/native_record_clear_test.vcxproj','IVNC_APPROVED_RUN=1','IVNC_APPROVED_RUN=0'),
                    ('cmake-build/native_record_clear_test.vcxproj','IVNC_ENTRY_TOKEN=','WRONG_TOKEN='),
                    ('cmake-build/authored-cpu-fixture/abi_globals.inc','g_cpu','wrong_cpu')]:
                    p=root/name;s=p.read_text();p.write_text(s.replace(old,new))
                    with self.subTest(name=name),self.assertRaises(ValueError):prep.verify(args)
                    p.write_text(s)
                p=root/'cmake-build/native_record_clear_test.vcxproj';s=p.read_text();mh=good['manifest_sha256']
                wrong=ET.fromstring(s.replace(mh,'0'*64));wrong.append(ET.Comment(mh))
                p.write_bytes(ET.tostring(wrong,encoding='utf-8'))
                with self.assertRaisesRegex(ValueError,'compiled entry'):prep.verify(args)
                p.write_text(s)
                self.assertFalse(prep.compiled_entry_matches(s.replace('IVNC_APPROVED_RUN=1','IVNC_APPROVED_RUN=1;IVNC_APPROVED_RUN=0').encode(),mh))

    def test_release_schema_rejects_conditions_and_overrides_before_entry(self):
        with TemporaryDirectory() as directory:
            args,approved,source,boundary=fixture(directory)
            path=args.experiment/'cmake-build/native_record_clear_test.vcxproj';baseline=path.read_bytes()
            token=prep.sha((args.experiment/prep.MANIFEST_NAME).read_bytes())
            condition="'$(Configuration)|$(Platform)'=='Release|x64'"
            def metadata(parent,name,value,conditional=False):
                node=ET.SubElement(parent,MSBUILD_NS+name);node.text=value
                if conditional:node.set('Condition',"'Release|x64'=='Debug|x64'")
                return node
            def nested(root,group,compiler,definitions,file):
                root.remove(group);choose=ET.SubElement(root,MSBUILD_NS+'Choose')
                ET.SubElement(choose,MSBUILD_NS+'When',Condition='false').append(group)
            def late_imports(root,group,compiler,definitions,file):
                imports=[n for n in root if n.tag==MSBUILD_NS+'Import']
                for node in imports:root.remove(node)
                for node in imports:root.insert(len(root)-1,node)
            cases=[
                ('reviewer-inactive-condition',lambda r,g,c,d,f:g.set('Condition',"'Release|x64'=='Debug|x64'")),
                ('reviewer-per-file-gate-token',lambda r,g,c,d,f:metadata(f,'PreprocessorDefinitions','IVNC_APPROVED_RUN=0;IVNC_ENTRY_TOKEN="different"')),
                ('per-file-undefine',lambda r,g,c,d,f:metadata(f,'UndefinePreprocessorDefinitions','IVNC_APPROVED_RUN')),
                ('per-file-options',lambda r,g,c,d,f:metadata(f,'AdditionalOptions','/UIVNC_APPROVED_RUN /DIVNC_APPROVED_RUN=0')),
                ('per-file-conditional-options',lambda r,g,c,d,f:metadata(f,'AdditionalOptions','/DIVNC_ENTRY_TOKEN="different"',True)),
                ('per-file-forced-include',lambda r,g,c,d,f:metadata(f,'ForcedIncludeFiles','authored_override.h')),
                ('per-file-excluded',lambda r,g,c,d,f:metadata(f,'ExcludedFromBuild','true')),
                ('per-file-conditional-item',lambda r,g,c,d,f:f.set('Condition','false')),
                ('per-file-update',lambda r,g,c,d,f:f.set('Update','authored_harness.c')),
                ('conditional-item-group',lambda r,g,c,d,f:next(n for n in r if f in list(n)).set('Condition','false')),
                ('group-undefine',lambda r,g,c,d,f:metadata(c,'UndefinePreprocessorDefinitions','IVNC_ENTRY_TOKEN')),
                ('group-options',lambda r,g,c,d,f:metadata(c,'AdditionalOptions','/DIVNC_APPROVED_RUN=0')),
                ('group-conditional-options',lambda r,g,c,d,f:metadata(c,'AdditionalOptions','/UIVNC_ENTRY_TOKEN',True)),
                ('group-forced-include',lambda r,g,c,d,f:metadata(c,'ForcedIncludeFiles','authored_override.h')),
                ('conditional-compiler',lambda r,g,c,d,f:c.set('Condition','false')),
                ('conditional-definition',lambda r,g,c,d,f:d.set('Condition','false')),
                ('nested-false-group',nested),
                ('duplicate-release-group',lambda r,g,c,d,f:r.append(deepcopy(g))),
                ('missing-release-group',lambda r,g,c,d,f:r.remove(g)),
                ('unconditional-group',lambda r,g,c,d,f:g.attrib.clear()),
                ('unfamiliar-equivalent-condition',lambda r,g,c,d,f:g.set('Condition',"'$(Configuration)|$(Platform)' == 'Release|x64'")),
                ('different-namespace',lambda r,g,c,d,f:setattr(r,'tag','{urn:unrecognized}Project')),
                ('duplicate-definitions',lambda r,g,c,d,f:c.append(deepcopy(d))),
                ('duplicate-gate',lambda r,g,c,d,f:setattr(d,'text',d.text+';IVNC_APPROVED_RUN=0')),
                ('macro-substitution',lambda r,g,c,d,f:setattr(d,'text',d.text+';$(ExtraCompilerDefinitions)')),
                ('inherited-substitution',lambda r,g,c,d,f:setattr(d,'text',d.text.replace('%(PreprocessorDefinitions)','%(OtherDefinitions)'))),
                ('unknown-compiler-metadata',lambda r,g,c,d,f:metadata(c,'UnknownCompilerOptions','authored')),
                ('precompiled-override',lambda r,g,c,d,f:setattr(c.find(MSBUILD_NS+'PrecompiledHeader'),'text','Use')),
                ('property-group-definitions',lambda r,g,c,d,f:metadata(ET.SubElement(r,MSBUILD_NS+'PropertyGroup'),'PreprocessorDefinitions','IVNC_APPROVED_RUN=0')),
                ('property-group-options',lambda r,g,c,d,f:metadata(ET.SubElement(r,MSBUILD_NS+'PropertyGroup'),'AdditionalOptions','/UIVNC_ENTRY_TOKEN')),
                ('unknown-property-hook',lambda r,g,c,d,f:metadata(ET.SubElement(r,MSBUILD_NS+'PropertyGroup'),'ForceImportAfterCppTargets','authored.props')),
                ('late-known-imports',late_imports),
                ('extra-import',lambda r,g,c,d,f:ET.SubElement(r,MSBUILD_NS+'Import',Project='authored_override.props')),
                ('extra-import-group',lambda r,g,c,d,f:ET.SubElement(r,MSBUILD_NS+'ImportGroup',Label='Unknown')),
                ('group-unknown-attribute',lambda r,g,c,d,f:g.set('Label','Unrecognized')),
            ]
            self.assertTrue(prep.compiled_entry_matches(baseline,token))
            with self.scope(source,boundary),patch.object(driver.subprocess,'run',side_effect=AssertionError('no process')),patch.object(prep.prepared,'tool',side_effect=AssertionError('no tool')):
                for name,mutate in cases:
                    root=ET.fromstring(baseline);group=next(n for n in root if n.tag==MSBUILD_NS+'ItemDefinitionGroup' and n.get('Condition')==condition)
                    compiler=group.find(MSBUILD_NS+'ClCompile');definitions=compiler.find(MSBUILD_NS+'PreprocessorDefinitions')
                    file=next(n for n in root.iter(MSBUILD_NS+'ClCompile') if n.get('Include') and Path(n.get('Include')).name=='native_record_clear_harness.c')
                    mutate(root,group,compiler,definitions,file);bad=ET.tostring(root,encoding='utf-8');path.write_bytes(bad)
                    before={str(p):p.read_bytes() for p in args.private_root.rglob('*') if p.is_file()}
                    with self.subTest(control=name):
                        self.assertFalse(prep.compiled_entry_matches(bad,token))
                        with self.assertRaisesRegex(ValueError,'compiled entry'):prep.verify(args)
                        self.assertEqual(before,{str(p):p.read_bytes() for p in args.private_root.rglob('*') if p.is_file()})
                path.write_bytes(baseline);prep.verify(args)
            self.assertEqual(len(cases),35)

    def test_actual_generated_project_positive_when_available(self):
        project=prep.REPO/'build/record-clear-decision-b-default-01/authored_clear_gate_enabled_test.vcxproj'
        if not project.is_file():self.skipTest('generated project available after authored configure')
        self.assertTrue(prep.compiled_entry_matches(project.read_bytes(),'b'*64))

    def test_exact_output_and_all_key_counts_payloads_order(self):
        approved={'expected':authored_expectations()};approved['profiles']=[{'key':[r['case'],r['first'],r['quantum'],r['exmem_fixture']],'entry':r['after']} for r in approved['expected']['native_exmem_rows']]
        raw=clear_transcript(approved);passed,rows=driver.assessment(raw,0,False,True,approved)
        self.assertTrue(passed);self.assertEqual(len(rows['entry']),48);self.assertEqual(len(rows['clear']),48)
        variants=[raw.replace(b'retired=39',b'retired=40',1),raw.replace(b'witness=full',b'witness=partial',1),
            raw.replace(b'data=16',b'data=17',1),raw.replace(b'old=149',b'old=141',1),raw.replace(b'pending=1',b'pending=0',1),
            raw.replace(b'fixture=0',b'fixture=1',1),raw.replace(b'cpu1_steps=42',b'cpu1_steps=43',1),
            raw+b'unknown\n',raw.split(b'\n',1)[1],raw[:-1],raw+b'\xff']
        lines=raw.splitlines();index=next(i for i,line in enumerate(lines) if line.startswith(b'NATIVE_CLEAR_ENTRY_PASS'))
        swapped=lines[:];swapped[index],swapped[index+1]=swapped[index+1],swapped[index];variants.append(b'\n'.join(swapped)+b'\n')
        duplicated=lines[:];duplicated[index+3]=duplicated[index];variants.append(b'\n'.join(duplicated)+b'\n')
        for bad in variants:self.assertFalse(driver.assessment(bad,0,False,True,approved)[0])
        for code,timeout,unchanged in [(False,False,True),(0,0,True),(0,False,1),(0,True,True),(2,False,True),(None,True,True)]:
            self.assertFalse(driver.assessment(raw,code,timeout,unchanged,approved)[0])

    def test_one_mock_success_and_saved_result_revalidation_no_retry(self):
        with TemporaryDirectory() as directory:
            args,approved,source,boundary=fixture(directory)
            with self.scope(source,boundary):
                self.freeze(args);args.run=True
                def process(command,**kw):
                    self.assertEqual(command[1],driver.ENTRY_ARGUMENT);self.assertEqual(kw['timeout'],40)
                    self.assertEqual(command[2],prep.sha((args.experiment/prep.MANIFEST_NAME).read_bytes()))
                    kw['stdout'].write(clear_transcript(approved));return SimpleNamespace(returncode=0)
                with patch.object(driver.subprocess,'run',side_effect=process) as launched:driver.run(args)
                self.assertEqual(launched.call_count,1)
                with patch.object(driver.subprocess,'run',side_effect=AssertionError('no retry')):
                    with self.assertRaisesRegex(ValueError,'consumed'):driver.run(args)
                    args.run=False;driver.run(args)
                    path=args.experiment/'execution-result-private.json';raw=path.read_bytes();good=json.loads(raw)
                    for key,value in [('exit_code',False),('timed_out',0),('inputs_unchanged',1),('admission_unchanged',1),('process_started',1),('native_verified',1),('outcome_rows',{}),('actual_live_gate','UNVERIFIED'),('execution_log_sha256','0'*64)]:
                        bad=deepcopy(good);bad[key]=value;save(path,bad)
                        with self.subTest(key=key),self.assertRaises(ValueError):driver.run(args)
                    path.write_bytes(raw)
                    log=args.experiment/'native-execution-private.log';log_raw=log.read_bytes()
                    bad_log=log_raw.replace(b'retired=39',b'retired=40',1);log.write_bytes(bad_log)
                    altered=deepcopy(good);altered['execution_log_sha256']=prep.sha(bad_log);save(path,altered)
                    with self.assertRaisesRegex(ValueError,'comparison/claim'):driver.run(args)
                    log.write_bytes(log_raw);path.write_bytes(raw)

    def test_timeout_partial_nonzero_and_launch_failure_consume_attempt(self):
        for kind in ('timeout','partial','nonzero','launch'):
            with self.subTest(kind=kind),TemporaryDirectory() as directory:
                args,approved,source,boundary=fixture(directory)
                with self.scope(source,boundary):
                    self.freeze(args);args.run=True
                    def process(command,**kw):
                        if kind=='launch':raise OSError('authored launch failure')
                        kw['stdout'].write(clear_transcript(approved) if kind=='nonzero' else b'partial authored log\n')
                        if kind=='timeout':raise subprocess.TimeoutExpired(command,40)
                        return SimpleNamespace(returncode=2 if kind=='nonzero' else 0)
                    with patch.object(driver.subprocess,'run',side_effect=process) as launched:
                        with self.assertRaises(SystemExit):driver.run(args)
                    self.assertEqual(launched.call_count,1)
                    result=json.loads((args.experiment/'execution-result-private.json').read_bytes());self.assertIs(result['native_verified'],False)
                    self.assertIs(result['timed_out'],kind=='timeout')
                    with patch.object(driver.subprocess,'run',side_effect=AssertionError('no retry')):
                        with self.assertRaisesRegex(ValueError,'consumed'):driver.run(args)
                        args.run=False;driver.run(args) # Valid retained failure stays a failure.

    def test_reviewed_admission_required_and_before_entry_changes_reject(self):
        with TemporaryDirectory() as directory:
            args,approved,source,boundary=fixture(directory)
            with self.scope(source,boundary),patch.object(driver.subprocess,'run',side_effect=AssertionError('no process')):
                args.run=True
                with self.assertRaisesRegex(ValueError,'externally reviewed'):driver.run(args)
                args.run=False;self.freeze(args);args.run=True
                path=args.experiment/'admission-frozen-private.json';raw=path.read_bytes();path.write_bytes(raw+b' ')
                with self.assertRaisesRegex(ValueError,'admission bytes'):driver.run(args)
                self.assertFalse((args.experiment/'execution-seal-private.json').exists())

    def test_admission_change_after_seal_retains_zero_process_failure(self):
        with TemporaryDirectory() as directory:
            args,approved,source,boundary=fixture(directory)
            with self.scope(source,boundary):
                self.freeze(args);args.run=True;original=driver.create_json
                def create(path,record):
                    original(path,record)
                    if path.name=='execution-seal-private.json':
                        admission=args.experiment/'admission-frozen-private.json';admission.write_bytes(admission.read_bytes()+b' ')
                with patch.object(driver,'create_json',side_effect=create),patch.object(driver.subprocess,'run',side_effect=AssertionError('must not start')):
                    with self.assertRaises(SystemExit):driver.run(args)
                result=json.loads((args.experiment/'execution-result-private.json').read_bytes())
                self.assertIs(result['process_started'],False);self.assertIsNone(result['exit_code']);self.assertIs(result['admission_unchanged'],False)
                with self.assertRaisesRegex(ValueError,'consumed'):driver.run(args)

    def test_same_admission_buffer_parse_and_preseal_stability(self):
        with TemporaryDirectory() as directory:
            args,approved,source,boundary=fixture(directory)
            with self.scope(source,boundary):
                self.freeze(args);args.run=True;path=args.experiment/'admission-frozen-private.json';raw=path.read_bytes()
                parse=driver.strict_json;captured=[]
                def replace_after_capture(value):
                    captured.append(value);self.assertEqual(prep.sha(value),args.reviewed_admission_sha256)
                    result=parse(value);path.write_bytes(raw+b' ');return result
                with patch.object(driver,'strict_json',side_effect=replace_after_capture),patch.object(driver.subprocess,'run',side_effect=AssertionError('no start')):
                    with self.assertRaisesRegex(ValueError,'pre-entry'):driver.run(args)
                self.assertEqual(captured,[raw]);self.assertFalse((args.experiment/'execution-seal-private.json').exists())

    def test_partial_attempt_consumed_before_any_verification_or_process(self):
        for name in ('execution-seal-private.json','execution-result-private.json','native-execution-private.log'):
            with self.subTest(name=name),TemporaryDirectory() as directory:
                root=Path(directory).resolve();out=root/'private'/'attempt';out.mkdir(parents=True);(out/name).write_text('authored incomplete attempt')
                args=SimpleNamespace(private_root=root/'private',experiment=out,freeze=False,run=True,reviewed_admission_sha256='a'*64)
                with patch.object(prep,'verify',side_effect=AssertionError('must stop before verification')),patch.object(driver.subprocess,'run',side_effect=AssertionError('no retry')):
                    with self.assertRaisesRegex(ValueError,'consumed'):driver.run(args)

    def test_postprocess_identity_change_cannot_calibrate_or_retry(self):
      for changed in ('native_record_clear_cases.c','admission-frozen-private.json'):
        with self.subTest(changed=changed),TemporaryDirectory() as directory:
            args,approved,source,boundary=fixture(directory)
            with self.scope(source,boundary):
                self.freeze(args);args.run=True
                target=args.experiment/changed;before=target.read_bytes()
                def process(command,**kw):
                    kw['stdout'].write(clear_transcript(approved));target.write_bytes(before+b'changed');return SimpleNamespace(returncode=0)
                with patch.object(driver.subprocess,'run',side_effect=process):
                    with self.assertRaises(SystemExit):driver.run(args)
                result=json.loads((args.experiment/'execution-result-private.json').read_bytes());self.assertIs(result['inputs_unchanged'],False);self.assertIs(result['native_verified'],False)
                if changed=='admission-frozen-private.json':self.assertIs(result['admission_unchanged'],False)
                target.write_bytes(before);args.run=False;driver.run(args)
                args.run=True
                with self.assertRaisesRegex(ValueError,'consumed'):driver.run(args)


if __name__=='__main__':unittest.main()
