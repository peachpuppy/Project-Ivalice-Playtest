"""Fresh six-site package: retained metadata, generation and compilation only.

Never launches an original executable. Accepted213's consumed proof is checked
against its preserved173-file source epoch, independently from current sources.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import xml.etree.ElementTree as ET

import prepare_native_status_return as previous
from caller_exchange_profile import derive, SCOPE, package_c, check_exchange_emission
from record_clear_profile import strict_json, same
from reference_source_guard import capture

REPO=Path(__file__).resolve().parents[1]
inherited=previous.inherited
sha=previous.sha
write_json=previous.write_json
PROFILE='native-caller-exchange-prepared-v1'
MANIFEST='native-caller-exchange-experiment-private.json'
GENERATION='native-caller-exchange-generate-20261104-01'
GENERATION_SHA='20e29149d6a4e8960a44172461386b85b1ba935bdcbdca8fd0e5244d88ab3f35'
SCOUT='caller-exchange-scout-20261104-01'
SCOUT_SHA='2a8491d15daa2de366cde2e84427a2dc69f5a8999b77d1d6b1ed9eb96086ee5d'
RAM_SHA='5b1105e410f265230ed654a5e9fe2193df3715e508c50d0e4e17eef304861fa5'
HISTORY='native-status-return-prepare-20261104-06'
HISTORY_PINS={
    previous.MANIFEST:'67c312ab34d4c82107f1246e9eb467ff96adc55dd7fd31355e6728930453a6c1',
    'build-record-private.json':'ac89fe56cafc5e9b67802c57663a6eafb151bb57737404526a26a346c892d7ab',
    'admission-frozen-private.json':'dac21e987d82d6e85d8702f4aba22286f235ec033c582f60f951a19ad94cb03f',
    'execution-seal-private.json':'6dbc1f18d95dad8c3b592f86584e9be3de49f1b9fa7557f284895bc61e65a624',
    'execution-result-private.json':'b2bfeaf9228d6d986baa26fb19e3cdc5e68df72ff6726b9e26aea732f25a9295'}
ROOTS=('tools/prepare_native_caller_exchange.py','tools/run_native_caller_exchange.py',
       'tools/prepare_authored_caller_exchange.py','tests/test_caller_exchange_profile.py',
       'tests/test_caller_exchange_driver.py')


def snapshot():
    old=previous.snapshot()
    old['support']['tests/fixtures/caller-exchange-v1/vectors.json']=sha((REPO/'tests/fixtures/caller-exchange-v1/vectors.json').read_bytes())
    return {'python':capture(REPO,tuple(dict.fromkeys(ROOTS+tuple(old['python']['roots'])))),
            'support':old['support']}


def stable(before):
    if snapshot()!=before:raise ValueError('complete caller-exchange source closure changed')


def history(reads,approved):
    root=reads.root/'FunctionProbes'/HISTORY
    records={name:reads.load(root/name,digest) for name,digest in HISTORY_PINS.items()}
    manifest=records[previous.MANIFEST];admission=records['admission-frozen-private.json']
    seal=records['execution-seal-private.json'];result=records['execution-result-private.json']
    sources={**manifest['source_snapshot']['python']['sources'],**manifest['source_snapshot']['support']}
    archive=REPO/'build/status-return-preparation-preservation-01/candidate06-public-snapshot'
    if len(sources)!=173 or len(admission['checked'])!=1330 or seal['checked']!=admission['checked']:
        raise ValueError('immutable accepted213 historical173/1330 proof required')
    if {p.relative_to(archive).as_posix() for p in archive.rglob('*') if p.is_file()}!=set(sources):
        raise ValueError('exact accepted213 historical source archive required')
    for name,digest in sources.items():reads.read(archive/name,digest,'public')
    for name,digest in admission['checked'].items():
        path=Path(name).resolve()
        relative=path.relative_to(REPO).as_posix() if inherited.prepared.inside(path,REPO) else None
        if relative in sources:
            if sources[relative]!=digest:raise ValueError('accepted213 admission/source epoch differs')
            path=archive/relative
        inherited.read_bound(reads,path,digest)
    from run_native_status_return import exact_outcomes
    raw=reads.read(root/'native-execution-private.log','4e6d2b242c81c0731e33265a667d52a440c4aa753dc13dbc075e3a5bbf87cb02')
    rows=exact_outcomes(raw,approved)
    if type(result['exit_code']) is not int or result['exit_code']!=0 or result['timed_out'] is not False or \
       result['native_verified'] is not True or not same(result['outcome_rows'],rows):
        raise ValueError('accepted213 successful typed result/exact retained log required')
    build=records['build-record-private.json']
    if build['executable_sha256']!='65cbc8e07a4561758ce561e7aac4a72d78a9b25c5b9d9b548d7148dc1c732431':
        raise ValueError('immutable accepted213 image required')
    return root,manifest


def authority(args,before):
    reads,approved,old_data=previous.authority(args,previous.snapshot())
    previous.generated_authority(reads,old_data)
    old_dir,old_manifest=history(reads,approved)
    directory=reads.root/'FunctionProbes'/SCOUT
    scout=reads.load(directory/'caller-exchange-scout-private.json',SCOUT_SHA)
    ram=reads.load(directory/'caller-exchange-ram-proof-private.json',RAM_SHA)
    if scout['unique_facts']!=7 or scout['actual213_serialized_world_claimed'] is not False or \
       scout['accepted213_result_sha256']!=HISTORY_PINS['execution-result-private.json'] or \
       scout['source']!=old_data['source_mapping'] or ram['trusted213_target_count']!=438 or \
       ram['data_word_code_physical_aliases']!=0 or ram['guest_evaluator'] is not False:
        raise ValueError('retained seven-fact/source/knownness lineage differs')
    source=reads.read(scout['source']['file'],scout['source']['sha256'])
    if len(source)!=scout['source']['size']:raise ValueError('retained extract size differs')
    facts=scout['facts']
    if len(facts)!=7 or facts[-1]!=scout['unexecuted_stop']:raise ValueError('exact six sites plus stop required')
    for row in facts:
        offset=row['pc']-scout['source']['base']
        if offset<0 or offset+4>len(source) or struct.unpack_from('<I',source,offset)[0]!=row['raw']:
            raise ValueError('retained source-bound word differs')
    profile=derive(facts[:6],facts[6],old_data['profile']['peer_pc'])
    if profile['pc'][0]!=old_data['profile']['stop'][2]:raise ValueError('actual213 source continuation differs')
    # Independently reconstruct the accepted213 target union in original order.
    origin=[list(t) for t in approved['catalog']['new_targets']]
    oldp=old_data['profile']
    for t in [[0,pc,0,31] for pc in oldp['pc']+oldp['stop']]+[[1,oldp['peer_pc']+2*i,1,31] for i in range(2)]:
        if t not in origin:origin.append(t)
    if len(origin)!=438:raise ValueError('independent accepted213 target count differs')
    reads.stable();stable(before)
    return reads,approved,old_dir,old_manifest,{'profile':profile,'origin_targets':origin,
        'source_mapping':scout['source'],'generator':old_data['generator'],
        'accepted213_manifest_sha256':HISTORY_PINS[previous.MANIFEST],
        'accepted213_result_sha256':HISTORY_PINS['execution-result-private.json'],
        'scout_sha256':SCOUT_SHA,'ram_lineage_sha256':RAM_SHA,
        'qualification':'retained source/knownness equations; fresh actual213 gate UNSATISFIED'}


def generated_authority(reads,data):
    if not GENERATION_SHA:raise ValueError('fresh generation receipt must be independently pinned first')
    directory=reads.root/'FunctionProbes'/GENERATION
    receipt=reads.load(directory/'generation-private.json',GENERATION_SHA)
    if not same(receipt['authority'],data) or receipt['scope']!=SCOPE or receipt['original_execution'] is not False:
        raise ValueError('fresh generation/source authority differs')
    archive=REPO/'build/caller-exchange-scout-01/generation-public-snapshot-01'
    sources={**receipt['source_snapshot']['python']['sources'],**receipt['source_snapshot']['support']}
    if {p.relative_to(archive).as_posix() for p in archive.rglob('*') if p.is_file()}!=set(sources):
        raise ValueError('exact historical exchange generation source archive required')
    for name,digest in sources.items():reads.read(archive/name,digest,'public')
    bank=directory/'exchange-bank'
    if {p.name for p in bank.iterdir() if p.is_file()}!=set(receipt['files']):
        raise ValueError('exact generated exchange file set required')
    for name,digest in receipt['files'].items():reads.read(bank/name,digest)
    verify_emission(reads,bank,data)
    return receipt


def verify_emission(reads,directory,data):
    p=data['profile'];body=reads.read(directory/'caller_exchange_arm9.c').decode()
    dispatch=reads.read(directory/'caller_exchange_arm9_dispatch.c').decode()
    inherited.prepared.generated_bank(body,dispatch,{pc:(word,0) for pc,word in zip(p['pc'],p['words'])})
    check_exchange_emission(body,p['pc'][4])


def generate(args):
    before=snapshot();reads,_,_,_,data=authority(args,before)
    out=inherited.prepared.private_path(reads.root,args.experiment)
    if out!=reads.root/'FunctionProbes'/GENERATION or out.exists():raise ValueError('fresh designated generation directory required')
    archive=REPO/'build/caller-exchange-scout-01/generation-public-snapshot-01'
    if archive.exists():raise ValueError('preserve prior generation source epoch')
    archive.mkdir()
    for name,digest in {**before['python']['sources'],**before['support']}.items():
        raw=(REPO/name).read_bytes()
        if sha(raw)!=digest:raise ValueError('generation source drift')
        target=archive/name;target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(raw)
    out.mkdir();bank=out/'exchange-bank';bank.mkdir()
    p=data['profile'];mapping=data['source_mapping'];image=reads.read(mapping['file'],mapping['sha256'])
    name='caller_exchange_arm9';(bank/(name+'.bin')).write_bytes(image)
    config='[program]\nname="bounded caller exchange return"\nid="%s"\ncpu="arm9"\nload_address=%d\nsize=%d\nentry_pc=%d\nauthoritative_entry_points=true\n[identity]\nsha1="%s"\n'%(name,mapping['base'],len(image),p['pc'][0],hashlib.sha1(image).hexdigest())
    for pc in p['pc']:config+='[[entry_point]]\naddr=%d\nmode="arm"\nname="instruction_%08x"\nsize=4\n'%(pc,pc)
    (bank/(name+'.toml')).write_text(config,encoding='utf-8')
    generator=data['generator'];reads.stable();stable(before)
    inherited.prepared.tool(generator,'generator',[generator['path'],'--config',str(bank/(name+'.toml')),
        '--bin',str(bank/(name+'.bin')),'--out',str(bank),'--bank',name,'--validate-live-bytes','--inline-leaf-max-insns','0'],
        bank/(name+'-translation-private.log'),60)
    (bank/(name+'_identity.c')).write_text('#include "runtime_arm.h"\n_Static_assert(NDS_STATIC_CPU==0,"compiled CPU identity");\nunsigned caller_exchange_arm9_static_cpu(void){return NDS_STATIC_CPU;}\n',encoding='utf-8')
    verify_emission(reads,bank,data)
    reads.stable();stable(before)
    write_json(out/'generation-private.json',{'schema':1,'profile':PROFILE,'scope':SCOPE,'authority':data,
        'source_snapshot':before,'inputs':dict(reads.inputs),'files':{f.name:sha(f.read_bytes()) for f in bank.iterdir() if f.is_file()},
        'original_execution':False,'live_gate':'UNSATISFIED'})
    print(json.dumps({'generation':'PASS','selected_steps':6,'original_execution':False,
                      'receipt_sha256':sha((out/'generation-private.json').read_bytes())}))


def cases_c(data,old_manifest):
    peers=[b['name'] for b in old_manifest['bank_specs'] if b['cpu']==1]
    if len(peers)!=3:raise ValueError('retained peer compiled identity group required')
    prefix=''.join('unsigned '+name+'_static_cpu(void);\n' for name in peers)
    prefix+='static unsigned caller_exchange_peer_cpu(void){return ('+' || '.join(name+'_static_cpu()!=1u' for name in peers)+')?2u:1u;}\n'
    return prefix+package_c(data['profile'],data['origin_targets'],'caller_exchange_arm9',
        'caller_exchange_arm9_static_cpu','caller_exchange_peer_cpu','ivn_caller_exchange_package')


def manifest_for(out,before,data,old_manifest,generated):
    required=dict(old_manifest['required_files'])
    required.update({'exchange-bank/'+name:digest for name,digest in generated['files'].items()})
    required['native_caller_exchange_cases.c']=sha(cases_c(data,old_manifest).replace('\n',os.linesep).encode())
    return {'schema':1,'profile':PROFILE,'scope':SCOPE,'run_gate':'enabled','original_execution':False,
        'live_gate':'UNSATISFIED','source_snapshot':before,'bootstrap':old_manifest['bootstrap'],
        'legacy_cases':old_manifest['legacy_cases'],'banks':str(out/'banks'),'bank_specs':old_manifest['bank_specs'],
        'required_files':required,'generation_receipt_sha256':GENERATION_SHA,
        'accepted213_manifest_sha256':HISTORY_PINS[previous.MANIFEST],
        'source_contract_sha256':sha((out/'source-contract-private.json').read_bytes())}


def contract(before,data,reads,old_manifest):
    return {'schema':1,'profile':PROFILE,'scope':SCOPE,'source_snapshot':before,'authority':data,
        'inputs':dict(reads.inputs),'copied_files':old_manifest['required_files'],
        'original_execution':False,'live_gate':'UNSATISFIED'}


def prepare(args):
    before=snapshot();reads,_,old_dir,old_manifest,data=authority(args,before)
    generated=generated_authority(reads,data)
    out=inherited.prepared.private_path(reads.root,args.experiment)
    if out.exists():raise ValueError('fresh caller-exchange package required')
    out.mkdir()
    for name,digest in old_manifest['required_files'].items():
        target=out/name;target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(reads.read(old_dir/name,digest))
    origin=reads.root/'FunctionProbes'/GENERATION/'exchange-bank';(out/'exchange-bank').mkdir()
    for name,digest in generated['files'].items():(out/'exchange-bank'/name).write_bytes(reads.read(origin/name,digest))
    (out/'native_caller_exchange_cases.c').write_text(cases_c(data,old_manifest),encoding='utf-8')
    write_json(out/'source-contract-private.json',contract(before,data,reads,old_manifest))
    write_json(out/MANIFEST,manifest_for(out,before,data,old_manifest,generated))
    reads.stable();stable(before)
    print(json.dumps({'source_contract':'PASS','selected_steps':6,'copied_files':len(old_manifest['required_files']),
                      'original_execution':False,'live_gate':'UNSATISFIED'}))


def verified(args):
    before=snapshot();reads,approved,old_dir,old_manifest,data=authority(args,before)
    generated=generated_authority(reads,data);out=inherited.prepared.private_path(reads.root,args.experiment)
    record=reads.load(out/'source-contract-private.json')
    expected=contract(before,data,reads,old_manifest);expected['inputs'].pop(str((out/'source-contract-private.json').resolve()),None)
    if not same(record,expected):raise ValueError('caller-exchange source contract differs from independent authority')
    for name,digest in record['copied_files'].items():reads.read(out/name,digest)
    manifest=reads.load(out/MANIFEST)
    if not same(manifest,manifest_for(out,before,data,old_manifest,generated)):
        raise ValueError('caller-exchange manifest differs from independent authority')
    for name,digest in manifest['required_files'].items():reads.read(out/name,digest)
    reads.stable();stable(before)
    return before,reads,approved,old_manifest,out


RUNTIME_SOURCES=previous.RUNTIME_SOURCES+('ixg6_guard.c','ivalice_native_caller_exchange.c','ivalice_native_checked_bus.c')
RUNTIME_PROJECTS={
    'ivalice_ipc':('ivalice_ipc.c',),'ivalice_exmem':('ivalice_exmem.c',),
    'ivalice_native_context':('ivalice_native_context.c',),
    'ivalice_native_schedule':('ivalice_native_schedule.c','ivalice_native_segment.c'),
    'ivalice_native_journal':('ivalice_native_journal.c',),
    'ivalice_native_exmem_stage':('ivalice_native_exmem_stage.c',),
    'ivalice_native_exmem_extension':('ivalice_native_exmem_extension.c',),
    'ivalice_native_continuation':('ivalice_native_continuation.c',),
    'ivalice_native_record_clear':('ivalice_native_record_clear.c',),
    'ivalice_native_arm_bridge':('ivalice_native_arm_bridge.c',),
    'ivalice_status_route_descriptor':('status_route_descriptor.c',),
    'ivalice_native_status_return':('ivalice_native_status_return.c',),
    'ivalice_caller_exchange_guard':('ixg6_guard.c',),
    'ivalice_native_caller_exchange':('ivalice_native_caller_exchange.c',),
    'ivalice_native_checked_bus':('ivalice_native_checked_bus.c',)}


def windows_path(value):
    return str(value).replace('\\','/').casefold()


def validate_include_search(raw,expected):
    """Exact independently derived search order, before any schema normalization."""
    wanted=[windows_path(p) for p in expected]+['%(additionalincludedirectories)']
    groups=[n for n in ET.fromstring(raw) if n.tag.endswith('}ItemDefinitionGroup')]
    if len(groups)!=4:raise ValueError('four compiler search-path configurations required')
    for group in groups:
        compilers=[n for n in group if n.tag.endswith('}ClCompile')]
        if len(compilers)!=1:raise ValueError('one compiler search-path block required')
        fields=[n for n in compilers[0] if n.tag.endswith('}AdditionalIncludeDirectories')]
        if len(fields)!=1 or fields[0].attrib or len(fields[0]) or type(fields[0].text) is not str or \
           [windows_path(p) for p in fields[0].text.split(';')]!=wanted:
            raise ValueError('exact independently authorized compiler header-search order required')
    return True


def validate_runtime_project(raw,manifest_hash,include_paths,source_paths):
    """Plain runtime role: no semantic macros, forced includes or local overrides."""
    validate_include_search(raw,include_paths)
    root=ET.fromstring(raw)
    configurations={"'$(Configuration)|$(Platform)'=='%s|x64'"%c:c for c in ('Debug','Release','MinSizeRel','RelWithDebInfo')}
    groups=[n for n in root if n.tag.endswith('}ItemDefinitionGroup')]
    if len(groups)!=4:raise ValueError('four runtime compiler configurations required')
    for group in groups:
        configuration=configurations.get(group.get('Condition'))
        if configuration is None:raise ValueError('stock runtime compiler configuration required')
        compilers=[n for n in group if n.tag.endswith('}ClCompile')]
        if len(compilers)!=1:raise ValueError('one runtime compiler block required')
        definitions=[n for n in compilers[0] if n.tag.endswith('}PreprocessorDefinitions')]
        expected=['%(PreprocessorDefinitions)','WIN32','_WINDOWS']
        if configuration!='Debug':expected.append('NDEBUG')
        expected.append('CMAKE_INTDIR="'+configuration+'"')
        if len(definitions)!=1 or definitions[0].attrib or len(definitions[0]) or \
           type(definitions[0].text) is not str or definitions[0].text.split(';')!=expected:
            raise ValueError('exact plain runtime macros required BEFORE normalization')
        # Only the already-proved plain macro set is adapted to the reusable
        # stock schema. Unknown options/forced headers/imports remain visible.
        definitions[0].text=';'.join(expected[:-1]+['IVNC_APPROVED_RUN=1',
            'IVNC_ENTRY_TOKEN="'+manifest_hash+'"',expected[-1]])
    if not inherited.compiled_entry_matches(ET.tostring(root),manifest_hash):
        raise ValueError('runtime compiler schema/override differs')
    actual=[windows_path(n.get('Include')) for n in root.iter() if n.tag.endswith('}ClCompile') and n.get('Include')]
    wanted=[windows_path(p) for p in source_paths]
    if len(actual)!=len(wanted) or set(actual)!=set(wanted):raise ValueError('exact runtime project source assignment required')
    return True


def checked_bus_read_log(raw,source,header):
    """MSVC dependency evidence from the existing private build, never a launch.
    Do not open compiler/system paths named by this log. Only the independently
    pinned ABI header is read elsewhere in build_checks.
    """
    if type(raw) is not bytes or len(raw)>256*1024:raise ValueError('bounded checked-bus compiler-read log required')
    try:lines=raw.decode('utf-16').splitlines()
    except UnicodeError:raise ValueError('UTF16 MSVC compiler-read log required')
    if not lines or any(not line for line in lines) or not lines[0].startswith('^') or \
       windows_path(lines[0])!='^'+windows_path(source) or any(line.startswith('^') for line in lines[1:]):
        raise ValueError('one exact checked-bus source compilation group required')
    abi=[line for line in lines[1:] if windows_path(line).rsplit('/',1)[-1]=='runtime_arm.h']
    if len(abi)!=1 or windows_path(abi[0])!=windows_path(header):
        raise ValueError('checked-bus ACTUALLY consumed pinned runtime header required')
    return True


def compiler_closure(reads,out,approved):
    directory=out/'cmake-build';pending=[directory/'native_caller_exchange_test.vcxproj']
    manifest_hash=sha(reads.read(out/MANIFEST))
    abi=list(directory.glob('authored-cpu-*/abi_globals.inc'))
    if len(abi)!=1:raise ValueError('one independently checked compiler ABI include directory required')
    runtime=reads.source/'recompiler/armv4t';core=reads.source/'external/arm-recomp-core/common'
    public=REPO/'runtime'
    cpu_projects={'status_return_bank':0,'caller_exchange_bank':0,'sync_bootstrap_bank':0}
    cpu_projects.update({'sync_'+b['name']:b['cpu'] for b in approved['manifest']['bank_specs']})
    expected_projects={name+'.vcxproj' for name in RUNTIME_PROJECTS}|{name+'.vcxproj' for name in cpu_projects}|{'native_caller_exchange_test.vcxproj','ZERO_CHECK.vcxproj'}
    projects,sources={},{}
    while pending:
        path=pending.pop().resolve()
        if path.name in projects:continue
        if path.parent!=directory:raise ValueError('compiler project escaped fresh build')
        if path.name not in expected_projects:raise ValueError('unapproved transitive compiler project')
        raw=reads.read(path);projects[path.name]=sha(raw)
        name=path.stem
        if name in RUNTIME_PROJECTS:
            search=[public]
            if name=='ivalice_native_checked_bus':search=[runtime,core,public]
            if name=='ivalice_native_arm_bridge':search=[runtime,core,abi[0].parent,public]
            validate_runtime_project(raw,manifest_hash,search,[public/n for n in RUNTIME_PROJECTS[name]])
        elif name in cpu_projects:
            bootstrap=name=='sync_bootstrap_bank'
            search=[Path(approved['manifest']['bootstrap']),runtime,core,public] if bootstrap else [runtime,core]
            validate_include_search(raw,search)
            previous.validate_cpu_project(raw,cpu_projects[name],out/'bootstrap_namespace.h' if bootstrap else None,manifest_hash)
        elif name=='native_caller_exchange_test':
            validate_include_search(raw,[public]);validate_entry_project(raw,manifest_hash)
        elif any(n.tag.endswith('}ClCompile') for n in ET.fromstring(raw).iter()):
            raise ValueError('utility project cannot contain C compilation metadata')
        for node in ET.fromstring(raw).iter():
            kind=node.tag.rsplit('}',1)[-1]
            if kind=='ProjectReference' and node.get('Include'):pending.append((directory/node.get('Include')).resolve())
            if kind=='ClCompile' and node.get('Include'):
                if len(node) or set(node.attrib)!={'Include'}:raise ValueError('per-file compiler override requires review')
                source=Path(node.get('Include')).resolve();inherited.read_bound(reads,source)
                sources[str(source)]=reads.inputs[str(source)]
    if set(projects)!=expected_projects:raise ValueError('complete independently derived compiler project roles required')
    expected={str((REPO/'runtime'/name).resolve()) for name in RUNTIME_SOURCES}
    expected|={str((REPO/'tests'/name).resolve()) for name in ('native_caller_exchange_harness.c','arm9_init_harness.c')}
    expected|=set(inherited.prepared.manifest_authority(reads.root,out,approved['predecessor'],
        approved['catalog'],approved['authority_inputs'])['compiled_inputs'])
    expected|={str((out/name).resolve()) for name in ('native_delay_cases.c','native_protocol_cases.c',
        'native_post_sync_cases.c','native_exmem_cases.c','native_record_clear_cases.c','native_status_return_cases.c',
        'native_caller_exchange_cases.c')}
    expected|={str((out/'banks'/(b['name']+suffix)).resolve()) for b in approved['manifest']['bank_specs']
        for suffix in ('.c','_dispatch.c','_identity.c')}
    for folder,name in (('route-bank','status_return_arm9'),('exchange-bank','caller_exchange_arm9')):
        expected|={str((out/folder/(name+suffix)).resolve()) for suffix in ('.c','_dispatch.c','_identity.c')}
    if set(sources)!=expected:raise ValueError('complete transitive compiler source path set differs from authority')
    return projects,sources


def validate_entry_project(raw,manifest_hash):
    configurations={"'$(Configuration)|$(Platform)'=='%s|x64'"%c:c for c in ('Debug','Release','MinSizeRel','RelWithDebInfo')}
    groups=[n for n in ET.fromstring(raw) if n.tag.endswith('}ItemDefinitionGroup')]
    if len(groups)!=4:raise ValueError('exact four entry compiler configurations required')
    for group in groups:
        configuration=configurations.get(group.get('Condition'))
        if configuration is None:raise ValueError('stock entry configuration required')
        compilers=[n for n in group if n.tag.endswith('}ClCompile')]
        if len(compilers)!=1:raise ValueError('one entry compiler block required')
        definitions=[n.text for n in compilers[0] if n.tag.endswith('}PreprocessorDefinitions')]
        expected=['%(PreprocessorDefinitions)','WIN32','_WINDOWS']
        if configuration!='Debug':expected.append('NDEBUG')
        expected+=['IVNX_APPROVED_RUN=1','IVNX_ENTRY_TOKEN="'+manifest_hash+'"','CMAKE_INTDIR="'+configuration+'"']
        if len(definitions)!=1 or type(definitions[0]) is not str or definitions[0].split(';')!=expected:
            raise ValueError('exact actual IVNX entry gate/token macros required BEFORE normalization')
    normalized=raw.replace(b'IVNX_APPROVED_RUN',b'IVNC_APPROVED_RUN').replace(b'IVNX_ENTRY_TOKEN',b'IVNC_ENTRY_TOKEN')
    if not inherited.compiled_entry_matches(normalized,manifest_hash):raise ValueError('entry compiler schema/override differs')
    return True


def build_checks(reads,out,approved):
    directory=out/'cmake-build';exe=directory/'Release/native_caller_exchange_test.exe';raw=reads.read(exe)
    if len(raw)<64:raise ValueError('linked Windows image absent')
    offset=struct.unpack_from('<I',raw,0x3c)[0]
    if raw[:2]!=b'MZ' or raw[offset:offset+6]!=b'PE\0\0\x64\x86':raise ValueError('Windows AMD64 image required')
    cache=reads.read(directory/'CMakeCache.txt').decode().replace('\\','/').replace('\r\n','\n')
    for option in ('SYNC','DELAY','PROTOCOL','POST_SYNC','EXMEM','LEAF','MEMORY','PAIR','INIT','RECORD_CLEAR','STATUS_RETURN','CALLER_EXCHANGE'):
        wanted=out.as_posix() if option=='CALLER_EXCHANGE' else ''
        if 'IVALICE_PRIVATE_%s_DIR:PATH=%s\n'%(option,wanted) not in cache:raise ValueError('exclusive private target selection differs')
    if 'IVALICE_CALLER_EXCHANGE_ENABLE_RUN:BOOL=ON\n' not in cache or any('IVALICE_%s_ENABLE_RUN:BOOL=OFF\n'%name not in cache for name in ('RECORD_CLEAR','STATUS_RETURN')):
        raise ValueError('new gate must be ON; both historical gates must remain OFF')
    manifest_hash=sha(reads.read(out/MANIFEST));validate_entry_project(reads.read(directory/'native_caller_exchange_test.vcxproj'),manifest_hash)
    projects,sources=compiler_closure(reads,out,approved)
    includes=list(directory.glob('authored-cpu-*/abi_globals.inc'))
    if len(includes)!=1:raise ValueError('one bridge ABI include required')
    header=reads.source/'recompiler/armv4t/runtime_arm.h'
    expected=inherited.abi_globals(reads.read(header,approved['predecessor']['upstream_headers'][str(header.resolve())],'source').decode())
    abi=reads.read(includes[0])
    if abi.decode().replace('\r\n','\n')!=expected:raise ValueError('compiled bridge ABI differs')
    logs=list((directory/'ivalice_native_checked_bus.dir/Release').rglob('CL.read.1.tlog'))
    if len(logs)!=1:raise ValueError('one actual checked-bus compiler dependency log required')
    dependency=reads.read(logs[0]);source=REPO/'runtime/ivalice_native_checked_bus.c'
    checked_bus_read_log(dependency,source,header)
    return exe,{'projects':projects,'compiled_sources':sources,'abi_include':str(includes[0]),'abi_sha256':sha(abi),
        'checked_bus_compiler_reads':{'file':str(logs[0]),'sha256':sha(dependency),
            'source':str(source),'runtime_header':str(header),'runtime_header_sha256':reads.inputs[str(header.resolve())]},
        'executable':str(exe),'executable_sha256':sha(raw),'cache_sha256':sha(reads.read(directory/'CMakeCache.txt')),
        'manifest_sha256':manifest_hash}


def build(args):
    if os.name!='nt':raise ValueError('fresh image compilation proof currently Windows only')
    before,reads,approved,_,out=verified(args)
    cmake=Path(args.cmake).resolve() if args.cmake else None
    if cmake is None or cmake.name.lower()!='cmake.exe' or inherited.prepared.inside(cmake,REPO) or inherited.prepared.inside(cmake,reads.root):
        raise ValueError('existing installed CMake required')
    directory=out/'cmake-build'
    if directory.exists() or (out/'build-record-private.json').exists():raise ValueError('preserve prior build attempt')
    command=[str(cmake),'--preset','windows','-B',str(directory),'-DIVALICE_BUILD_UPSTREAM_TOOLS=ON',
        '-DIVALICE_BUILD_TRANSLATED_CPU_TESTS=ON','-DIVALICE_UPSTREAM_SOURCE_DIR='+str(reads.source),
        '-DIVALICE_PRIVATE_CALLER_EXCHANGE_DIR='+str(out),'-DIVALICE_CALLER_EXCHANGE_ENABLE_RUN=ON',
        '-DIVALICE_RECORD_CLEAR_ENABLE_RUN=OFF','-DIVALICE_STATUS_RETURN_ENABLE_RUN=OFF']
    command+=['-DIVALICE_PRIVATE_'+name+'_DIR=' for name in ('SYNC','DELAY','PROTOCOL','POST_SYNC','EXMEM','LEAF','MEMORY','PAIR','INIT','RECORD_CLEAR','STATUS_RETURN')]
    reads.stable();stable(before)
    inherited.prepared.tool({},'cmake',command,out/'configure-private.log',180)
    reads.stable();stable(before)
    inherited.prepared.tool({},'cmake',[str(cmake),'--build',str(directory),'--config','Release','--parallel','2',
        '--target','native_caller_exchange_test','--','/nr:false'],out/'build-private.log',180)
    _,details=build_checks(reads,out,approved)
    record={'schema':1,'profile':PROFILE,'source_snapshot':before,**details,'configure_exit':0,'build_exit':0,
        'jobs':2,'run_gate':'enabled','original_execution':False,
        'configure_log_sha256':sha((out/'configure-private.log').read_bytes()),'build_log_sha256':sha((out/'build-private.log').read_bytes())}
    reads.stable();stable(before);write_json(out/'build-record-private.json',record)
    print(json.dumps({'compilation':'PASS','link':'PASS','original_execution':False,'live_gate':'UNSATISFIED',
                      'executable_sha256':details['executable_sha256']}))


def verify(args):
    before,reads,approved,_,out=verified(args);record=reads.load(out/'build-record-private.json')
    exe,details=build_checks(reads,out,approved)
    expected={'schema':1,'profile':PROFILE,'source_snapshot':before,**details,'configure_exit':0,'build_exit':0,
        'jobs':2,'run_gate':'enabled','original_execution':False,
        'configure_log_sha256':sha(reads.read(out/'configure-private.log')),'build_log_sha256':sha(reads.read(out/'build-private.log'))}
    if not same(record,expected):raise ValueError('complete typed image/project/ABI/build binding differs')
    reads.stable();stable(before)
    checked={**reads.inputs,**{str((REPO/name).resolve()):digest for name,digest in {**before['python']['sources'],**before['support']}.items()}}
    return exe,checked,details['manifest_sha256'],approved


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','source','experiment'):parser.add_argument('--'+name,type=Path,required=True)
    parser.add_argument('--cmake',type=Path);parser.add_argument('--stage',choices=('generate','prepare','build','verify-source','verify'),required=True)
    args=parser.parse_args()
    if args.stage in ('generate','prepare','build'):{'generate':generate,'prepare':prepare,'build':build}[args.stage](args)
    elif args.stage=='verify':
        _,checked,_,_=verify(args);print(json.dumps({'metadata_verified':True,'identities':len(checked),'original_execution':False,'live_gate':'UNSATISFIED'}))
    else:
        verified(args);print(json.dumps({'source_contract':'PASS','original_execution':False,'live_gate':'UNSATISFIED'}))


if __name__=='__main__':main()
