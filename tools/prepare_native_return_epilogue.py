"""Fresh return-epilogue NOTRUN preparation; never launch an original image.

Draft source: closed source-review pin and generation receipt are intentionally
unset. No mutating stage can proceed until the new source logic is reviewed.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import xml.etree.ElementTree as ET
import prepare_native_post_classification as old
import prepare_authored_return_epilogue as authored
import result_classification_attempt as attempt_control
from return_epilogue_profile import derive,check_private_emission,SCOPE
from return_epilogue_package import package_c
from reference_source_guard import capture
from record_clear_profile import same,strict_json

REPO=Path(__file__).resolve().parents[1]
inherited=old.inherited
previous=old.previous
sha=old.sha
write_json=old.write_json
PROFILE='native-return-epilogue-notrun-v1'
MANIFEST='native-return-epilogue-experiment-private.json'
HISTORY='native-post-classification-prepare-20261105-04'
GENERATION='native-return-epilogue-generate-20261105-01'
GENERATION_SHA='c73944720a1473f3f110fd20e1d06368b1dabcb742bf1e8ea19ade89e8af6b56'
SOURCE_REVIEW_SHA='5293ccfbff96a27bf0b78172d925fe43525c302558a356024d83e30bee80cb1c'
CMAKE_INTEGRATION_SHA='91a579bb0efa75ed5a60c42134788abe4bc76e25263c7bec6a78fd48776f3a66'
AUTHORED_FREEZE_PATH='docs/RETURN_EPILOGUE_AUTHORED_FREEZE03.json'
AUTHORED_FREEZE_SHA='8e58820ba5d06fd68ce738e1509524010f020b637c69c8513cf7121446c65950'
SOURCE_REVIEW_PATH='docs/RETURN_EPILOGUE_PREPARATION_REVIEW01.md'
ARCHIVE=REPO/'build/return-epilogue-prepare-01/generation-public-snapshot-01'
PARENT_ARCHIVE=REPO/'build/post-classification-01'/ (HISTORY+'-public-snapshot')
HISTORY_PINS={old.MANIFEST:'3a35dae706bcb7efa2e24bc5fea2db4df22abae51c8c66f03924be9606341a47',
    'source-contract-private.json':'1b9796c6705778dde59423b94d1964afafb009d6004424d9b44b62b32bd60ebc',
    'build-record-private.json':'b10dbb583c82a387b829dab219d1071c55d7270cc21003da9c05662ac8707314',
    'admission-frozen-private.json':'6e0f34b475f4061739aee223e7fc6b3e54130a7a8b8b44f6e83c9d41cfe41db2',
    'execution-seal-private.json':'95a4557a1e5feb7fb8c8397f0e4d15a1ffb44ce7cbf05372bf1e2c394e3f30b0',
    'execution-result-private.json':'265f3ace7cfd032956d20ef873103e8cad7cfdfedaa50975fa40d2197788d2aa',
    'native-execution-private.log':'59348741a9a99c5b8882d31193204fafb0bc39933d3a124f837dd276ed09e993'}
SOURCE_REPORT='retained-post-result-epilogue-20261105-01/expanded-source-bindings-private.json'
SOURCE_SHA='016e58b607aca9706aad0db9e0470bb8c40749e6fdd8ce37db607945a8ace091'
CALLER_CONTRACT='native-status-return-prepare-20261104-06/source-contract-private.json'
CALLER_SHA='feffac7fa4e5a713a14d0d3a1e2a015622a2102197beaf0a0268768d281e750e'
ROOTS=('tools/prepare_native_return_epilogue.py','tools/check_native_return_epilogue.py',
    'tools/run_native_return_epilogue.py','tools/return_epilogue_transcript.py',
    'tools/return_epilogue_package.py','tools/return_epilogue_build.py',
    'tests/test_return_epilogue_preparation.py')

def validate_pins():
    pins={**HISTORY_PINS,'source ledger':SOURCE_SHA,'caller contract':CALLER_SHA,'authored freeze':AUTHORED_FREEZE_SHA}
    for name,value in (('source review',SOURCE_REVIEW_SHA),('generation',GENERATION_SHA),('CMake integration',CMAKE_INTEGRATION_SHA)):
        if value is not None:pins[name]=value
    for name,value in pins.items():
        if type(value) is not str or not re.fullmatch('[a-f0-9]{64}',value):
            raise ValueError('canonical SHA-256 pin required: '+name)

def source_review():
    if not SOURCE_REVIEW_SHA:raise ValueError('new preparation/generator/admission SOURCE review is not closed/pinned; mutation forbidden')
    if sha((REPO/SOURCE_REVIEW_PATH).read_bytes())!=SOURCE_REVIEW_SHA:raise ValueError('closed source-review receipt changed')

def snapshot():
    prior=old.snapshot();support=dict(prior['support'])
    raw=(REPO/AUTHORED_FREEZE_PATH).read_bytes()
    if sha(raw)!=AUTHORED_FREEZE_SHA:raise ValueError('closed authored source inventory identity changed')
    frozen=strict_json(raw);support[AUTHORED_FREEZE_PATH]=AUTHORED_FREEZE_SHA
    for name,wanted in frozen['files'].items():
        if name=='CMakeLists.txt' and CMAKE_INTEGRATION_SHA:wanted=CMAKE_INTEGRATION_SHA
        if sha((REPO/name).read_bytes())!=wanted:raise ValueError('authored/runtime review epoch drift')
        support[name]=wanted
    # Main CMake remains frozen while its review is open. A later independently
    # reviewed integration delta must version this current-source policy.
    for name in ('tests/native_return_epilogue_harness.c','tests/return_epilogue_entry.inc',
                 'tests/return_epilogue_witness.inc','cmake/ReturnEpiloguePrivate.cmake',
                 'tests/fixtures/return-epilogue-v1/compiler/unprofiled_cpu.vcxproj'):
        support[name]=sha((REPO/name).read_bytes())
    if SOURCE_REVIEW_SHA:
        source_review();support[SOURCE_REVIEW_PATH]=SOURCE_REVIEW_SHA
    return {'python':capture(REPO,tuple(dict.fromkeys(ROOTS+tuple(prior['python']['roots'])))), 'support':support}

def stable(before):
    if snapshot()!=before:raise ValueError('complete return preparation source/import/support closure changed')

def parent_projection(raw,token):
    from run_native_post_classification import witness_row
    lines=raw.decode('ascii').splitlines()
    if len(lines)!=694 or not raw.endswith(b'\n') or lines[-1]!='NATIVE_POST_CLASSIFICATION_PASS conditional_schedules=48 old=221 max_additional=14 max_data=1 max_events=2 pending=1':
        raise ValueError('complete qualified234 retained transcript required')
    legacy=[];rows=[];inputs=[]
    caller=re.compile(r'NATIVE_CALLER_EXCHANGE_CASE_PASS case=([0-9]+) first=([0-9]+) quantum=([0-9]+) fixture=([0-9]+) retired=6 data=2 events=2 history=([0-9]+) now=([0-9]+) deadline=([0-9]+) cpu0_steps=([0-9]+) cpu1_steps=([0-9]+) witness=full pending=1')
    for line in lines:
        if line.startswith('NATIVE_POST_WITNESS '):
            v=witness_row(line,token)
            if v['stage']=='exit':inputs.append(v)
        match=caller.fullmatch(line)
        if match:rows.append(list(map(int,match.groups())))
        if not line.startswith(('NATIVE_POST_','NATIVE_RESULT_CLASSIFICATION_')):legacy.append(line)
    keys=lambda values:{tuple(v[:4]) for v in values}
    matrix={(c,f,q,v) for c in range(2) for f in range(2) for q in (1,2,4) for v in range(4)}
    if len(legacy)!=404 or len(rows)!=48 or keys(rows)!=matrix or len(inputs)!=48 or \
       {tuple(v[k] for k in ('case','first','quantum','fixture')) for v in inputs}!=matrix:
        raise ValueError('exact retained prefix/input diagnostic matrix')
    return {'caller_prefix_sha256':sha(('\n'.join(legacy)+'\n').encode()),'caller_rows':rows,'input234':inputs}

def historical_binding(reads,manifest,admission,archive):
    historical={**manifest['source_snapshot']['python']['sources'],**manifest['source_snapshot']['support']}
    if len(historical)!=235 or len(admission['checked'])!=3007:raise ValueError('accepted234 exact235/3007 epoch required')
    if {p.relative_to(archive).as_posix() for p in archive.rglob('*') if p.is_file()}!=set(historical):raise ValueError('exact accepted234 source archive')
    names={previous.windows_path(REPO/n):n for n in historical}
    for n,h in historical.items():reads.read(archive/n,h,'public')
    for name,wanted in admission['checked'].items():
        relative=names.get(previous.windows_path(name));path=Path(name).resolve()
        if relative:
            if historical[relative]!=wanted:raise ValueError('historical admission/source relationship differs')
            path=archive/relative
        inherited.read_bound(reads,path,wanted)

def foundation_epoch(reads):
    frozen=strict_json(reads.read(REPO/AUTHORED_FREEZE_PATH,AUTHORED_FREEZE_SHA,'public'))
    old_cmake=frozen['files']['CMakeLists.txt']
    # Preserve the closed foundation's former current path by checking its
    # archived bytes. The new integration has its own independent identity.
    reads.read(REPO/frozen['archive']/'CMakeLists.txt',old_cmake,'public')
    reads.read(REPO/'CMakeLists.txt',CMAKE_INTEGRATION_SHA or old_cmake,'public')

def authority(args,before):
    validate_pins()  # Reject mistyped constants before acquiring private inputs.
    reads=inherited.prepared.Reads(args.private_root,args.source)
    foundation_epoch(reads)
    directory=reads.root/'FunctionProbes'/HISTORY
    records={n:reads.load(directory/n,h) for n,h in HISTORY_PINS.items() if not n.endswith('.log')}
    manifest=records[old.MANIFEST];contract=records['source-contract-private.json'];admission=records['admission-frozen-private.json']
    seal=records['execution-seal-private.json'];result=records['execution-result-private.json']
    if manifest['source_contract_sha256']!=HISTORY_PINS['source-contract-private.json'] or \
       seal['checked']!=admission['checked'] or not same(result['checked'],admission['checked']) or \
       result['exit_code']!=0 or type(result['exit_code']) is not int or result['timed_out'] is not False or \
       result['native_verified'] is not True or result['actual_live_gate']!='PASS' or \
       result['control_synced'] is not True or result['control_error'] is not None:
        raise ValueError('immutable qualified234 full successful result required')
    historical_binding(reads,manifest,admission,PARENT_ARCHIVE)
    control=manifest['attempt_control'];state,consumed=attempt_control.inspect(directory,control)
    if state!='CONSUMED' or not same(consumed,seal['control_consumption']):raise ValueError('accepted234 consumed authority')
    raw=reads.read(directory/'native-execution-private.log',HISTORY_PINS['native-execution-private.log'])
    if result['execution_log_sha256']!=sha(raw) or result['admission_sha256']!=HISTORY_PINS['admission-frozen-private.json']:
        raise ValueError('retained result/log/admission relationship differs')
    projection=parent_projection(raw,HISTORY_PINS[old.MANIFEST])
    parent=contract['authority'];report=reads.load(reads.root/'FunctionProbes'/SOURCE_REPORT,SOURCE_SHA)
    caller=reads.load(reads.root/'FunctionProbes'/CALLER_CONTRACT,CALLER_SHA)['authority']['profile']
    source_caller={'call_pc':caller['pc'][12],'call_word':caller['words'][12],
        'prologue_pc':caller['pc'][13],'prologue_word':caller['words'][13],'saved_registers':caller['nested_save'],
        'stop':caller['stop'][1],'stop_word':caller['stop_word'][1]}
    origin=[list(t) for t in parent['origin_targets']]
    for pc in parent['profile']['pc']+parent['profile']['stop']:
        if [0,pc,0,31] not in origin:origin.append([0,pc,0,31])
    p=derive(report,parent['profile'],source_caller,origin)
    if report['source']!=parent['source_mapping']:raise ValueError('same retained source mapping')
    image=reads.read(report['source']['file'],report['source']['sha256'])
    if len(image)!=report['source']['size']:raise ValueError('retained image extent')
    for row in report['facts']:
        offset=row['pc']-report['source']['base']
        if not 0<=offset<=len(image)-4 or struct.unpack_from('<I',image,offset)[0]!=row['word']:raise ValueError('retained26 facts differ')
    for pc,word in zip((p['call_pc'],p['prologue_pc'],p['stop']),(p['call_word'],p['prologue_word'],p['stop_word'])):
        offset=pc-report['source']['base']
        if not 0<=offset<=len(image)-4 or struct.unpack_from('<I',image,offset)[0]!=word:raise ValueError('existing authenticated caller facts differ')
    for name,wanted in manifest['required_files'].items():reads.read(directory/name,wanted)
    data={'profile':p,'origin_targets':origin,'source_mapping':report['source'],'generator':parent['generator'],
        'accepted234_manifest_sha256':HISTORY_PINS[old.MANIFEST],'accepted234_result_sha256':HISTORY_PINS['execution-result-private.json'],
        'source_report_sha256':SOURCE_SHA,'static_facts_cumulative':26,'fact_cap':32,'actual234_gate':'UNSATISFIED',
        'actual_W_supplied':False,'diagnostic_projection':projection}
    reads.stable();stable(before)
    return reads,projection,directory,manifest,data


def verify_emission(reads,directory,reference,data):
    p=data['profile'];body=reads.read(directory/'return_epilogue_arm9.c').decode()
    dispatch=reads.read(directory/'return_epilogue_arm9_dispatch.c').decode()
    inherited.prepared.generated_bank(body,dispatch,{pc:(w,0) for pc,w in zip(p['pc'],p['words'])})
    text=reads.read(reference/'authored_cpu0.c').decode();authored.check_emission(text,0)
    check_private_emission(body,text,p)


def generate(args):
    source_review();before=snapshot();reads,_,_,_,data=authority(args,before)
    out=inherited.prepared.private_path(reads.root,args.experiment)
    if out!=reads.root/'FunctionProbes'/GENERATION or out.exists() or ARCHIVE.exists():raise ValueError('fresh designated generation/source archive required')
    ARCHIVE.parent.mkdir(parents=True,exist_ok=True);ARCHIVE.mkdir()
    for n,h in {**before['python']['sources'],**before['support']}.items():
        raw=(REPO/n).read_bytes()
        if sha(raw)!=h:raise ValueError('generation source drift')
        dst=ARCHIVE/n;dst.parent.mkdir(parents=True,exist_ok=True);dst.write_bytes(raw)
    out.mkdir();reference=out/'reference-authored';authored.main(reads.source,reference)
    bank=out/'return-bank';bank.mkdir();p=data['profile'];mapping=data['source_mapping'];name='return_epilogue_arm9'
    image=reads.read(mapping['file'],mapping['sha256']);(bank/(name+'.bin')).write_bytes(image)
    config='[program]\nname="bounded result copy and authenticated stack return"\nid="%s"\ncpu="arm9"\nload_address=%d\nsize=%d\nentry_pc=%d\nauthoritative_entry_points=true\n[identity]\nsha1="%s"\n'%(name,mapping['base'],len(image),p['pc'][0],hashlib.sha1(image).hexdigest())
    for pc in p['pc']:config+='[[entry_point]]\naddr=%d\nmode="arm"\nname="instruction_%08x"\nsize=4\n'%(pc,pc)
    (bank/(name+'.toml')).write_text(config,encoding='utf-8')
    inherited.prepared.tool(data['generator'],'generator',[data['generator']['path'],'--config',str(bank/(name+'.toml')),
        '--bin',str(bank/(name+'.bin')),'--out',str(bank),'--bank',name,'--validate-live-bytes','--inline-leaf-max-insns','0'],bank/(name+'-translation-private.log'),60)
    (bank/(name+'_identity.c')).write_text('#include "runtime_arm.h"\n_Static_assert(NDS_STATIC_CPU==0,"compiled CPU identity");\nunsigned return_epilogue_arm9_static_cpu(void){return NDS_STATIC_CPU;}\n',encoding='utf-8')
    verify_emission(reads,bank,reference,data);reads.stable();stable(before)
    write_json(out/'generation-private.json',{'schema':1,'profile':PROFILE,'scope':SCOPE,'authority':data,'source_snapshot':before,
        'inputs':dict(reads.inputs),'files':{f.name:sha(f.read_bytes()) for f in bank.iterdir() if f.is_file()},
        'reference_files':{f.relative_to(reference).as_posix():sha(f.read_bytes()) for f in reference.rglob('*') if f.is_file()},'original_execution':False,'actual234_gate':'UNSATISFIED'})
    print(json.dumps({'static_generation':'PASS','functions':2,'successors_generated':False,'receipt_sha256':sha((out/'generation-private.json').read_bytes()),'original_execution':False}))


def generated_authority(reads,data):
    if not GENERATION_SHA:raise ValueError('completed generation receipt needs independent pin')
    out=reads.root/'FunctionProbes'/GENERATION;receipt=reads.load(out/'generation-private.json',GENERATION_SHA)
    if not same(receipt['authority'],data) or receipt['scope']!=SCOPE or receipt['original_execution'] is not False:raise ValueError('generation authority differs')
    historical={**receipt['source_snapshot']['python']['sources'],**receipt['source_snapshot']['support']}
    if {p.relative_to(ARCHIVE).as_posix() for p in ARCHIVE.rglob('*') if p.is_file()}!=set(historical):raise ValueError('exact generation epoch archive required')
    for n,h in historical.items():reads.read(ARCHIVE/n,h,'public')
    for folder,key in [('return-bank','files'),('reference-authored','reference_files')]:
        directory=out/folder
        if {f.relative_to(directory).as_posix() for f in directory.rglob('*') if f.is_file()}!=set(receipt[key]):raise ValueError('exact generated/reference files required')
        for n,h in receipt[key].items():reads.read(directory/n,h)
    verify_emission(reads,out/'return-bank',out/'reference-authored',data);return receipt


def cases(data,prior):
    peers=[b['name'] for b in prior['bank_specs'] if b['cpu']==1]
    if len(peers)!=3:raise ValueError('accepted peer identity group differs')
    return package_c(data['profile'],data['origin_targets'],peers)


def contract(before,data,reads,prior,gate,control):
    return {'schema':1,'profile':PROFILE,'scope':SCOPE,'source_snapshot':before,'authority':data,'inputs':dict(reads.inputs),
        'copied_files':prior['required_files'],'original_execution':False,'live_gate':'UNSATISFIED','entry_gate':gate,'run_permission':'OFF','attempt_control':control}


def manifest_for(out,before,data,prior,generated,gate,control):
    required=dict(prior['required_files']);required.update({'return-bank/'+n:h for n,h in generated['files'].items()})
    required['native_return_epilogue_cases.c']=sha(cases(data,prior).replace('\n',os.linesep).encode())
    return {'schema':1,'profile':PROFILE,'scope':SCOPE,'run_gate':gate,'run_permission':'OFF','original_execution':False,
        'live_gate':'UNSATISFIED','source_snapshot':before,'attempt_control':control,'bootstrap':prior['bootstrap'],
        'legacy_cases':prior['legacy_cases'],'banks':str(out/'banks'),'bank_specs':prior['bank_specs'],'required_files':required,
        'generation_receipt_sha256':GENERATION_SHA,'accepted234_manifest_sha256':HISTORY_PINS[old.MANIFEST],
        'source_contract_sha256':sha((out/'source-contract-private.json').read_bytes())}


def prepare(args):
    source_review();before=snapshot();reads,_,old_dir,prior,data=authority(args,before);generated=generated_authority(reads,data)
    out=inherited.prepared.private_path(reads.root,args.experiment);archive=REPO/'build/return-epilogue-prepare-01'/(out.name+'-public-snapshot')
    if out.exists() or archive.exists():raise ValueError('fresh candidate/source archive required')
    archive.mkdir()
    for n,h in {**before['python']['sources'],**before['support']}.items():
        raw=(REPO/n).read_bytes()
        if sha(raw)!=h:raise ValueError('package source drift')
        dst=archive/n;dst.parent.mkdir(parents=True,exist_ok=True);dst.write_bytes(raw)
    control=attempt_control.initialize_new_candidate(out)
    for n,h in prior['required_files'].items():
        dst=out/n;dst.parent.mkdir(parents=True,exist_ok=True);dst.write_bytes(reads.read(old_dir/n,h))
    (out/'return-bank').mkdir();origin=reads.root/'FunctionProbes'/GENERATION/'return-bank'
    for n,h in generated['files'].items():(out/'return-bank'/n).write_bytes(reads.read(origin/n,h))
    (out/'native_return_epilogue_cases.c').write_text(cases(data,prior),encoding='utf-8')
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
    return before,reads,{**approved,'profile':data['profile'],'manifest_sha256':sha((out/MANIFEST).read_bytes())},manifest,out


from return_epilogue_build import build_checks

def build(args):
    source_review()
    if not CMAKE_INTEGRATION_SHA or sha((REPO/'CMakeLists.txt').read_bytes())!=CMAKE_INTEGRATION_SHA or \
       'include(cmake/ReturnEpiloguePrivate.cmake)' not in (REPO/'CMakeLists.txt').read_text():raise ValueError('reviewed main-CMake integration is not installed/pinned')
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
        '-DIVALICE_BUILD_POST_CLASSIFICATION_TESTS=OFF','-DIVALICE_BUILD_RETURN_EPILOGUE_TESTS=OFF',
        '-DIVALICE_UPSTREAM_SOURCE_DIR='+str(reads.source),'-DIVALICE_PRIVATE_RETURN_EPILOGUE_DIR='+str(out)]
    command+=['-DIVALICE_'+n+'_ENABLE_RUN=OFF' for n in ('RECORD_CLEAR','STATUS_RETURN','CALLER_EXCHANGE','RESULT_CLASSIFICATION','POST_CLASSIFICATION','RETURN_EPILOGUE')]
    if args.entry_gate=='guarded':
        command.remove('-DIVALICE_RETURN_EPILOGUE_ENABLE_RUN=OFF');command.append('-DIVALICE_RETURN_EPILOGUE_ENABLE_RUN=ON')
    command+=['-DIVALICE_PRIVATE_'+n+'_DIR=' for n in ('SYNC','DELAY','PROTOCOL','POST_SYNC','EXMEM','LEAF','MEMORY','PAIR','INIT','RECORD_CLEAR','STATUS_RETURN','CALLER_EXCHANGE','RESULT_CLASSIFICATION','POST_CLASSIFICATION')]
    reads.stable();stable(before)
    inherited.prepared.tool({},'cmake',command,out/'configure-private.log',180)
    inherited.prepared.tool({},'cmake',[str(cmake),'--build',str(directory),'--config','Release','--target',
        'native_return_epilogue_test','--parallel','1','--','/nr:false','/p:BuildInParallel=false'],out/'build-private.log',180)
    _,details=build_checks(reads,out,manifest,MANIFEST)
    if attempt_control.inspect(out,manifest['attempt_control'])[0]!='UNUSED':raise ValueError('candidate control changed during build')
    record={'schema':1,'profile':PROFILE,'source_snapshot':before,**details,'configure_exit':0,'build_exit':0,
        'jobs':1,'run_gate':args.entry_gate,'run_permission':'OFF','original_execution':False,'live_gate':'UNSATISFIED',
        'configure_log_sha256':sha(reads.read(out/'configure-private.log')),'build_log_sha256':sha(reads.read(out/'build-private.log'))}
    reads.stable();stable(before);write_json(out/'build-record-private.json',record)
    print(json.dumps({'compile_link':'PASS','entry_gate':args.entry_gate,'run_permission':'OFF','original_execution':False,'live_gate':'UNSATISFIED','executable_sha256':details['executable_sha256']}))


def verify(args):
    before,reads,approved,manifest,out=verified(args);record=reads.load(out/'build-record-private.json')
    exe,details=build_checks(reads,out,manifest,MANIFEST)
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
