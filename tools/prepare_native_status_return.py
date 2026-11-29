"""Fresh fixed IRQ-return package. Metadata/generation/build only, NEVER launch.

Historical record-clear source identities are checked against their preserved
bytes. Current sources receive a separate snapshot; neither the consumed image
nor its admission is rebound. No guest evaluator is imported or called here.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import xml.etree.ElementTree as ET

import prepare_record_clear_run as inherited
from record_clear_profile import strict_json, same
from reference_source_guard import capture
from status_return_profile import derive, SCOPE, check_status_emission, package_c

REPO = Path(__file__).resolve().parents[1]
PROFILE = 'native-status-return-prepared-v1'
REPORTS = {
    'retained-frontier-decode-20261104-01/frontier-decode-dependency-private.json':
        '96661edd26dde96ffe7bce2be6fd74550444741a9acb1999c92225218fac40fd',
    'retained-frontier-decode-20261104-02/frontier-continuation-private.json':
        'e4e000577f9f777835bb1ec978075e6054f8c76beba758eee49adb2f7ddc98b6',
    'retained-status-return-source-20261104-01/status-return-source-private.json':
        '81b8c0236e002211b1cbe1ff5460a3002a92188f1fe3845a69bfc64084ab210c'}
HISTORY = {
    'native-record-clear-experiment-private.json': '6294b636c6e81374d97c0c83b3b6ca8fd19c2bff8b0177d2446e9748f2ec5229',
    'admission-frozen-private.json': 'de1b34cfbef80fc0d7e0f554c386b5e956356830a691624dc511b7832917eb81',
    'execution-seal-private.json': '8a4742c57ad16be4a3b550b33e3256b7c8f5c72b3e4cdd37cb38362f39c73d76',
    'execution-result-private.json': '19aae5cdb59109047dac0a9113e030c3e24cbb6e8ffddcc27f4686e2b4de72ef'}
MANIFEST = 'native-status-return-experiment-private.json'
GENERATION = 'native-status-return-generate-20261104-01'
GENERATION_SHA = '50e94d36bc33fec41d7dc4d8f6ced5f503dcf8781fd002a5a6417f464436e4cd'
ROOTS = ('tools/prepare_native_status_return.py', 'tools/run_native_status_return.py',
         'tools/prepare_authored_status_return.py',
         'tests/test_status_return_profile.py', 'tests/test_status_return_driver.py')
sha = inherited.sha
write_json = inherited.prepared.write_json


def snapshot():
    old = inherited.snapshot()
    old['support']['tests/fixtures/status-return-v1/vectors.json'] = sha((REPO/'tests/fixtures/status-return-v1/vectors.json').read_bytes())
    return {'python': capture(REPO, tuple(dict.fromkeys(ROOTS+tuple(old['python']['roots'])))),
            'support': old['support']}


def stable(before):
    if snapshot() != before:
        raise ValueError('complete status-return source/import/support closure changed')


def history(reads, root):
    directory = root/'native-record-clear-run-20261104-04'
    records = {name: reads.load(directory/name, digest) for name, digest in HISTORY.items()}
    manifest = records['native-record-clear-experiment-private.json']
    admission = records['admission-frozen-private.json']
    seal = records['execution-seal-private.json']
    result = records['execution-result-private.json']
    archived = REPO/'build/record-clear-decision-b-preservation-01/public-current-run-candidate04'
    source = manifest['source_hashes']
    if len(source) != 147 or len(admission['checked']) != 905 or seal['checked'] != admission['checked']:
        raise ValueError('immutable historical147/905 inventory required')
    if {p.relative_to(archived).as_posix() for p in archived.rglob('*') if p.is_file()} != set(source):
        raise ValueError('exact historical source archive required')
    for name, digest in source.items():
        reads.read(archived/name, digest, 'public')
    for name, digest in admission['checked'].items():
        path = Path(name).resolve()
        relative = path.relative_to(REPO).as_posix() if inherited.prepared.inside(path, REPO) else None
        # Only the exact historical147 source names are redirected to their
        # preserved archive. Other private/build inputs keep their original path.
        if relative in source:
            if source[relative] != digest:
                raise ValueError('historical admission/source hash relationship differs')
            path = archived/relative
        inherited.read_bound(reads, path, digest)
    log = reads.read(directory/'native-execution-private.log',
                     'cd4b7150bd827a55441a6a2b35261e6f3415036c7f28977e77c12d1769c534ef')
    if not log.endswith(b'\n') or len(log.splitlines()) != 210:
        raise ValueError('complete historical captured log required')
    # Result interpretation is verified against independently reconstructed old
    # profiles below. This check alone is only historical identity preservation.
    return records


def authority(args, before):
    inherited.SNAPSHOT = inherited.snapshot()
    reads, approved = inherited.load_candidate(args)
    root = reads.root/'FunctionProbes'
    saved = history(reads, root)
    # Importing the parser is safe: its only launch path is its explicit CLI run.
    # Parse retained log bytes, never invoke an original binary for metadata.
    from run_native_record_clear import exact_outcomes
    raw = reads.read(root/'native-record-clear-run-20261104-04/native-execution-private.log')
    observed = exact_outcomes(raw, approved)
    result = saved['execution-result-private.json']
    # The consumed result stores typed process facts under its result field.
    outcome = result.get('result', result)
    if outcome.get('exit_code') != 0 or type(outcome.get('exit_code')) is not int or outcome.get('timed_out') is not False:
        raise ValueError('successful immutable historical process facts required')
    if not same(outcome.get('outcome_rows'), observed):
        raise ValueError('historical result differs from retained exact log grammar')
    a, b, c = [reads.load(root/name, digest) for name, digest in REPORTS.items()]
    if a['source_mapping'] != b['source'] or b['source'] != c['source']:
        raise ValueError('one independently pinned retained source mapping required')
    rows = (a['facts']+a['callee_pass']['facts']+a['body_pass']['facts']+b['facts']+
            b['zero_selector_pass']['facts']+b['selected_path_call_pass']['facts']+c['new_facts'])
    veneer = a['callee_pass']['source_veneer_resolution']
    literals = a['source_literals']+[{'address': veneer['literal_address'], 'source_word': veneer['literal_word']}]
    catalog = {int(pc): item for pc, item in approved['catalog']['catalog']['0'].items()}
    mapping = c['source']
    source = reads.read(mapping['file'], mapping['sha256'])
    if len(source) != mapping['size']:
        raise ValueError('retained source size differs')
    returns = [rows[i]['pc']+4 for i in (3, 12, 19)]
    stops = {}
    for pc in returns:
        if pc == c['unexecuted_stop_fact']['pc']:
            stops[pc] = c['unexecuted_stop_fact']['raw']
        else:
            offset = pc-mapping['base']
            if offset < 0 or offset+4 > len(source):
                raise ValueError('return-site word outside pinned retained source')
            # Unexecuted return-site preservation bytes only: no decoding or
            # generation of these sites, and no extension beyond selected path.
            stops[pc] = struct.unpack_from('<I', source, offset)[0]
            if pc in catalog and stops[pc] != catalog[pc]['word']:
                raise ValueError('retained return-site catalog/source disagreement')
    candidate_data = reads.load(approved['candidate']/'preparation-private.json',
                                inherited.CANDIDATE_PINS['preparation-private.json'])
    profile = derive(rows, literals, stops, candidate_data['site'])
    for pc, value in [(r['pc'], r['raw']) for r in rows]+list(stops.items())+[(r['address'], r['source_word']) for r in literals]:
        offset = pc-mapping['base']
        if offset < 0 or offset+4 > len(source) or struct.unpack_from('<I', source, offset)[0] != value:
            raise ValueError('source-bound retained word differs')
    # Reuse existing source equations at149 and already verified clear+39. They
    # do not constitute a serialized188 execution world or fresh live admission.
    contracts = [{'key': p['key'], 'entry149': p['entry']} for p in approved['profiles']]
    generator_record = candidate_data['generator']
    reads.read(generator_record['path'], generator_record['sha256'], 'source')
    reads.stable(); stable(before)
    return reads, approved, {'profile': profile, 'historical_case_contracts': contracts,
        'source_mapping': mapping, 'generator': generator_record,
        'qualification': 'retained equations; future actual188 gate UNSATISFIED'}


def prepare(args):
    before = snapshot()
    reads, old, data = authority(args, before)
    generated = generated_authority(reads, data)
    out = inherited.prepared.private_path(reads.root, args.experiment)
    if out.exists():
        raise ValueError('fresh status-return package required; preserve every prior attempt')
    out.mkdir()
    copied = old['manifest']['required_files']
    for name, digest in copied.items():
        target = out/name; target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(reads.read(old['candidate']/name, digest))
    (out/'route-bank').mkdir()
    origin = reads.root/'FunctionProbes'/GENERATION/'route-bank'
    for name, digest in generated['files'].items():
        (out/'route-bank'/name).write_bytes(reads.read(origin/name, digest))
    (out/'native_status_return_cases.c').write_text(cases_c(data, old), encoding='utf-8')
    write_json(out/'source-contract-private.json', {'schema': 1, 'profile': PROFILE, 'scope': SCOPE,
        'source_snapshot': before, 'authority': data, 'inputs': dict(reads.inputs),
        'copied_files': copied, 'original_execution': False, 'live_gate': 'UNSATISFIED'})
    write_json(out/MANIFEST, manifest_for(out, before, data, old, generated))
    reads.stable(); stable(before)
    print(json.dumps({'source_contract': 'PASS', 'copied_files': len(copied),
                      'selected_steps': 25, 'original_execution': False, 'live_gate': 'UNSATISFIED'}))


def verified(args):
    before = snapshot(); reads, old, data = authority(args, before)
    generated = generated_authority(reads, data)
    out = inherited.prepared.private_path(reads.root, args.experiment)
    record = reads.load(out/'source-contract-private.json')
    expected = {'schema': 1, 'profile': PROFILE, 'scope': SCOPE, 'source_snapshot': before,
        'authority': data, 'inputs': dict(reads.inputs), 'copied_files': old['manifest']['required_files'],
        'original_execution': False, 'live_gate': 'UNSATISFIED'}
    # Do not let reading the candidate contract add itself to its own input list.
    expected['inputs'].pop(str((out/'source-contract-private.json').resolve()), None)
    if not same(record, expected):
        raise ValueError('status-return contract differs from independent source/history authority')
    for name, digest in record['copied_files'].items():
        reads.read(out/name, digest)
    manifest = reads.load(out/MANIFEST)
    if not same(manifest, manifest_for(out, before, data, old, generated)):
        raise ValueError('manifest differs from independently pinned source/generation authority')
    for name, digest in manifest['required_files'].items(): reads.read(out/name, digest)
    reads.stable(); stable(before)
    return before, reads, old, data, out


def generated_authority(reads, data):
    directory = reads.root/'FunctionProbes'/GENERATION
    receipt = reads.load(directory/'generation-private.json', GENERATION_SHA)
    contract = reads.load(directory/'source-contract-private.json', receipt['source_contract_sha256'])
    if not same(contract['authority'], data) or receipt['scope'] != SCOPE or receipt['original_execution'] is not False:
        raise ValueError('pinned generation/source contract differs from independent retained facts')
    sources = receipt['source_snapshot']
    if sources != contract['source_snapshot']: raise ValueError('generation/source epoch differs')
    archive = REPO/'build/status-return-preparation-preservation-01/generation-public-snapshot-01'
    files = {**sources['python']['sources'], **sources['support']}
    if {p.relative_to(archive).as_posix() for p in archive.rglob('*') if p.is_file()} != set(files):
        raise ValueError('exact historical generation-source archive required')
    for name, digest in files.items(): reads.read(archive/name, digest, 'public')
    if {p.name for p in (directory/'route-bank').iterdir() if p.is_file()} != set(receipt['files']):
        raise ValueError('exact pinned generated bank file set required')
    for name, digest in receipt['files'].items(): reads.read(directory/'route-bank'/name, digest)
    p = data['profile']; body = reads.read(directory/'route-bank/status_return_arm9.c').decode()
    dispatch = reads.read(directory/'route-bank/status_return_arm9_dispatch.c').decode()
    inherited.prepared.generated_bank(body, dispatch, {pc: (word, 0) for pc, word in zip(p['pc'], p['words'])})
    check_status_emission(body, p['pc'][22])
    return receipt


def cases_c(data, old):
    peers = [b['name'] for b in old['manifest']['bank_specs'] if b['cpu'] == 1]
    if len(peers) != 3: raise ValueError('exact retained peer bank identity group required')
    prefix = ''.join('unsigned '+name+'_static_cpu(void);\n' for name in peers)
    prefix += 'static unsigned status_return_peer_cpu(void){return ('+' || '.join(name+'_static_cpu()!=1u' for name in peers)+')?2u:1u;}\n'
    return prefix+package_c(data['profile'], old['catalog']['new_targets'], 'status_return_arm9',
        'status_return_arm9_static_cpu', 'status_return_peer_cpu', 'ivn_status_return_package')


def manifest_for(out, before, data, old, generated):
    required = dict(old['manifest']['required_files'])
    required.update({'route-bank/'+name: digest for name, digest in generated['files'].items()})
    # write_text uses platform newlines; bind the actual byte form independently.
    source = cases_c(data, old).replace('\n', os.linesep).encode('utf-8')
    required['native_status_return_cases.c'] = sha(source)
    return {'schema': 1, 'profile': PROFILE, 'scope': SCOPE, 'run_gate': 'enabled',
            'original_execution': False, 'live_gate': 'UNSATISFIED', 'source_snapshot': before,
            'bootstrap': old['manifest']['bootstrap'], 'legacy_cases': old['manifest']['legacy_cases'],
            'banks': str(out/'banks'), 'bank_specs': old['manifest']['bank_specs'],
            'required_files': required, 'generation_receipt_sha256': GENERATION_SHA,
            'source_contract_sha256': sha((out/'source-contract-private.json').read_bytes())}


RUNTIME_SOURCES = ('ivalice_ipc.c', 'ivalice_exmem.c', 'ivalice_native_context.c',
    'ivalice_native_schedule.c', 'ivalice_native_segment.c', 'ivalice_native_journal.c',
    'ivalice_native_exmem_stage.c', 'ivalice_native_exmem_extension.c',
    'ivalice_native_continuation.c', 'ivalice_native_record_clear.c',
    'ivalice_native_arm_bridge.c', 'status_route_descriptor.c', 'ivalice_native_status_return.c')


def compiler_closure(reads, out, old):
    directory = out/'cmake-build'; pending = [directory/'native_status_return_test.vcxproj']
    projects, sources = {}, {}
    while pending:
        path = pending.pop().resolve()
        if path.name in projects: continue
        if path.parent != directory: raise ValueError('compiler project escaped fresh build')
        raw = reads.read(path); projects[path.name] = sha(raw)
        root = ET.fromstring(raw)
        for node in root.iter():
            kind = node.tag.rsplit('}', 1)[-1]
            if kind == 'ProjectReference' and node.get('Include'):
                pending.append((directory/node.get('Include')).resolve())
            if kind == 'ClCompile' and node.get('Include'):
                source = Path(node.get('Include')).resolve()
                if len(node) or set(node.attrib) != {'Include'}:
                    raise ValueError('per-file compiler override requires independent review')
                inherited.read_bound(reads, source)
                sources[str(source)] = reads.inputs[str(source)]
    expected = {str((REPO/'runtime'/name).resolve()) for name in RUNTIME_SOURCES}
    expected |= {str((REPO/'tests'/name).resolve()) for name in ('native_status_return_harness.c', 'arm9_init_harness.c')}
    expected |= set(inherited.prepared.manifest_authority(reads.root, out, old['predecessor'],
                    old['catalog'], old['authority_inputs'])['compiled_inputs'])
    expected |= {str((out/name).resolve()) for name in ('native_delay_cases.c', 'native_protocol_cases.c',
        'native_post_sync_cases.c', 'native_exmem_cases.c', 'native_record_clear_cases.c', 'native_status_return_cases.c')}
    expected |= {str((out/'banks'/(bank['name']+suffix)).resolve()) for bank in old['manifest']['bank_specs']
                 for suffix in ('.c', '_dispatch.c', '_identity.c')}
    expected |= {str((out/'route-bank'/('status_return_arm9'+suffix)).resolve()) for suffix in ('.c', '_dispatch.c', '_identity.c')}
    if set(sources) != expected: raise ValueError('complete transitive compiler source path set differs from authority')
    return projects, sources


def validate_cpu_project(raw, cpu, bootstrap_header, manifest_hash):
    if type(cpu) is not int or cpu not in (0, 1): raise ValueError('typed compiled CPU identity required')
    root = ET.fromstring(raw)
    groups = [n for n in root if n.tag.endswith('}ItemDefinitionGroup')]
    if len(groups) != 4: raise ValueError('exact four compiler configurations required')
    for group in groups:
        compilers = [n for n in group if n.tag.endswith('}ClCompile')]
        if len(compilers) != 1: raise ValueError('one C compiler block required')
        compiler = compilers[0]
        definitions = [n.text for n in compiler if n.tag.endswith('}PreprocessorDefinitions')]
        if len(definitions) != 1 or type(definitions[0]) is not str: raise ValueError('one CPU definition set required')
        pieces = definitions[0].split(';')
        if [x for x in pieces if x.startswith('NDS_STATIC_CPU=')] != ['NDS_STATIC_CPU=%d'%cpu] or pieces.count('NDS_PROFILE_MEM_TIMING=1') != 1:
            raise ValueError('compiled CPU/timing identity differs')
        for node in compiler:
            kind = node.tag.rsplit('}', 1)[-1]
            if kind == 'ForcedIncludeFiles' and (bootstrap_header is None or
                    node.text.replace('\\', '/') != Path(bootstrap_header).as_posix()):
                raise ValueError('only pinned bootstrap namespace include allowed')
            if kind in ('UndefinePreprocessorDefinitions', 'CLToolExe', 'CLToolPath'):
                raise ValueError('CPU compiler override requires independent review')
            if kind != 'PreprocessorDefinitions' and any(x in (node.text or '') for x in ('NDS_STATIC_CPU', 'NDS_PROFILE_MEM_TIMING')):
                raise ValueError('CPU identity hidden in compiler option')
            if node.attrib or len(node): raise ValueError('conditional nested compiler metadata rejected')
        # Reuse the closed stock-MSVC schema check after validating the CPU
        # definitions and exact bootstrap include above. Only these already
        # checked differences are normalized; compiler overrides/imports,
        # nested metadata and root properties remain visible to the checker.
        condition = group.get('Condition')
        configurations = {"'$(Configuration)|$(Platform)'=='%s|x64'"%c: c for c in
                          ('Debug', 'Release', 'MinSizeRel', 'RelWithDebInfo')}
        if condition not in configurations: raise ValueError('stock CPU configuration required')
        configuration = configurations[condition]
        # Reject unknown/duplicate/missing macros BEFORE normalization. Otherwise
        # an extra semantic override would disappear from the stock-schema view.
        exact = ['%(PreprocessorDefinitions)', 'WIN32', '_WINDOWS']
        if configuration != 'Debug': exact.append('NDEBUG')
        exact += ['NDS_STATIC_CPU=%d'%cpu, 'NDS_PROFILE_MEM_TIMING=1']
        if bootstrap_header is not None: exact.append('INIT_CHECKED_HANDOFF=1')
        exact.append('CMAKE_INTDIR="'+configuration+'"')
        if pieces != exact: raise ValueError('exact complete CPU macro set required before normalization')
        for node in list(compiler):
            kind = node.tag.rsplit('}', 1)[-1]
            if kind == 'ForcedIncludeFiles': compiler.remove(node)
            if kind == 'PreprocessorDefinitions':
                wanted = ['%(PreprocessorDefinitions)', 'WIN32', '_WINDOWS']
                if configuration != 'Debug': wanted.append('NDEBUG')
                wanted += ['IVNC_APPROVED_RUN=1', 'IVNC_ENTRY_TOKEN="'+manifest_hash+'"', 'CMAKE_INTDIR="'+configuration+'"']
                node.text = ';'.join(wanted)
    if not inherited.compiled_entry_matches(ET.tostring(root), manifest_hash):
        raise ValueError('CPU compiler project schema/override differs')
    return True


def validate_entry_project(raw, manifest_hash):
    root = ET.fromstring(raw)
    configurations = {"'$(Configuration)|$(Platform)'=='%s|x64'"%c: c for c in
                      ('Debug', 'Release', 'MinSizeRel', 'RelWithDebInfo')}
    groups = [n for n in root if n.tag.endswith('}ItemDefinitionGroup')]
    if len(groups) != 4: raise ValueError('exact four entry compiler configurations required')
    for group in groups:
        condition = group.get('Condition')
        if condition not in configurations: raise ValueError('stock entry configuration required')
        configuration = configurations[condition]
        compilers = [n for n in group if n.tag.endswith('}ClCompile')]
        if len(compilers) != 1: raise ValueError('one entry compiler block required')
        definitions = [n.text for n in compilers[0] if n.tag.endswith('}PreprocessorDefinitions')]
        expected = ['%(PreprocessorDefinitions)', 'WIN32', '_WINDOWS']
        if configuration != 'Debug': expected.append('NDEBUG')
        expected += ['IVNS_APPROVED_RUN=1', 'IVNS_ENTRY_TOKEN="'+manifest_hash+'"', 'CMAKE_INTDIR="'+configuration+'"']
        if len(definitions) != 1 or type(definitions[0]) is not str or definitions[0].split(';') != expected:
            raise ValueError('exact actual IVNS entry gate/token macros required before normalization')
    # The reusable schema expects the historical names. Translate only AFTER
    # proving all original definitions use this entry include's actual IVNS ABI.
    normalized = raw.replace(b'IVNS_APPROVED_RUN', b'IVNC_APPROVED_RUN').replace(b'IVNS_ENTRY_TOKEN', b'IVNC_ENTRY_TOKEN')
    if not inherited.compiled_entry_matches(normalized, manifest_hash):
        raise ValueError('entry compiler project schema/override differs')
    return True


def build_checks(reads, out, old):
    directory = out/'cmake-build'; exe = directory/'Release/native_status_return_test.exe'
    raw = reads.read(exe)
    if len(raw) < 64: raise ValueError('linked Windows image absent')
    offset = struct.unpack_from('<I', raw, 0x3c)[0]
    if raw[:2] != b'MZ' or raw[offset:offset+6] != b'PE\0\0\x64\x86':
        raise ValueError('Windows AMD64 image required')
    cache = reads.read(directory/'CMakeCache.txt').decode().replace('\\', '/').replace('\r\n', '\n')
    for option in ('SYNC', 'DELAY', 'PROTOCOL', 'POST_SYNC', 'EXMEM', 'LEAF', 'MEMORY', 'PAIR', 'INIT', 'RECORD_CLEAR', 'STATUS_RETURN'):
        wanted = out.as_posix() if option == 'STATUS_RETURN' else ''
        if 'IVALICE_PRIVATE_%s_DIR:PATH=%s\n' % (option, wanted) not in cache:
            raise ValueError('exclusive fresh private target selection differs')
    if 'IVALICE_STATUS_RETURN_ENABLE_RUN:BOOL=ON\n' not in cache or 'IVALICE_RECORD_CLEAR_ENABLE_RUN:BOOL=OFF\n' not in cache:
        raise ValueError('new token gate must be ON; historical gate must stay OFF')
    manifest_hash = sha(reads.read(out/MANIFEST))
    project = reads.read(directory/'native_status_return_test.vcxproj')
    validate_entry_project(project, manifest_hash)
    projects, sources = compiler_closure(reads, out, old)
    # Explicit CPU compiler definitions, not a C source's claimed CPU identity.
    for name, cpu in [('status_return_bank', 0)]+[('sync_'+b['name'], b['cpu']) for b in old['manifest']['bank_specs']]+[('sync_bootstrap_bank', 0)]:
        validate_cpu_project(reads.read(directory/(name+'.vcxproj')), cpu,
                             out/'bootstrap_namespace.h' if name == 'sync_bootstrap_bank' else None, manifest_hash)
    includes = list(directory.glob('authored-cpu-*/abi_globals.inc'))
    if len(includes) != 1: raise ValueError('one compiled bridge ABI include required')
    header = reads.source/'recompiler/armv4t/runtime_arm.h'
    expected = inherited.abi_globals(reads.read(header, old['predecessor']['upstream_headers'][str(header.resolve())], 'source').decode())
    abi = reads.read(includes[0])
    if abi.decode().replace('\r\n', '\n') != expected: raise ValueError('compiled bridge ABI differs')
    return exe, {'projects': projects, 'compiled_sources': sources, 'abi_include': str(includes[0]), 'abi_sha256': sha(abi),
        'executable': str(exe), 'executable_sha256': sha(raw), 'cache_sha256': sha(reads.read(directory/'CMakeCache.txt')),
        'manifest_sha256': manifest_hash}


def build(args):
    if os.name != 'nt': raise ValueError('fresh image compile proof currently Windows only')
    before, reads, old, _, out = verified(args)
    cmake = Path(args.cmake).resolve() if args.cmake else None
    if cmake is None or cmake.name.lower() != 'cmake.exe' or inherited.prepared.inside(cmake, REPO) or inherited.prepared.inside(cmake, reads.root):
        raise ValueError('existing installed CMake required')
    directory = out/'cmake-build'
    if directory.exists() or (out/'build-record-private.json').exists(): raise ValueError('preserve prior build attempt')
    command = [str(cmake), '--preset', 'windows', '-B', str(directory), '-DIVALICE_BUILD_UPSTREAM_TOOLS=ON',
        '-DIVALICE_BUILD_TRANSLATED_CPU_TESTS=ON', '-DIVALICE_UPSTREAM_SOURCE_DIR='+str(reads.source),
        '-DIVALICE_PRIVATE_STATUS_RETURN_DIR='+str(out), '-DIVALICE_STATUS_RETURN_ENABLE_RUN=ON', '-DIVALICE_RECORD_CLEAR_ENABLE_RUN=OFF']
    command += ['-DIVALICE_PRIVATE_'+name+'_DIR=' for name in ('SYNC', 'DELAY', 'PROTOCOL', 'POST_SYNC', 'EXMEM', 'LEAF', 'MEMORY', 'PAIR', 'INIT', 'RECORD_CLEAR')]
    reads.stable(); stable(before)
    inherited.prepared.tool({}, 'cmake', command, out/'configure-private.log', 180)
    reads.stable(); stable(before)
    inherited.prepared.tool({}, 'cmake', [str(cmake), '--build', str(directory), '--config', 'Release', '--parallel', '2',
        '--target', 'native_status_return_test', '--', '/nr:false'], out/'build-private.log', 180)
    _, details = build_checks(reads, out, old)
    record = {'schema': 1, 'profile': PROFILE, 'source_snapshot': before, **details,
        'configure_exit': 0, 'build_exit': 0, 'jobs': 2, 'run_gate': 'enabled', 'original_execution': False,
        'configure_log_sha256': sha((out/'configure-private.log').read_bytes()),
        'build_log_sha256': sha((out/'build-private.log').read_bytes())}
    reads.stable(); stable(before); write_json(out/'build-record-private.json', record)
    print(json.dumps({'compilation': 'PASS', 'link': 'PASS', 'original_execution': False,
                      'live_gate': 'UNSATISFIED', 'executable_sha256': details['executable_sha256']}))


def verify(args):
    before, reads, old, _, out = verified(args)
    build = reads.load(out/'build-record-private.json')
    exe, details = build_checks(reads, out, old)
    expected = {'schema': 1, 'profile': PROFILE, 'source_snapshot': before, **details,
        'configure_exit': 0, 'build_exit': 0, 'jobs': 2, 'run_gate': 'enabled', 'original_execution': False,
        'configure_log_sha256': sha(reads.read(out/'configure-private.log')),
        'build_log_sha256': sha(reads.read(out/'build-private.log'))}
    if not same(build, expected): raise ValueError('complete typed image/project/ABI/build binding differs')
    reads.stable(); stable(before)
    checked = {**reads.inputs, **{str((REPO/name).resolve()): digest for name, digest in
                                {**before['python']['sources'], **before['support']}.items()}}
    return exe, checked, details['manifest_sha256'], old


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('private-root', 'source', 'experiment'):
        parser.add_argument('--'+name, type=Path, required=True)
    parser.add_argument('--cmake', type=Path)
    parser.add_argument('--stage', choices=('prepare', 'build', 'verify-source', 'verify'), required=True)
    args = parser.parse_args()
    if args.stage in ('prepare', 'build'): {'prepare': prepare, 'build': build}[args.stage](args)
    elif args.stage == 'verify':
        exe, checked, _, _ = verify(args)
        print(json.dumps({'metadata_verified': True, 'identities': len(checked), 'original_execution': False, 'live_gate': 'UNSATISFIED'}))
    else:
        _, reads, _, _, _ = verified(args)
        print(json.dumps({'source_verified': True, 'identities': len(reads.inputs),
                          'original_execution': False, 'live_gate': 'UNSATISFIED'}))


if __name__ == '__main__': main()
