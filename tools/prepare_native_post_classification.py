"""Fresh fixed post-classification NOTRUN package. NEVER launches original code."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import xml.etree.ElementTree as ET
import prepare_native_result_classification as old
import prepare_native_caller_exchange as previous
import prepare_authored_post_classification as authored
import result_classification_attempt as attempt_control
from post_classification_profile import derive,package_c,check_private_emission,SCOPE
from reference_source_guard import capture
from record_clear_profile import same,strict_json

REPO=Path(__file__).resolve().parents[1]
inherited=old.inherited
sha=old.sha
write_json=old.write_json
PROFILE='native-post-classification-notrun-v1'
MANIFEST='native-post-classification-experiment-private.json'
HISTORY='native-result-classification-prepare-20261104-02'
GENERATION='native-post-classification-generate-20261105-02'
GENERATION_SHA='89c6029da167f55d7c9eb842c47780939a98383d2b44a4a7b02fe5d7d4774a65'  # Fresh exact-rendered generation receipt, pinned after closure/generation.
SOURCE_REPORT='retained-post-classification-guards-20261104-01/expanded-source-bindings-private.json'
SOURCE_SHA='1ea68957edfa3d42ad94348edeb66d2ef52af5fa82040f529fc4c969fb7256fe'
HISTORY_PINS={old.MANIFEST:'b04e69bc260f9f9822a52f1a17452cfc148a7f4cbe849176aa3f9b71c126f151',
    'source-contract-private.json':'53cf4f062d7f698f3dacb69eb633ef915f628b475e8f25177c72c217be47bd09',
    'build-record-private.json':'6fad78ec1cea2fcec937beb4fdc71624b0fce6fdc319b4dc6d29373ebc2d6d96',
    'admission-frozen-private.json':'bc5651cb0d5a6d28e3bb690bb78dd0904a020306dc699ffb0a19385e7283d5ce',
    'execution-seal-private.json':'5d71294d137970f2fcb6e57dd1e0e2dbcaa79fcf99a0d240bc546f417041a3e4',
    'execution-result-private.json':'896c07ba6039725366fc5155aa89181b099200bcabcb4c81aa8da5285db405cb',
    'native-execution-private.log':'239f6ff71c7d2bb710f5f507307bab7f40db8b067abecbde96f490365b0d74b2'}
ARCHIVE=REPO/'build/emission-token-checker-01/generation-public-snapshot-02'
ROOTS=('tools/prepare_native_post_classification.py','tools/check_native_post_classification.py',
    'tools/run_native_post_classification.py','tools/prepare_authored_post_classification.py',
    'tools/post_classification_profile.py','tests/test_post_classification.py','tests/check_post_witness.py',
    'tests/test_rendered_emission.py','tests/rendered_source_vectors.py')

def snapshot():
    authored.checked_route_policy()
    prior=old.snapshot();support=dict(prior['support'])
    for name in ('CMakeLists.txt','.gitattributes','runtime/ivalice_native_post_classification.h',
        'runtime/ivalice_native_post_classification.c','tests/native_post_classification_harness.c',
        'tests/post_classification_entry.inc','tests/post_classification_witness.inc','tests/post_classification_test.c',
        'tests/fixtures/post-classification-v1/source.inc','tests/fixtures/post-classification-v1/oracle.inc',
        'tests/fixtures/post-classification-v1/accounting.json','tests/fixtures/post-classification-v2/accounting.json',
        'tests/fixtures/result-classification-v2/accounting.json'):
        support[name]=sha((REPO/name).read_bytes())
    return {'python':capture(REPO,tuple(dict.fromkeys(ROOTS+tuple(prior['python']['roots'])))),'support':support}

def stable(before):
    if snapshot()!=before:raise ValueError('complete post-classification source closure changed')

def authority(args,before):
    reads,approved,_,old219,data219=old.authority(args,old.snapshot())
    generated=old.generated_authority(reads,data219)
    directory=reads.root/'FunctionProbes'/HISTORY
    records={n:reads.load(directory/n,h) for n,h in HISTORY_PINS.items() if not n.endswith('.log')}
    manifest=records[old.MANIFEST];contract=records['source-contract-private.json']
    if not same(contract['authority'],data219) or contract['copied_files']!=old219['required_files']:
        raise ValueError('accepted221 immutable classification producer authority differs')
    expected=dict(old219['required_files']);expected.update({'classification-bank/'+n:h for n,h in generated['files'].items()})
    expected['native_result_classification_cases.c']=sha(old.cases(data219,old219).replace('\n',os.linesep).encode())
    if manifest['required_files']!=expected or manifest['scope']!=old.SCOPE:raise ValueError('exact accepted221 prefix file set differs')
    historical={**manifest['source_snapshot']['python']['sources'],**manifest['source_snapshot']['support']}
    archive=REPO/'build/result-classification-package-01'/ (HISTORY+'-public-snapshot')
    if len(historical)!=212 or {p.relative_to(archive).as_posix() for p in archive.rglob('*') if p.is_file()}!=set(historical):
        raise ValueError('immutable accepted221 212-source archive required')
    for n,h in historical.items():reads.read(archive/n,h,'public')
    admission=records['admission-frozen-private.json'];seal=records['execution-seal-private.json'];result=records['execution-result-private.json']
    if len(admission['checked'])!=2378 or seal['checked']!=admission['checked']:raise ValueError('accepted221 2378 immutable identities required')
    # Windows spelling is case-insensitive. Map each old public identity to its
    # immutable accepted source epoch; never rebind a consumed image to new code.
    names={previous.windows_path(REPO/n):n for n in historical}
    for n,h in admission['checked'].items():
        name=names.get(previous.windows_path(n));path=Path(n).resolve()
        if name:
            if historical[name]!=h:raise ValueError('accepted221 historical source identity differs')
            path=archive/name
        inherited.read_bound(reads,path,h)
    from run_native_result_classification import exact_outcomes
    raw=reads.read(directory/'native-execution-private.log',HISTORY_PINS['native-execution-private.log'])
    if type(result['exit_code']) is not int or result['exit_code']!=0 or result['timed_out'] is not False or \
       result['native_verified'] is not True or result['actual_live_gate']!='PASS' or result['control_synced'] is not True or \
       result['control_error'] is not None or not same(result['outcome_rows'],exact_outcomes(raw,approved)):
        raise ValueError('accepted221 retained full successful result/log required')
    control=manifest['attempt_control'];state,consumed=attempt_control.inspect(directory,control)
    if state!='CONSUMED' or not same(consumed,seal['control_consumption']):raise ValueError('accepted221 consumed durable authority required')
    report=reads.load(reads.root/'FunctionProbes'/SOURCE_REPORT,SOURCE_SHA)
    p=derive(report,data219['profile'])
    if report['source']!=data219['source_mapping']:raise ValueError('same retained main-image identity required')
    image=reads.read(report['source']['file'],report['source']['sha256'])
    if len(image)!=report['source']['size']:raise ValueError('retained source extent differs')
    for row in report['facts']:
        offset=row['pc']-report['source']['base']
        if not 0<=offset<=len(image)-4 or struct.unpack_from('<I',image,offset)[0]!=row['word']:raise ValueError('retained25-word source ledger differs')
    origin=[list(t) for t in data219['origin_targets']]
    for pc in data219['profile']['pc']+data219['profile']['stop']:
        target=[0,pc,0,31]
        if target not in origin:origin.append(target)
    reads.stable();stable(before)
    return reads,approved,directory,manifest,{'profile':p,'origin_targets':origin,'source_mapping':report['source'],
        'generator':data219['generator'],'accepted221_manifest_sha256':HISTORY_PINS[old.MANIFEST],
        'accepted221_result_sha256':HISTORY_PINS['execution-result-private.json'],'source_report_sha256':SOURCE_SHA,
        'actual221_gate':'UNSATISFIED','actual_W_supplied':False,'static_facts_cumulative':25,'fact_cap':32}

def verify_emission(reads,directory,reference,data):
    p=data['profile'];body=reads.read(directory/'post_classification_arm9.c').decode()
    dispatch=reads.read(directory/'post_classification_arm9_dispatch.c').decode()
    inherited.prepared.generated_bank(body,dispatch,{pc:(w,0) for pc,w in zip(p['pc'],p['words'])})
    text=reads.read(reference/'authored_cpu0.c').decode();authored.check_emission(text)
    check_private_emission(body,text,p)

def generate(args):
    before=snapshot();reads,_,_,_,data=authority(args,before)
    out=inherited.prepared.private_path(reads.root,args.experiment)
    if out!=reads.root/'FunctionProbes'/GENERATION or out.exists() or ARCHIVE.exists():raise ValueError('fresh designated generation/source archive required')
    ARCHIVE.mkdir()
    for n,h in {**before['python']['sources'],**before['support']}.items():
        raw=(REPO/n).read_bytes()
        if sha(raw)!=h:raise ValueError('generation source drift')
        dst=ARCHIVE/n;dst.parent.mkdir(parents=True,exist_ok=True);dst.write_bytes(raw)
    out.mkdir();reference=out/'reference-authored';authored.main(reads.source,reference)
    bank=out/'post-bank';bank.mkdir();p=data['profile'];mapping=data['source_mapping'];name='post_classification_arm9'
    image=reads.read(mapping['file'],mapping['sha256']);(bank/(name+'.bin')).write_bytes(image)
    config='[program]\nname="bounded record update and interrupt restoration"\nid="%s"\ncpu="arm9"\nload_address=%d\nsize=%d\nentry_pc=%d\nauthoritative_entry_points=true\n[identity]\nsha1="%s"\n'%(name,mapping['base'],len(image),p['pc'][0],hashlib.sha1(image).hexdigest())
    for pc in p['pc']:config+='[[entry_point]]\naddr=%d\nmode="arm"\nname="instruction_%08x"\nsize=4\n'%(pc,pc)
    (bank/(name+'.toml')).write_text(config,encoding='utf-8')
    inherited.prepared.tool(data['generator'],'generator',[data['generator']['path'],'--config',str(bank/(name+'.toml')),
        '--bin',str(bank/(name+'.bin')),'--out',str(bank),'--bank',name,'--validate-live-bytes','--inline-leaf-max-insns','0'],bank/(name+'-translation-private.log'),60)
    (bank/(name+'_identity.c')).write_text('#include "runtime_arm.h"\n_Static_assert(NDS_STATIC_CPU==0,"compiled CPU identity");\nunsigned post_classification_arm9_static_cpu(void){return NDS_STATIC_CPU;}\n',encoding='utf-8')
    verify_emission(reads,bank,reference,data);reads.stable();stable(before)
    write_json(out/'generation-private.json',{'schema':1,'profile':PROFILE,'scope':SCOPE,'authority':data,'source_snapshot':before,
        'inputs':dict(reads.inputs),'files':{f.name:sha(f.read_bytes()) for f in bank.iterdir() if f.is_file()},
        'reference_files':{f.name:sha(f.read_bytes()) for f in reference.iterdir() if f.is_file()},'original_execution':False,'actual221_gate':'UNSATISFIED'})
    print(json.dumps({'static_generation':'PASS','functions':21,'successors_generated':False,'receipt_sha256':sha((out/'generation-private.json').read_bytes()),'original_execution':False}))

def generated_authority(reads,data):
    if not GENERATION_SHA:raise ValueError('completed generation receipt needs independent pin')
    out=reads.root/'FunctionProbes'/GENERATION;receipt=reads.load(out/'generation-private.json',GENERATION_SHA)
    if not same(receipt['authority'],data) or receipt['scope']!=SCOPE or receipt['original_execution'] is not False:raise ValueError('generation authority differs')
    historical={**receipt['source_snapshot']['python']['sources'],**receipt['source_snapshot']['support']}
    if {p.relative_to(ARCHIVE).as_posix() for p in ARCHIVE.rglob('*') if p.is_file()}!=set(historical):raise ValueError('exact generation epoch archive required')
    for n,h in historical.items():reads.read(ARCHIVE/n,h,'public')
    for folder,key in [('post-bank','files'),('reference-authored','reference_files')]:
        directory=out/folder
        if {f.name for f in directory.iterdir() if f.is_file()}!=set(receipt[key]):raise ValueError('exact generated/reference files required')
        for n,h in receipt[key].items():reads.read(directory/n,h)
    verify_emission(reads,out/'post-bank',out/'reference-authored',data);return receipt

def cases(data,prior):
    peers=[b['name'] for b in prior['bank_specs'] if b['cpu']==1]
    if len(peers)!=3:raise ValueError('accepted peer identity group differs')
    return package_c(data['profile'],data['origin_targets'],peers)

def contract(before,data,reads,prior,gate,control):
    return {'schema':1,'profile':PROFILE,'scope':SCOPE,'source_snapshot':before,'authority':data,'inputs':dict(reads.inputs),
        'copied_files':prior['required_files'],'original_execution':False,'live_gate':'UNSATISFIED','entry_gate':gate,'run_permission':'OFF','attempt_control':control}

def manifest_for(out,before,data,prior,generated,gate,control):
    required=dict(prior['required_files']);required.update({'post-bank/'+n:h for n,h in generated['files'].items()})
    required['native_post_classification_cases.c']=sha(cases(data,prior).replace('\n',os.linesep).encode())
    return {'schema':1,'profile':PROFILE,'scope':SCOPE,'run_gate':gate,'run_permission':'OFF','original_execution':False,
        'live_gate':'UNSATISFIED','source_snapshot':before,'attempt_control':control,'bootstrap':prior['bootstrap'],
        'legacy_cases':prior['legacy_cases'],'banks':str(out/'banks'),'bank_specs':prior['bank_specs'],'required_files':required,
        'generation_receipt_sha256':GENERATION_SHA,'accepted221_manifest_sha256':HISTORY_PINS[old.MANIFEST],
        'source_contract_sha256':sha((out/'source-contract-private.json').read_bytes())}

def prepare(args):
    before=snapshot();reads,_,old_dir,prior,data=authority(args,before);generated=generated_authority(reads,data)
    out=inherited.prepared.private_path(reads.root,args.experiment);archive=REPO/'build/post-classification-01'/(out.name+'-public-snapshot')
    if out.exists() or archive.exists():raise ValueError('fresh candidate/source archive required')
    archive.mkdir()
    for n,h in {**before['python']['sources'],**before['support']}.items():
        raw=(REPO/n).read_bytes()
        if sha(raw)!=h:raise ValueError('package source drift')
        dst=archive/n;dst.parent.mkdir(parents=True,exist_ok=True);dst.write_bytes(raw)
    control=attempt_control.initialize_new_candidate(out)
    for n,h in prior['required_files'].items():
        dst=out/n;dst.parent.mkdir(parents=True,exist_ok=True);dst.write_bytes(reads.read(old_dir/n,h))
    (out/'post-bank').mkdir();origin=reads.root/'FunctionProbes'/GENERATION/'post-bank'
    for n,h in generated['files'].items():(out/'post-bank'/n).write_bytes(reads.read(origin/n,h))
    (out/'native_post_classification_cases.c').write_text(cases(data,prior),encoding='utf-8')
    write_json(out/'source-contract-private.json',contract(before,data,reads,prior,args.entry_gate,control))
    write_json(out/MANIFEST,manifest_for(out,before,data,prior,generated,args.entry_gate,control));reads.stable();stable(before)
    print(json.dumps({'source_contract':'PASS','original_execution':False,'live_gate':'UNSATISFIED','run_permission':'OFF'}))

def verified(args):
    before=snapshot();reads,approved,_,prior,data=authority(args,before);generated=generated_authority(reads,data)
    out=inherited.prepared.private_path(reads.root,args.experiment);saved=reads.load(out/'source-contract-private.json');control=saved.get('attempt_control')
    attempt_control.prefix(control);expected=contract(before,data,reads,prior,args.entry_gate,control)
    expected['inputs'].pop(str((out/'source-contract-private.json').resolve()),None)
    if not same(saved,expected):raise ValueError('fresh source contract differs')
    manifest=reads.load(out/MANIFEST)
    if not same(manifest,manifest_for(out,before,data,prior,generated,args.entry_gate,control)):raise ValueError('fresh gated manifest differs')
    for n,h in manifest['required_files'].items():reads.read(out/n,h)
    attempt_control.inspect(out,control);reads.stable();stable(before)
    return before,reads,{'inherited':approved,'profile':data['profile'],'manifest_sha256':sha((out/MANIFEST).read_bytes())},manifest,out


RUNTIME_PROJECTS = dict(old.RUNTIME_PROJECTS)
RUNTIME_PROJECTS['ivalice_native_post_classification']=('ivalice_native_post_classification.c',)


def stock_project(raw, strict=False):
    """Prove/remove only known nonsemantic new-CMake/strict-warning differences."""
    root=ET.fromstring(raw);count=0
    for group in list(root):
        if group.tag.endswith('}PropertyGroup') and any(n.tag.endswith('}ResolveNugetPackages') for n in group):
            if group.attrib or len(group)!=1 or group[0].attrib or len(group[0]) or group[0].text!='false':
                raise ValueError('only stock disabled NuGet property allowed')
            root.remove(group);count+=1
    if count>1:raise ValueError('duplicate NuGet property')
    groups=[n for n in root if n.tag.endswith('}ItemDefinitionGroup')]
    if strict:
        if len(groups)!=4:raise ValueError('four strict compiler groups required')
        for group in groups:
            compilers=[n for n in group if n.tag.endswith('}ClCompile')]
            if len(compilers)!=1:raise ValueError('one strict compiler block required')
            flags=[n for n in compilers[0] if n.tag.endswith('}TreatWarningAsError')]
            if len(flags)!=1 or flags[0].attrib or len(flags[0]) or flags[0].text!='true':
                raise ValueError('new guard strict warnings must stay enabled')
            compilers[0].remove(flags[0])
    return ET.tostring(root)


def validate_entry(raw, manifest_hash, gate):
    root=ET.fromstring(stock_project(raw))
    configurations={"'$(Configuration)|$(Platform)'=='%s|x64'"%c:c for c in ('Debug','Release','MinSizeRel','RelWithDebInfo')}
    groups=[n for n in root if n.tag.endswith('}ItemDefinitionGroup')]
    if len(groups)!=4:raise ValueError('four entry compiler configurations required')
    for group in groups:
        config=configurations.get(group.get('Condition'))
        if config is None:raise ValueError('stock entry condition required')
        blocks=[n for n in group if n.tag.endswith('}ClCompile')]
        if len(blocks)!=1:raise ValueError('one entry compiler block required')
        fields=[n for n in blocks[0] if n.tag.endswith('}PreprocessorDefinitions')]
        expected=['%(PreprocessorDefinitions)','WIN32','_WINDOWS']+([] if config=='Debug' else ['NDEBUG'])
        if gate not in ('disabled','guarded'):raise ValueError('known entry gate required')
        gate_fields=['IVNP_APPROVED_RUN=0'] if gate=='disabled' else ['IVNP_APPROVED_RUN=1','IVNP_ENTRY_TOKEN="'+manifest_hash+'"']
        if len(fields)!=1 or fields[0].attrib or len(fields[0]) or \
                (fields[0].text or '').split(';')!=expected+gate_fields+['CMAKE_INTDIR="'+config+'"']:
            raise ValueError('exact IVNR setting/token must match declared entry variant')
        fields[0].text=';'.join(expected+['IVNC_APPROVED_RUN=1','IVNC_ENTRY_TOKEN="'+manifest_hash+'"','CMAKE_INTDIR="'+config+'"'])
    if not inherited.compiled_entry_matches(ET.tostring(root),manifest_hash):
        raise ValueError('closed disabled entry compiler schema differs')


def validate_disabled_entry(raw, manifest_hash):
    return validate_entry(raw,manifest_hash,'disabled')


def validate_guarded_entry(raw, manifest_hash):
    return validate_entry(raw,manifest_hash,'guarded')


def validate_role_source_groups(expected_by_role, parsed_by_role):
    """Pure Windows metadata seam: role->set[str], role->dict[source,opaque].

    Exact roles and per-role primary sources, with one owning role per source.
    Does not read paths or validate compiler settings/header/hash provenance.
    dependency_groups already rejects duplicate primary groups before this call.
    """
    if type(expected_by_role) is not dict or type(parsed_by_role) is not dict or set(expected_by_role)!=set(parsed_by_role):
        raise ValueError('exact compiler role keys required')
    owners=set()
    for role,expected in expected_by_role.items():
        if type(role) is not str or type(expected) not in (set,frozenset) or type(parsed_by_role[role]) is not dict:
            raise ValueError('typed role/source sets and parsed group maps required')
        observed=list(parsed_by_role[role])
        if any(type(n) is not str or not n for n in list(expected)+observed):raise ValueError('source names required')
        wanted={previous.windows_path(n) for n in expected};actual={previous.windows_path(n) for n in observed}
        if len(wanted)!=len(expected) or len(actual)!=len(observed) or actual!=wanted or owners&wanted:
            raise ValueError('exact unique per-role source ownership required')
        owners|=wanted
    return True


def validated_project_reference(reference, directory, roles):
    """Validate even repeated references BEFORE deduplication or acquisition.

    Reject a foreign lexical path before resolving it. Only the exact canonical
    <approved-directory>/<known-role>.vcxproj identity can enter the walk.
    """
    directory=Path(os.path.abspath(directory));path=Path(os.path.abspath(reference))
    role=path.stem
    if path.parent!=directory or role not in roles or path.name!=role+'.vcxproj':
        raise ValueError('exact authorized compiler project path required')
    canonical_directory=directory.resolve();canonical=path.resolve()
    if canonical_directory!=directory or canonical!=directory/(role+'.vcxproj'):
        raise ValueError('redirected compiler project path refused')
    return canonical,role


def compiler_closure(reads,out,manifest):
    directory=out/'cmake-build';name='native_post_classification_test'
    manifest_hash=sha(reads.read(out/MANIFEST));public=REPO/'runtime'
    runtime=reads.source/'recompiler/armv4t';core=reads.source/'external/arm-recomp-core/common'
    abi=list(directory.glob('authored-result-classification-*/abi_globals.inc'))
    if len(abi)!=1:raise ValueError('one focused bridge ABI directory required')
    cpus={'status_return_bank':0,'caller_exchange_bank':0,'result_classification_bank':0,'post_classification_bank':0,'sync_bootstrap_bank':0}
    cpus.update({'sync_'+b['name']:b['cpu'] for b in manifest['bank_specs']})
    roles=set(RUNTIME_PROJECTS)|set(cpus)|{name,'ZERO_CHECK'}
    assignments={role:{str((public/n).resolve()) for n in paths} for role,paths in RUNTIME_PROJECTS.items()}
    for role in cpus:
        if role=='sync_bootstrap_bank':
            assignments[role]={str((Path(manifest['bootstrap'])/n).resolve()) for n in ('native_arm9_init.c','native_arm9_init_dispatch.c')}
            assignments[role].add(str((REPO/'tests/arm9_init_harness.c').resolve()))
        else:
            folder,stem=('banks',role[5:]) if role.startswith('sync_') else {
                'status_return_bank':('route-bank','status_return_arm9'),
                'caller_exchange_bank':('exchange-bank','caller_exchange_arm9'),
                'result_classification_bank':('classification-bank','result_classification_arm9'),
                'post_classification_bank':('post-bank','post_classification_arm9')}[role]
            assignments[role]={str((out/folder/(stem+suffix)).resolve()) for suffix in ('.c','_dispatch.c','_identity.c')}
    assignments[name]={str((REPO/'tests/native_post_classification_harness.c').resolve()),str(Path(manifest['legacy_cases']).resolve())}
    assignments[name]|={str((out/n).resolve()) for n in ('native_delay_cases.c','native_protocol_cases.c','native_post_sync_cases.c',
        'native_exmem_cases.c','native_record_clear_cases.c','native_status_return_cases.c','native_caller_exchange_cases.c','native_result_classification_cases.c','native_post_classification_cases.c')}
    assignments['ZERO_CHECK']=set()
    projects={};sources={};observed_roles={};pending=[directory/(name+'.vcxproj')]
    visited=set();role_paths={}
    while pending:
        path,role=validated_project_reference(pending.pop(),directory,roles)
        if role in role_paths and role_paths[role]!=path:
            raise ValueError('same compiler role references different projects')
        role_paths[role]=path
        if path in visited:continue
        visited.add(path)
        raw=reads.read(path);projects[role]=sha(raw)
        if role in RUNTIME_PROJECTS:
            search=[runtime,core,abi[0].parent,public] if role=='ivalice_classification_authored_bridge' else [public]
            previous.validate_runtime_project(stock_project(raw,role=='ivalice_result_classification'),manifest_hash,
                search,[public/n for n in RUNTIME_PROJECTS[role]])
        elif role in cpus:
            bootstrap=role=='sync_bootstrap_bank'
            previous.validate_include_search(raw,[Path(manifest['bootstrap']),runtime,core,public] if bootstrap else [runtime,core])
            previous.previous.validate_cpu_project(stock_project(raw),cpus[role],out/'bootstrap_namespace.h' if bootstrap else None,manifest_hash)
        elif role==name:
            previous.validate_include_search(raw,[public]);validate_entry(raw,manifest_hash,manifest['run_gate'])
        elif any(n.tag.endswith('}ClCompile') for n in ET.fromstring(raw).iter()):
            raise ValueError('utility project cannot compile C')
        observed=set()
        for node in ET.fromstring(raw).iter():
            kind=node.tag.rsplit('}',1)[-1]
            if kind=='ProjectReference' and node.get('Include'):pending.append(directory/node.get('Include'))
            if kind=='ClCompile' and node.get('Include'):
                if len(node) or set(node.attrib)!={'Include'}:raise ValueError('per-file compiler override refused')
                source=Path(node.get('Include')).resolve();inherited.read_bound(reads,source);sources[str(source)]=reads.inputs[str(source)]
                if str(source) in observed:raise ValueError('duplicate role source path')
                observed.add(str(source))
        if observed!=assignments[role]:raise ValueError('exact per-role compiler source assignment differs')
        observed_roles[role]={source:None for source in observed}
    if set(projects)!=roles:raise ValueError('complete independent compiler role set differs')
    validate_role_source_groups(assignments,observed_roles)
    expected={str((public/n).resolve()) for values in RUNTIME_PROJECTS.values() for n in values}
    expected|={str((REPO/'tests'/n).resolve()) for n in ('native_post_classification_harness.c','arm9_init_harness.c')}
    # All source paths copied from the immutable prefix are checked explicitly.
    expected|={str((out/n).resolve()) for n in manifest['required_files'] if n.endswith('.c')}
    # Legacy/bootstrap sources remain in their accepted retained locations.
    expected.add(str(Path(manifest['legacy_cases']).resolve()))
    expected|={str((Path(manifest['bootstrap'])/n).resolve()) for n in ('native_arm9_init.c','native_arm9_init_dispatch.c')}
    if set(sources)!=expected:raise ValueError('exact transitive compiler source path set differs')
    return projects,sources,abi[0],assignments


def dependency_groups(raw):
    if type(raw) is not bytes or len(raw)>2*1024*1024:raise ValueError('bounded compiler dependency record required')
    try:lines=raw.decode('utf-16').splitlines()
    except UnicodeError:raise ValueError('UTF16 MSVC dependency record required')
    groups={};current=None
    for line in lines:
        if not line:raise ValueError('empty compiler dependency line')
        if line.startswith('^'):
            current=previous.windows_path(line[1:])
            if current in groups or '|' in current:raise ValueError('one source per dependency group required')
            groups[current]=[]
        elif current is None:raise ValueError('dependency group header required')
        else:groups[current].append(line)
    return groups


def build_checks(reads,out,manifest):
    directory=out/'cmake-build';exe=directory/'Release/native_post_classification_test.exe'
    raw=reads.read(exe)
    if len(raw)<64:raise ValueError('linked image absent')
    offset=struct.unpack_from('<I',raw,0x3c)[0]
    if raw[:2]!=b'MZ' or raw[offset:offset+6]!=b'PE\0\0\x64\x86':raise ValueError('Windows AMD64 image required')
    cache=reads.read(directory/'CMakeCache.txt').decode().replace('\\','/').replace('\r\n','\n')
    for option in ('SYNC','DELAY','PROTOCOL','POST_SYNC','EXMEM','LEAF','MEMORY','PAIR','INIT','RECORD_CLEAR','STATUS_RETURN','CALLER_EXCHANGE','RESULT_CLASSIFICATION','POST_CLASSIFICATION'):
        wanted=out.as_posix() if option=='POST_CLASSIFICATION' else ''
        if 'IVALICE_PRIVATE_%s_DIR:PATH=%s\n'%(option,wanted) not in cache:raise ValueError('exclusive private selection differs')
    for option in ('RECORD_CLEAR','STATUS_RETURN','CALLER_EXCHANGE','RESULT_CLASSIFICATION'):
        if 'IVALICE_%s_ENABLE_RUN:BOOL=OFF\n'%option not in cache:raise ValueError('all historical original run gates must be OFF')
    if manifest['run_gate'] not in ('disabled','guarded') or manifest['run_permission']!='OFF':raise ValueError('NOTRUN permission required')
    enabled='ON' if manifest['run_gate']=='guarded' else 'OFF'
    if 'IVALICE_POST_CLASSIFICATION_ENABLE_RUN:BOOL='+enabled+'\n' not in cache:raise ValueError('exact declared compile-time entry variant required')
    for option,value in [('IVALICE_BUILD_UPSTREAM_TOOLS','OFF'),('IVALICE_BUILD_TRANSLATED_CPU_TESTS','OFF'),('IVALICE_BUILD_RESULT_CLASSIFICATION_TESTS','ON')]:
        if option+':BOOL='+value+'\n' not in cache:raise ValueError('narrow focused tool option required')
    projects,sources,abi,assignments=compiler_closure(reads,out,manifest)
    header=reads.source/'recompiler/armv4t/runtime_arm.h'
    # RAW compiler bytes, NOT the synthetic canonical-LF compatibility digest.
    header_raw=reads.read(header,kind='source');abi_raw=reads.read(abi)
    if abi_raw.decode().replace('\r\n','\n')!=inherited.abi_globals(header_raw.decode()):raise ValueError('actual compiled ABI declarations differ')
    bridge_logs=list((directory/'ivalice_classification_authored_bridge.dir/Release').rglob('CL.read.1.tlog'))
    if len(bridge_logs)!=1:raise ValueError('one combined bridge compiler-read record required')
    bridge_raw=reads.read(bridge_logs[0]);groups=dependency_groups(bridge_raw)
    wanted={previous.windows_path(REPO/'runtime'/n) for n in ('ivalice_native_arm_bridge.c','ivalice_native_checked_bus.c')}
    if set(groups)!=wanted:raise ValueError('both bridge/checked-bus compilation groups required')
    for source in wanted:
        previous.checked_bus_read_log(('\n'.join(['^'+source]+groups[source])+'\n').encode('utf-16'),source,header)
    dependency_records={};owned_reads={};trusted_system=set();parsed_roles={}
    declared_private={previous.windows_path(n) for n in manifest['required_files']}
    for role in projects:
        logs=list((directory/(role+'.dir')/'Release').rglob('CL.read.1.tlog'))
        if role=='ZERO_CHECK':continue
        if len(logs)!=1:raise ValueError('one actual compiler read record per C role required')
        content=reads.read(logs[0]);dependency_records[str(logs[0])]=sha(content)
        parsed=dependency_groups(content)
        parsed_roles[role]=parsed
        if set(parsed)!={previous.windows_path(n) for n in assignments[role]}:
            raise ValueError('actual compiler-read groups must equal this role source set')
        for source,dependencies in parsed.items():
            runtime_headers=[n for n in dependencies if previous.windows_path(n).rsplit('/',1)[-1]=='runtime_arm.h']
            if runtime_headers and (len(runtime_headers)!=1 or previous.windows_path(runtime_headers[0])!=previous.windows_path(header)):
                raise ValueError('every actual runtime header read must use the bound RAW header')
            for item in dependencies:
                path=Path(item).resolve()
                if any(inherited.prepared.inside(path,root) for root in (REPO,reads.root,reads.source)):
                    if inherited.prepared.inside(path,out) and path!=abi:
                        relative=path.relative_to(out).as_posix()
                        if previous.windows_path(relative) not in declared_private:
                            raise ValueError('compiler consumed an undeclared fresh private file')
                    inherited.read_bound(reads,path);owned_reads[str(path)]=reads.inputs[str(path)]
                else:trusted_system.add(item) # Installed toolchain trusted; never open arbitrary logged paths.
    validate_role_source_groups({role:paths for role,paths in assignments.items() if role!='ZERO_CHECK'},parsed_roles)
    return exe,{'projects':projects,'compiled_sources':sources,'compiler_read_records':dependency_records,
        'raw_owned_compiler_reads':owned_reads,'trusted_system_dependency_names':sorted(trusted_system),
        'abi_include':str(abi),'abi_sha256':sha(abi_raw),'runtime_header_raw_sha256':sha(header_raw),
        'manifest_sha256':sha(reads.read(out/MANIFEST)),'cache_sha256':sha(reads.read(directory/'CMakeCache.txt')),
        'executable':str(exe),'executable_sha256':sha(raw),'attempt_control':manifest['attempt_control']}


def build(args):
    if os.name!='nt':raise ValueError('private compile proof currently Windows only')
    before,reads,_,manifest,out=verified(args)
    if attempt_control.inspect(out,manifest['attempt_control'])[0]!='UNUSED':raise ValueError('only an unused candidate can build')
    cmake=Path(args.cmake).resolve() if args.cmake else None
    if cmake is None or cmake.name.lower()!='cmake.exe' or inherited.prepared.inside(cmake,REPO) or inherited.prepared.inside(cmake,reads.root):
        raise ValueError('existing installed CMake required')
    directory=out/'cmake-build'
    if directory.exists() or (out/'build-record-private.json').exists():raise ValueError('preserve every prior build attempt')
    command=[str(cmake),'--preset','windows','-B',str(directory),'-DIVALICE_BUILD_UPSTREAM_TOOLS=OFF',
        '-DIVALICE_BUILD_TRANSLATED_CPU_TESTS=OFF','-DIVALICE_BUILD_RESULT_CLASSIFICATION_TESTS=ON',
        '-DIVALICE_UPSTREAM_SOURCE_DIR='+str(reads.source),'-DIVALICE_PRIVATE_POST_CLASSIFICATION_DIR='+str(out)]
    command+=['-DIVALICE_'+n+'_ENABLE_RUN=OFF' for n in ('RECORD_CLEAR','STATUS_RETURN','CALLER_EXCHANGE','RESULT_CLASSIFICATION','POST_CLASSIFICATION')]
    if args.entry_gate=='guarded':
        command.remove('-DIVALICE_POST_CLASSIFICATION_ENABLE_RUN=OFF');command.append('-DIVALICE_POST_CLASSIFICATION_ENABLE_RUN=ON')
    command+=['-DIVALICE_PRIVATE_'+n+'_DIR=' for n in ('SYNC','DELAY','PROTOCOL','POST_SYNC','EXMEM','LEAF','MEMORY','PAIR','INIT','RECORD_CLEAR','STATUS_RETURN','CALLER_EXCHANGE','RESULT_CLASSIFICATION')]
    reads.stable();stable(before)
    inherited.prepared.tool({},'cmake',command,out/'configure-private.log',180)
    inherited.prepared.tool({},'cmake',[str(cmake),'--build',str(directory),'--config','Release','--target',
        'native_post_classification_test','--parallel','1','--','/nr:false','/p:BuildInParallel=false'],out/'build-private.log',180)
    _,details=build_checks(reads,out,manifest)
    if attempt_control.inspect(out,manifest['attempt_control'])[0]!='UNUSED':raise ValueError('candidate control changed during build')
    record={'schema':1,'profile':PROFILE,'source_snapshot':before,**details,'configure_exit':0,'build_exit':0,
        'jobs':1,'run_gate':args.entry_gate,'run_permission':'OFF','original_execution':False,'live_gate':'UNSATISFIED',
        'configure_log_sha256':sha(reads.read(out/'configure-private.log')),'build_log_sha256':sha(reads.read(out/'build-private.log'))}
    reads.stable();stable(before);write_json(out/'build-record-private.json',record)
    print(json.dumps({'compile_link':'PASS','entry_gate':args.entry_gate,'run_permission':'OFF','original_execution':False,'live_gate':'UNSATISFIED','executable_sha256':details['executable_sha256']}))


def verify(args):
    before,reads,approved,manifest,out=verified(args);record=reads.load(out/'build-record-private.json')
    exe,details=build_checks(reads,out,manifest)
    expected={'schema':1,'profile':PROFILE,'source_snapshot':before,**details,'configure_exit':0,'build_exit':0,
        'jobs':1,'run_gate':args.entry_gate,'run_permission':'OFF','original_execution':False,'live_gate':'UNSATISFIED',
        'configure_log_sha256':sha(reads.read(out/'configure-private.log')),'build_log_sha256':sha(reads.read(out/'build-private.log'))}
    if not same(record,expected):raise ValueError('complete NOTRUN image/compiler binding differs')
    reads.stable();stable(before)
    checked={**reads.inputs,**{str((REPO/n).resolve()):h for n,h in {**before['python']['sources'],**before['support']}.items()}}
    return exe,checked,details['manifest_sha256'],approved


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','source','experiment'):parser.add_argument('--'+name,type=Path,required=True)
    parser.add_argument('--cmake',type=Path)
    parser.add_argument('--entry-gate',choices=('disabled','guarded'),default='disabled')
    parser.add_argument('--stage',choices=('generate','prepare','verify-source','build','verify'),required=True)
    args=parser.parse_args()
    if args.stage in ('generate','prepare','build'):{'generate':generate,'prepare':prepare,'build':build}[args.stage](args)
    elif args.stage=='verify':
        _,checked,_,_=verify(args);print(json.dumps({'metadata_verified':True,'identities':len(checked),'original_execution':False,'live_gate':'UNSATISFIED'}))
    else:verified(args);print(json.dumps({'source_contract':'PASS','original_execution':False,'live_gate':'UNSATISFIED'}))


if __name__=='__main__':main()
