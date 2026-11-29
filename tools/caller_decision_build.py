"""Exact private MSVC roles/RAW header/ABI proof; no process launcher."""
import os
from pathlib import Path
import struct
import xml.etree.ElementTree as ET
import prepare_native_post_classification as old
previous=old.previous
inherited=old.inherited
REPO=old.REPO
sha=old.sha
RUNTIME_PROJECTS=dict(old.RUNTIME_PROJECTS)
RUNTIME_PROJECTS.update({'ivalice_native_return_epilogue':('ivalice_native_return_epilogue.c',),
 'ivalice_return_epilogue_abi':('ivalice_native_return_epilogue_abi.c',),
 'ivalice_native_caller_decision':('ivalice_native_caller_decision.c',)})
stock_project=old.stock_project
validated_project_reference=old.validated_project_reference
validate_role_source_groups=old.validate_role_source_groups
dependency_groups=old.dependency_groups

def validate_entry(raw,token,gate):
    root=ET.fromstring(raw)
    for node in root.iter():
        if node.tag.endswith('}PreprocessorDefinitions'):
            pieces=(node.text or '').split(';')
            if any(v.startswith(('IVNP_','IVNC_','IVNR_','IVNE_')) for v in pieces):raise ValueError('only the new scoped entry macros may be present')
            node.text=';'.join(pieces).replace('IVNCD_APPROVED_RUN','IVNP_APPROVED_RUN').replace('IVNCD_ENTRY_TOKEN','IVNP_ENTRY_TOKEN')
    return old.validate_entry(ET.tostring(root),token,gate)

def unprofiled_cpu(raw):
    root=ET.fromstring(raw);ns='{http://schemas.microsoft.com/developer/msbuild/2003}'
    configurations={"'$(Configuration)|$(Platform)'=='%s|x64'"%c:c for c in ('Debug','Release','MinSizeRel','RelWithDebInfo')}
    groups=[n for n in root if n.tag==ns+'ItemDefinitionGroup'];seen=set();definitions=set();resources=set()
    if len(groups)!=4:raise ValueError('four unprofiled C compiler configurations')
    for group in groups:
        condition=group.get('Condition');config=configurations.get(condition)
        if set(group.attrib)!={'Condition'} or config is None or condition in seen:raise ValueError('exact unique unprofiled configuration')
        seen.add(condition)
        compilers=[n for n in group if n.tag==ns+'ClCompile'];resource=[n for n in group if n.tag==ns+'ResourceCompile']
        if len(compilers)!=1 or compilers[0].attrib or len(resource)!=1 or resource[0].attrib:raise ValueError('one C compiler and one stock resource block')
        compiler=compilers[0];resource=resource[0];resources.add(resource)
        fields=[n for n in compiler if n.tag==ns+'PreprocessorDefinitions']
        includes=[n for n in compiler if n.tag==ns+'AdditionalIncludeDirectories']
        if len(fields)!=1 or fields[0].attrib or len(fields[0]) or len(includes)!=1 or includes[0].attrib or len(includes[0]):raise ValueError('one plain C definition/include field')
        base=['%(PreprocessorDefinitions)','WIN32','_WINDOWS']+([] if config=='Debug' else ['NDEBUG'])
        wanted=base+['NDS_STATIC_CPU=0','CMAKE_INTDIR="'+config+'"']
        if (fields[0].text or '').split(';')!=wanted:raise ValueError('exact unprofiled C macro set')
        resource_fields={}
        for node in resource:
            name=node.tag.rsplit('}',1)[-1]
            if node.tag!=ns+name or name not in ('PreprocessorDefinitions','AdditionalIncludeDirectories') or name in resource_fields or node.attrib or len(node):raise ValueError('exact stock resource metadata fields')
            resource_fields[name]=node
        if set(resource_fields)!={'PreprocessorDefinitions','AdditionalIncludeDirectories'}:raise ValueError('complete stock resource metadata')
        resource_base=['%(PreprocessorDefinitions)','WIN32']+(['_DEBUG'] if config=='Debug' else [])+['_WINDOWS']+([] if config=='Debug' else ['NDEBUG'])
        quote=chr(92)+'"'
        resource_wanted=resource_base+['NDS_STATIC_CPU=0','CMAKE_INTDIR='+quote+config+quote]
        if (resource_fields['PreprocessorDefinitions'].text or '').split(';')!=resource_wanted or resource_fields['AdditionalIncludeDirectories'].text!=includes[0].text:raise ValueError('stock resource macros/include search must stay unchanged')
        definitions.update((fields[0],resource_fields['PreprocessorDefinitions']))
        wanted.insert(wanted.index('NDS_STATIC_CPU=0')+1,'NDS_PROFILE_MEM_TIMING=1')
        fields[0].text=';'.join(wanted)  # Normalize ONLY the proved C compiler field.
    if seen!=set(configurations) or {n for n in root.iter() if n.tag.rsplit('}',1)[-1]=='PreprocessorDefinitions'}!=definitions or \
       {n for n in root.iter() if n.tag.rsplit('}',1)[-1]=='ResourceCompile'}!=resources:raise ValueError('no hidden definition/resource blocks')
    # Only a proved absent profiling macro is normalized for the old stock
    # schema checker. Original RAW project/read records remain separately bound.
    # The four validated ResourceCompile blocks are not rewritten.
    return ET.tostring(root)

def compiler_closure(reads,out,manifest,MANIFEST):
    directory=out/'cmake-build';name='native_caller_decision_test'
    manifest_hash=sha(reads.read(out/MANIFEST));public=REPO/'runtime'
    runtime=reads.source/'recompiler/armv4t';core=reads.source/'external/arm-recomp-core/common'
    abi=list(directory.glob('authored-result-classification-*/abi_globals.inc'))
    if len(abi)!=1:raise ValueError('one focused bridge ABI directory required')
    cpus={'status_return_bank':0,'caller_exchange_bank':0,'result_classification_bank':0,'post_classification_bank':0,'return_epilogue_bank':0,'caller_decision_bank':0,'sync_bootstrap_bank':0}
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
                'post_classification_bank':('post-bank','post_classification_arm9'),
                'return_epilogue_bank':('return-bank','return_epilogue_arm9'),
                'caller_decision_bank':('caller-bank','caller_decision_arm9')}[role]
            assignments[role]={str((out/folder/(stem+suffix)).resolve()) for suffix in ('.c','_dispatch.c','_identity.c')}
    assignments[name]={str((REPO/'tests/native_caller_decision_harness.c').resolve()),str(Path(manifest['legacy_cases']).resolve())}
    assignments[name]|={str((out/n).resolve()) for n in ('native_delay_cases.c','native_protocol_cases.c','native_post_sync_cases.c',
        'native_exmem_cases.c','native_record_clear_cases.c','native_status_return_cases.c','native_caller_exchange_cases.c','native_result_classification_cases.c','native_post_classification_cases.c','native_return_epilogue_cases.c','native_caller_decision_cases.c')}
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
            search=[runtime,core,abi[0].parent,public] if role=='ivalice_classification_authored_bridge' else [runtime,core,public] if role=='ivalice_return_epilogue_abi' else [public]
            previous.validate_runtime_project(stock_project(raw,role in ('ivalice_result_classification','ivalice_native_return_epilogue','ivalice_return_epilogue_abi','ivalice_native_caller_decision')),manifest_hash,
                search,[public/n for n in RUNTIME_PROJECTS[role]])
        elif role in cpus:
            bootstrap=role=='sync_bootstrap_bank'
            previous.validate_include_search(raw,[Path(manifest['bootstrap']),runtime,core,public] if bootstrap else [runtime,core])
            previous.previous.validate_cpu_project(unprofiled_cpu(stock_project(raw)) if role in ('return_epilogue_bank','caller_decision_bank') else stock_project(raw),cpus[role],out/'bootstrap_namespace.h' if bootstrap else None,manifest_hash)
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
    expected|={str((REPO/'tests'/n).resolve()) for n in ('native_caller_decision_harness.c','arm9_init_harness.c')}
    # All source paths copied from the immutable prefix are checked explicitly.
    expected|={str((out/n).resolve()) for n in manifest['required_files'] if n.endswith('.c')}
    # Legacy/bootstrap sources remain in their accepted retained locations.
    expected.add(str(Path(manifest['legacy_cases']).resolve()))
    expected|={str((Path(manifest['bootstrap'])/n).resolve()) for n in ('native_arm9_init.c','native_arm9_init_dispatch.c')}
    if set(sources)!=expected:raise ValueError('exact transitive compiler source path set differs')
    return projects,sources,abi[0],assignments


def build_checks(reads,out,manifest,MANIFEST):
    directory=out/'cmake-build';exe=directory/'Release/native_caller_decision_test.exe'
    raw=reads.read(exe)
    if len(raw)<64:raise ValueError('linked image absent')
    offset=struct.unpack_from('<I',raw,0x3c)[0]
    if raw[:2]!=b'MZ' or raw[offset:offset+6]!=b'PE\0\0\x64\x86':raise ValueError('Windows AMD64 image required')
    cache=reads.read(directory/'CMakeCache.txt').decode().replace('\\','/').replace('\r\n','\n')
    for option in ('SYNC','DELAY','PROTOCOL','POST_SYNC','EXMEM','LEAF','MEMORY','PAIR','INIT','RECORD_CLEAR','STATUS_RETURN','CALLER_EXCHANGE','RESULT_CLASSIFICATION','POST_CLASSIFICATION','RETURN_EPILOGUE','CALLER_DECISION'):
        wanted=out.as_posix() if option=='CALLER_DECISION' else ''
        if 'IVALICE_PRIVATE_%s_DIR:PATH=%s\n'%(option,wanted) not in cache:raise ValueError('exclusive private selection differs')
    for option in ('RECORD_CLEAR','STATUS_RETURN','CALLER_EXCHANGE','RESULT_CLASSIFICATION','POST_CLASSIFICATION','RETURN_EPILOGUE'):
        if 'IVALICE_%s_ENABLE_RUN:BOOL=OFF\n'%option not in cache:raise ValueError('all historical original run gates must be OFF')
    if manifest['run_gate'] not in ('disabled','guarded') or manifest['run_permission']!='OFF':raise ValueError('NOTRUN permission required')
    enabled='ON' if manifest['run_gate']=='guarded' else 'OFF'
    if 'IVALICE_CALLER_DECISION_ENABLE_RUN:BOOL='+enabled+'\n' not in cache:raise ValueError('exact declared compile-time entry variant required')
    for option,value in [('IVALICE_BUILD_UPSTREAM_TOOLS','OFF'),('IVALICE_BUILD_TRANSLATED_CPU_TESTS','OFF'),('IVALICE_BUILD_RESULT_CLASSIFICATION_TESTS','ON'),
                         ('IVALICE_BUILD_POST_CLASSIFICATION_TESTS','OFF'),('IVALICE_BUILD_RETURN_EPILOGUE_TESTS','OFF'),('IVALICE_BUILD_CALLER_DECISION_TESTS','OFF')]:
        if option+':BOOL='+value+'\n' not in cache:raise ValueError('narrow focused tool option required')
    projects,sources,abi,assignments=compiler_closure(reads,out,manifest,MANIFEST)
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
    adapter_logs=list((directory/'ivalice_return_epilogue_abi.dir/Release').rglob('CL.read.1.tlog'))
    if len(adapter_logs)!=1:raise ValueError('one actual direct-ABI compiler read record')
    adapter_raw=reads.read(adapter_logs[0]);adapter_groups=dependency_groups(adapter_raw)
    adapter_source=previous.windows_path(REPO/'runtime/ivalice_native_return_epilogue_abi.c')
    if set(adapter_groups)!={adapter_source}:raise ValueError('direct classifier reader exact owning role')
    previous.checked_bus_read_log(adapter_raw,REPO/'runtime/ivalice_native_return_epilogue_abi.c',header)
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
        'direct_ABI_read_record_sha256':sha(adapter_raw),'abi_include':str(abi),'abi_sha256':sha(abi_raw),'runtime_header_raw_sha256':sha(header_raw),
        'manifest_sha256':sha(reads.read(out/MANIFEST)),'cache_sha256':sha(reads.read(directory/'CMakeCache.txt')),
        'executable':str(exe),'executable_sha256':sha(raw),'attempt_control':manifest['attempt_control']}


