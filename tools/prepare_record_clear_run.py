"""Fresh Decision B image preparation/verification. Never launches that image.

Reuse the exact reviewed candidate03 outputs, reconstruct their independent
authority from pinned retained facts, and build a separately bound RUN image.
"""
import argparse
import json
import os
from pathlib import Path
import re
import struct
import xml.etree.ElementTree as ET
from reference_source_guard import capture
import prepare_native_record_clear as prepared
from record_clear_profile import strict_json,same,exact_ids,profiles_c
from probe_arm9_function import abi_globals

REPO=prepared.REPO
ROOTS=('tools/prepare_record_clear_run.py','tools/run_native_record_clear.py',
       'tests/test_native_record_clear.py','tests/test_native_exmem.py','tests/check_process_exit.py')
PROFILE='native-record-clear-decision-b-v1'
SCOPE=prepared.SCOPE
CANDIDATE='native-record-clear-prepare-20261104-03'
CANDIDATE_PINS={
    'preparation-private.json':'530a4c2a8b67ecc5427a0a150272a12be0d4db73db8d3a495cfc7818952f7777',
    'native-record-clear-experiment-private.json':'8508ee38b3edf7664ffa81d5aa126b34018effe80ecd83812b026dd94518405a',
    'build-record-private.json':'79d6587e0a396f4a6f24073230790629ccf6adac5f531c1432a028f5a60d468f'}
CANDIDATE_EXE='33228c49e7655aeeb864dcd7bf95e77098aeaf35d5b447bbccbed3d27ac00234'
MANIFEST_NAME='native-record-clear-experiment-private.json'
MANIFEST_FIELDS=prepared.MANIFEST_FIELDS|{'decision','prepared_candidate_manifest_sha256'}
PLAN_FIELDS={'schema','profile','decision','scope','source_snapshot','inputs','copied_files',
             'candidate_records','original_execution','live_gate'}
BUILD_FIELDS={'schema','profile','source_snapshot','manifest_sha256','executable','executable_sha256',
              'cache_sha256','configure_log_sha256','build_log_sha256','configure_exit','build_exit',
              'jobs','run_gate','original_execution','projects','compiled_sources','abi_include','abi_sha256'}
SNAPSHOT=None
sha=prepared.sha


def snapshot():
    inherited=prepared.snapshot()
    roots=tuple(dict.fromkeys(ROOTS+tuple(inherited['python']['roots'])))
    return {'python':capture(REPO,roots),'support':inherited['support']}


def stable():
    if snapshot()!=SNAPSHOT:raise ValueError('complete Decision B source/import/support closure changed')


def read_bound(reads,path,digest=None):
    path=Path(path).resolve()
    kind='public' if prepared.inside(path,REPO) else 'source' if prepared.inside(path,reads.source) else 'private'
    return reads.read(path,digest,kind)


def observed_sha(reads,path):
    return reads.inputs[str(Path(path).resolve())]


def load_candidate(args):
    """Candidate identities are fixed here, never supplied by a new manifest."""
    stable();reads=prepared.Reads(args.private_root,args.source);root=reads.root/'FunctionProbes'
    candidate=prepared.private_path(reads.root,root/CANDIDATE)
    records={name:reads.load(candidate/name,digest) for name,digest in CANDIDATE_PINS.items()}
    old=records[MANIFEST_NAME];data=records['preparation-private.json'];build=records['build-record-private.json']
    base=reads.load(root/'guarded-record-symbolic-20261103-03/symbolic-spec-private.json',prepared.BASE_SHA)
    review=reads.load(root/'guarded-record-source-review-20261103-01/source-review-addendum-private.json',prepared.REVIEW_SHA)
    predecessor=root/'native-exmem-20261103-04'
    predecessor_manifest=reads.load(predecessor/'native-exmem-experiment-private.json',
        base['specification']['inputs'][str(predecessor/'native-exmem-experiment-private.json')])
    banks=reads.load(predecessor/'banks-plan-private.json',predecessor_manifest['files']['banks-plan-private.json'])
    authority_inputs=prepared.authority_ids(root,base,review,predecessor_manifest,banks['generator'])
    exact_ids(authority_inputs,data['inputs'])
    for name,digest in authority_inputs.items():read_bound(reads,name,digest)
    if reads.source!=Path(banks['generator']['path']).resolve().parents[2]:raise ValueError('pinned upstream source required')
    expected=reads.load(predecessor/'expectations-private.json',predecessor_manifest['files']['expectations-private.json'])
    profiles,cfg,path=prepared.derive_profiles(reads,root,base,review,expected)
    catalog=strict_json(json.dumps(prepared.derive_catalog(reads,predecessor,predecessor_manifest,banks,base,review,cfg,path)))
    if not same(profiles,data['profiles']):raise ValueError('reviewed source equations/profile differs')
    for key,value in catalog.items():
        if not same(value,data[key]):raise ValueError('reviewed catalog differs from pinned retained facts')
    # Candidate03's source identities remain historical; check their preserved
    # bytes rather than relabeling the new CMake/entry/driver as those old bytes.
    archive=REPO/'build/record-clear-decision-a-preservation-01/public-current-candidate03'
    historical={**old['source_snapshot']['python']['sources'],**old['source_snapshot']['support']}
    names={p.relative_to(archive).as_posix() for p in archive.rglob('*') if p.is_file()}
    if names!=set(historical):raise ValueError('complete reviewed historical source keyset required')
    for name,digest in historical.items():
        if not prepared.inside((archive/name).resolve(),archive):raise ValueError('historical source escapes its archive')
        reads.read(archive/name,digest,'public')
    authority=prepared.manifest_authority(reads.root,candidate,predecessor_manifest,catalog,authority_inputs)
    prepared.metadata_verify(candidate,old,old['source_snapshot'],authority)
    if old['preparation_sha256']!=CANDIDATE_PINS['preparation-private.json'] or build['manifest_sha256']!=CANDIDATE_PINS[MANIFEST_NAME] or build['executable_sha256']!=CANDIDATE_EXE:
        raise ValueError('reviewed candidate build/metadata relationship differs')
    reads.read(prepared.private_path(reads.root,build['executable']),CANDIDATE_EXE)
    for name,digest in old['required_files'].items():reads.read(candidate/name,digest)
    if reads.read(candidate/'native_record_clear_cases.c').decode().replace('\r\n','\n')!=profiles_c(profiles,base,review,catalog['bindings']):
        raise ValueError('compiled profile source differs from independent equations')
    reads.stable();stable()
    return reads,{'manifest':old,'predecessor':predecessor_manifest,'catalog':catalog,
        'profiles':profiles,'expected':expected,'candidate':candidate,'authority_inputs':authority_inputs}


def manifest_for(out,approved,plan_hash,inputs):
    old=approved['manifest']
    record={**old,'profile':PROFILE,'decision':'B','run_gate':'enabled','source_snapshot':SNAPSHOT,
        'source_hashes':{**SNAPSHOT['python']['sources'],**SNAPSHOT['support']},'banks':str(out/'banks'),
        'preparation_sha256':plan_hash,'inputs':inputs,
        'prepared_candidate_manifest_sha256':CANDIDATE_PINS[MANIFEST_NAME]}
    return record


def verify_manifest(out,record,approved,inputs,plan_hash,private_root):
    if type(record) is not dict or set(record)!=MANIFEST_FIELDS:raise ValueError('exact Decision B manifest fields required')
    expected=manifest_for(out,approved,plan_hash,inputs)
    path_fields={'banks','bootstrap','legacy_cases'}
    if not same({k:v for k,v in record.items() if k not in path_fields},
                {k:v for k,v in expected.items() if k not in path_fields}):
        raise ValueError('Decision B scope/identity/copied-file manifest differs')
    authority=prepared.manifest_authority(private_root,out,approved['predecessor'],approved['catalog'],approved['authority_inputs'])
    # Reuse the closed path/bank/containment/hash verifier, without extending its
    # Decision A policy or letting the candidate authorize its own groups.
    view={k:record[k] for k in prepared.MANIFEST_FIELDS}
    view.update(profile='native-record-clear-prepared-v1',run_gate='disabled')
    prepared.metadata_verify(out,view,SNAPSHOT,authority)
    return authority


def verify_files(args):
    reads,approved=load_candidate(args);inputs=dict(reads.inputs)
    out=prepared.private_path(reads.root,args.experiment)
    plan_path=out/'run-preparation-private.json';plan=reads.load(plan_path)
    expected={'schema':1,'profile':PROFILE,'decision':'B','scope':SCOPE,'source_snapshot':SNAPSHOT,
        'inputs':inputs,'copied_files':approved['manifest']['required_files'],
        'candidate_records':CANDIDATE_PINS,'original_execution':False,'live_gate':'UNSATISFIED'}
    if type(plan) is not dict or set(plan)!=PLAN_FIELDS or not same(plan,expected):raise ValueError('fresh Decision B preparation differs from independent authority')
    record=reads.load(out/MANIFEST_NAME)
    authority=verify_manifest(out,record,approved,inputs,observed_sha(reads,plan_path),reads.root)
    for name,digest in record['required_files'].items():reads.read(out/name,digest)
    reads.stable();stable()
    return reads,out,approved,record,authority


def prepare(args):
    reads,approved=load_candidate(args);out=prepared.private_path(reads.root,args.experiment)
    if out.exists():raise ValueError('fresh Decision B output required; preserve all previous candidates')
    inputs=dict(reads.inputs);out.mkdir()
    for name,digest in approved['manifest']['required_files'].items():
        raw=reads.read(approved['candidate']/name,digest);target=out/name;target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(raw)
    plan={'schema':1,'profile':PROFILE,'decision':'B','scope':SCOPE,'source_snapshot':SNAPSHOT,
        'inputs':inputs,'copied_files':approved['manifest']['required_files'],
        'candidate_records':CANDIDATE_PINS,'original_execution':False,'live_gate':'UNSATISFIED'}
    prepared.write_json(out/'run-preparation-private.json',plan)
    record=manifest_for(out,approved,sha((out/'run-preparation-private.json').read_bytes()),inputs)
    verify_manifest(out,record,approved,inputs,record['preparation_sha256'],reads.root)
    reads.stable();stable();prepared.write_json(out/MANIFEST_NAME,record)
    print(json.dumps({'prepared':True,'copied_verified_outputs':len(record['required_files']),
        'new_translation':False,'run_gate':'enabled','original_execution':False,'live_gate':'UNSATISFIED'}))


def windows_compiler_sources(out,authority):
    directory=out/'cmake-build';names=['native_record_clear_test','sync_bootstrap_bank']+['sync_'+b['name'] for b in authority['bank_specs']]
    observed=set();projects={}
    for name in names:
        path=directory/(name+'.vcxproj');raw=path.read_bytes();projects[name+'.vcxproj']=sha(raw)
        for node in ET.fromstring(raw).iter():
            if node.tag.endswith('}ClCompile') and node.get('Include'):observed.add(str(Path(node.get('Include')).resolve()))
    expected=set(authority['compiled_inputs'])|{str((REPO/n).resolve()) for n in ('tests/native_record_clear_harness.c','tests/arm9_init_harness.c')}
    expected|={str((out/n).resolve()) for n in ('native_delay_cases.c','native_protocol_cases.c','native_post_sync_cases.c','native_exmem_cases.c','native_record_clear_cases.c')}
    expected|={str((out/'banks'/(b['name']+suffix)).resolve()) for b in authority['bank_specs'] for suffix in ('.c','_dispatch.c','_identity.c')}
    if observed!=expected:raise ValueError('actual compiler source paths differ from independent authority')
    return projects,{name:sha(Path(name).read_bytes()) for name in sorted(observed)}


def compiled_entry_matches(raw,manifest_hash):
    """Accept only this CMake/MSVC project's known local compiler schema.

    This is deliberately not an MSBuild condition/import evaluator. The existing
    installed toolchain stays trusted; unknown local imports, conditions, option
    inheritance or per-file metadata require review rather than guessed effects.
    """
    if not re.fullmatch('[a-f0-9]{64}',manifest_hash):return False
    try:root=ET.fromstring(raw)
    except ET.ParseError:return False
    ns='{http://schemas.microsoft.com/developer/msbuild/2003}'
    if root.tag!=ns+'Project' or root.attrib!={'DefaultTargets':'Build','ToolsVersion':'18.0'}:return False
    configurations=('Debug','Release','MinSizeRel','RelWithDebInfo')
    conditions={"'$(Configuration)|$(Platform)'=='%s|x64'"%name:name for name in configurations}
    root_kinds={'PropertyGroup','ItemGroup','Import','ImportGroup','ItemDefinitionGroup'}
    if any(node.tag not in {ns+name for name in root_kinds} for node in root):return False
    if any(not node.tag.startswith(ns) for node in root.iter()):return False
    parents={child:parent for parent in root.iter() for child in parent}
    def normal_path(text):return re.sub('/+','/',text.replace('\\','/'))
    imports=[node for node in root if node.tag==ns+'Import']
    wanted_imports=['$(VCTargetsPath)/Microsoft.Cpp.Default.props',
                    '$(VCTargetsPath)/Microsoft.Cpp.props','$(VCTargetsPath)/Microsoft.Cpp.targets']
    if len(imports)!=3 or any(set(node.attrib)!={'Project'} or normal_path(node.get('Project'))!=wanted for node,wanted in zip(imports,wanted_imports)):return False
    import_groups=[node for node in root if node.tag==ns+'ImportGroup']
    if [node.attrib for node in import_groups]!=[{'Label':name} for name in ('ExtensionSettings','PropertySheets','ExtensionTargets')]:return False
    if len(import_groups[0]) or len(import_groups[2]) or len(import_groups[1])!=1:return False
    user_props=import_groups[1][0]
    if user_props.tag!=ns+'Import' or set(user_props.attrib)!={'Project','Condition','Label'} or user_props.get('Label')!='LocalAppDataPlatform' or normal_path(user_props.get('Project'))!='$(UserRootDir)/Microsoft.Cpp.$(Platform).user.props' or normal_path(user_props.get('Condition'))!="exists('$(UserRootDir)/Microsoft.Cpp.$(Platform).user.props')":return False
    if set(root.iter(ns+'Import'))!=set(imports+[user_props]) or set(root.iter(ns+'ImportGroup'))!=set(import_groups):return False
    # A project property can feed inherited item metadata. Do not accept local
    # compiler overrides hidden outside the recognized ItemDefinitionGroups.
    protected={'PreprocessorDefinitions','UndefinePreprocessorDefinitions','AdditionalOptions',
               'ForcedIncludeFiles','CLToolExe','CLToolPath'}
    allowed_properties={'PreferredToolArchitecture','ProjectGuid','Keyword','WindowsTargetPlatformVersion',
        'Platform','ProjectName','VCProjectUpgraderObjectName','ConfigurationType','CharacterSet',
        'PlatformToolset','_ProjectFileVersion','OutDir','IntDir','TargetName','TargetExt',
        'LinkIncremental','GenerateManifest'}
    for group in root.iter(ns+'PropertyGroup'):
        if parents.get(group) is not root or set(group.attrib)-{'Condition','Label'} or group.get('Condition') not in (None,*conditions) or group.get('Label') not in (None,'Globals','Configuration','UserMacros'):return False
        for node in group.iter():
            if node is group:continue
            if parents.get(node) is not group or node.tag not in {ns+name for name in allowed_properties} or len(node):return False
            if node.tag in {ns+name for name in protected} or any(word in (node.text or '') for word in ('IVNC_APPROVED_RUN','IVNC_ENTRY_TOKEN','%(PreprocessorDefinitions)')):return False
    allowed_fields={'AdditionalIncludeDirectories','AssemblerListingLocation','BasicRuntimeChecks',
        'BufferSecurityCheck','CallingConvention','DebugInformationFormat','ExceptionHandling',
        'FloatingPointModel','ForceConformanceInForLoopScope','InlineFunctionExpansion','LanguageStandard_C',
        'MinimalRebuild','Optimization','PrecompiledHeader','RemoveUnreferencedCodeData','RuntimeLibrary',
        'SupportJustMyCode','TreatWChar_tAsBuiltInType','UseFullPaths','WarningLevel',
        'PreprocessorDefinitions','ObjectFileName','ScanSourceForModuleDependencies'}
    groups=list(root.iter(ns+'ItemDefinitionGroup'));seen=set();compilers=set()
    for group in groups:
        if parents.get(group) is not root or set(group.attrib)!={'Condition'}:return False
        condition=group.get('Condition')
        if condition not in conditions or condition in seen:return False
        seen.add(condition);configuration=conditions[condition]
        compiler=[node for node in group if node.tag==ns+'ClCompile']
        if len(compiler)!=1 or compiler[0].attrib:return False
        compiler=compiler[0];compilers.add(compiler);fields={}
        for node in compiler:
            name=node.tag[len(ns):]
            if name not in allowed_fields or name in fields or node.attrib or len(node):return False
            fields[name]=node.text or ''
        if fields.get('PrecompiledHeader')!='NotUsing':return False
        expected=['%(PreprocessorDefinitions)','WIN32','_WINDOWS']
        if configuration!='Debug':expected.append('NDEBUG')
        expected+=['IVNC_APPROVED_RUN=1','IVNC_ENTRY_TOKEN="'+manifest_hash+'"','CMAKE_INTDIR="'+configuration+'"']
        if fields.get('PreprocessorDefinitions','').split(';')!=expected:return False
    if seen!=set(conditions):return False
    children=list(root);positions={node:i for i,node in enumerate(children)}
    if not (positions[imports[0]]<positions[imports[1]]<positions[import_groups[0]]<positions[import_groups[1]]<min(positions[group] for group in groups)
            and max(positions[group] for group in groups)<positions[imports[2]]<positions[import_groups[2]]):return False
    files=[]
    for compiler in root.iter(ns+'ClCompile'):
        if compiler in compilers:continue
        group=parents.get(compiler)
        if group is None or group.tag!=ns+'ItemGroup' or parents.get(group) is not root or group.attrib or set(compiler.attrib)!={'Include'} or len(compiler):return False
        if not compiler.get('Include') or any(symbol in compiler.get('Include') for symbol in ('$','%','*','?')):return False
        if positions[group]>positions[imports[2]]:return False
        files.append(compiler)
    return bool(files)


def build_checks(reads,out,approved,record,authority):
    directory=out/'cmake-build';mh=observed_sha(reads,out/MANIFEST_NAME)
    exe=directory/'Release/native_record_clear_test.exe';raw=reads.read(exe)
    if len(raw)<64:raise ValueError('linked Windows image missing')
    offset=struct.unpack_from('<I',raw,0x3c)[0]
    if raw[:2]!=b'MZ' or raw[offset:offset+4]!=b'PE\0\0' or raw[offset+4:offset+6]!=b'\x64\x86':raise ValueError('Windows AMD64 image required')
    cache=reads.read(directory/'CMakeCache.txt').decode().replace('\\','/').replace('\r\n','\n')
    for option in ('SYNC','DELAY','PROTOCOL','POST_SYNC','EXMEM','LEAF','MEMORY','PAIR','INIT','RECORD_CLEAR'):
        wanted=out.as_posix() if option=='RECORD_CLEAR' else ''
        if 'IVALICE_PRIVATE_%s_DIR:PATH=%s\n'%(option,wanted) not in cache:raise ValueError('exclusive private target selection differs')
    if 'IVALICE_RECORD_CLEAR_ENABLE_RUN:BOOL=ON\n' not in cache:raise ValueError('fresh Decision B image must have gate ON')
    project=reads.read(directory/'native_record_clear_test.vcxproj')
    if not compiled_entry_matches(project,mh):
        raise ValueError('compiled entry gate/manifest token differs')
    projects,sources=windows_compiler_sources(out,authority)
    for name,digest in projects.items():reads.read(directory/name,digest)
    for name,digest in sources.items():read_bound(reads,name,digest)
    includes=list(directory.glob('authored-cpu-*/abi_globals.inc'))
    if len(includes)!=1:raise ValueError('one fresh bridge ABI include required')
    header=Path(reads.source)/'recompiler/armv4t/runtime_arm.h'
    digest=approved['predecessor']['upstream_headers'].get(str(header.resolve()))
    if digest is None:raise ValueError('pinned bridge ABI header required')
    expected=abi_globals(reads.read(header,digest,'source').decode())
    actual=reads.read(includes[0])
    if actual.decode().replace('\r\n','\n')!=expected:raise ValueError('compiled ABI differs from pinned header')
    return exe,projects,sources,includes[0],sha(actual)


def build(args):
    if os.name!='nt':raise ValueError('Decision B image preparation currently approves Windows only')
    reads,out,approved,record,authority=verify_files(args)
    cmake=Path(args.cmake).resolve() if args.cmake else None
    if cmake is None or cmake.name.lower() not in ('cmake','cmake.exe') or prepared.inside(cmake,reads.root) or prepared.inside(cmake,REPO):raise ValueError('existing installed CMake required')
    if (out/'build-record-private.json').exists() or (out/'cmake-build').exists():raise ValueError('build already attempted; preserve it')
    command=[str(cmake),'--preset','windows','-B',str(out/'cmake-build'),'-DIVALICE_BUILD_UPSTREAM_TOOLS=ON','-DIVALICE_BUILD_TRANSLATED_CPU_TESTS=ON',
        '-DIVALICE_UPSTREAM_SOURCE_DIR='+str(reads.source),'-DIVALICE_PRIVATE_RECORD_CLEAR_DIR='+str(out),'-DIVALICE_RECORD_CLEAR_ENABLE_RUN=ON']
    for option in ('SYNC','DELAY','PROTOCOL','POST_SYNC','EXMEM','LEAF','MEMORY','PAIR','INIT'):command.append('-DIVALICE_PRIVATE_'+option+'_DIR=')
    reads.stable();stable();prepared.tool({},'cmake',command,out/'configure-private.log',180)
    command=[str(cmake),'--build',str(out/'cmake-build'),'--config','Release','--parallel','2','--target','native_record_clear_test','--','/nr:false']
    reads.stable();stable();prepared.tool({},'cmake',command,out/'build-private.log',180)
    exe,projects,sources,abi,abi_sha=build_checks(reads,out,approved,record,authority)
    build={'schema':1,'profile':PROFILE,'source_snapshot':SNAPSHOT,'manifest_sha256':observed_sha(reads,out/MANIFEST_NAME),
        'executable':str(exe),'executable_sha256':observed_sha(reads,exe),'cache_sha256':observed_sha(reads,out/'cmake-build/CMakeCache.txt'),
        'configure_log_sha256':sha((out/'configure-private.log').read_bytes()),'build_log_sha256':sha((out/'build-private.log').read_bytes()),
        'configure_exit':0,'build_exit':0,'jobs':2,'run_gate':'enabled','original_execution':False,
        'projects':projects,'compiled_sources':sources,'abi_include':str(abi),'abi_sha256':abi_sha}
    reads.stable();stable();prepared.write_json(out/'build-record-private.json',build)
    print(json.dumps({'compilation':'PASS','link':'PASS','run_gate':'enabled','original_execution':False,
        'live_gate':'UNSATISFIED','executable_sha256':build['executable_sha256']}))


def verify(args):
    reads,out,approved,record,authority=verify_files(args);build=reads.load(out/'build-record-private.json')
    if type(build) is not dict or set(build)!=BUILD_FIELDS or not same(build['source_snapshot'],SNAPSHOT) or build['profile']!=PROFILE or build['run_gate']!='enabled' or build['original_execution'] is not False:
        raise ValueError('exact fresh gate-enabled build record required')
    if any(type(build[k]) is not int or build[k]!=v for k,v in (('schema',1),('configure_exit',0),('build_exit',0),('jobs',2))):raise ValueError('successful bounded build record required')
    mh=observed_sha(reads,out/MANIFEST_NAME)
    if build['manifest_sha256']!=mh:raise ValueError('build/manifest identity differs')
    exe,projects,sources,abi,abi_sha=build_checks(reads,out,approved,record,authority)
    if build['executable']!=str(exe) or build['executable_sha256']!=observed_sha(reads,exe) or build['cache_sha256']!=observed_sha(reads,out/'cmake-build/CMakeCache.txt') or not same(build['projects'],projects) or not same(build['compiled_sources'],sources) or build['abi_include']!=str(abi) or build['abi_sha256']!=abi_sha:
        raise ValueError('complete compiled image/project/ABI identity differs')
    for name in ('configure','build'):reads.read(out/(name+'-private.log'),build[name+'_log_sha256'])
    reads.stable();stable()
    checked={**reads.inputs,**{str((REPO/n).resolve()):h for n,h in {**SNAPSHOT['python']['sources'],**SNAPSHOT['support']}.items()}}
    return exe,checked,mh,approved


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','source','experiment'):parser.add_argument('--'+name,type=Path,required=True)
    parser.add_argument('--cmake',type=Path);parser.add_argument('--stage',choices=('prepare','build','verify'),required=True)
    args=parser.parse_args();global SNAPSHOT;SNAPSHOT=snapshot()
    if args.stage=='verify':
        exe,checked,mh,approved=verify(args)
        print(json.dumps({'metadata_verified':True,'identities':len(checked),'original_execution':False,'live_gate':'UNSATISFIED'}))
    else:{'prepare':prepare,'build':build}[args.stage](args)


if __name__=='__main__':main()
