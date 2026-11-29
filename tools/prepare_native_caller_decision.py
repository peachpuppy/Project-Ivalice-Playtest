"""Fresh caller decision NOTRUN preparation. Never launches an original image.
All private mutation is gated on separately closed runtime and pipeline source
reviews. Constants left unset in this draft are fail-closed, not TODO bypasses.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import prepare_native_return_epilogue as old
import prepare_authored_caller_decision as authored
import result_classification_attempt as attempt_control
from caller_decision_profile import derive,check_private_emission,SCOPE,authored as public_profile
from caller_decision_package import package_c
from reference_source_guard import capture
from record_clear_profile import same,strict_json

REPO=Path(__file__).resolve().parents[1]
inherited=old.inherited
previous=old.previous
sha=old.sha
write_json=old.write_json
PROFILE='native-caller-decision-notrun-v1'
MANIFEST='native-caller-decision-experiment-private.json'
HISTORY='native-return-epilogue-prepare-20261105-02'
GENERATION='native-caller-decision-generate-20261105-01'
GENERATION_SHA='077b9f8ba0655a01aafb802bd1fb57c309c2cff77796a8644dec7d48179770fd'
SOURCE_REVIEW_SHA='877655766fe32ced87283963bae3e983fd5b9bc6e80d1c306d79f9bb2ab99795'
RUNTIME_REVIEW_SHA='c00f88c14436bcea8a4001a3aba74998372437d72693b353f34f431a17e62446'
CMAKE_INTEGRATION_SHA='158efe4871e5a0c7ef903b50df915aed01236a2872d4fd1988b0934ac1032ba0'
RUNTIME_FREEZE_PATH='docs/CALLER_DECISION_RUNTIME_SOURCE_FREEZE02.json'
RUNTIME_FREEZE_SHA='588928b3d76dad06041ded6547d160d6d871708510e913710982106aa3095ce8'
SOURCE_REVIEW_PATH='docs/CALLER_DECISION_PREPARATION_REVIEW01.md'
RUNTIME_REVIEW_PATH='docs/CALLER_DECISION_RUNTIME_REVIEW02.md'
ARCHIVE=REPO/'build/caller-decision-prepare-01/generation-public-snapshot-01'
PARENT_ARCHIVE=REPO/'build/return-epilogue-native-01/evidence/source01'
HISTORY_PINS={old.MANIFEST:'321b01508ba0434d09ed76e470742956d76fc1572a9e2cf37cbede8704ec7838',
 'source-contract-private.json':'102b89ee6dd5a4ed40573c272daadd1ab1532dd36526dafb56d1033a0c6b07ae',
 'build-record-private.json':'ba797c0c6dc16d46a1bec0dab21a93ac0f3a7f82e5fe001d8479a2bf97f89777',
 'admission-frozen-private.json':'39cbbd1c10dd656d345ebeec5a5959245d12bb7f5279fea303d46ff1319ecda8',
 'execution-seal-private.json':'b19c1f559ad2e311abec8e82dee9a3f43f6fe0aa0f9e34b6f9db9fd7867fdacd',
 'execution-result-private.json':'4c3d05501e53fd83c244a45194efd2348dd2a153338f2925edb7d2a89fc48ddc',
 'native-execution-private.log':'57f2bbfe1943451fbac0318242bb5dd1ec9bfe5d64a9643d12ea31d6fbd8761c'}
SOURCE_REPORT='retained-caller-continuation-20261105-01/expanded-source-bindings-private.json'
SOURCE_SHA='7c7e366aeb1d24a25d5262e5caa735cc8fde55574cebab998dea1fba8e429fdd'
CALLER_CONTRACT=old.CALLER_CONTRACT
CALLER_SHA=old.CALLER_SHA
ROOTS=('tools/prepare_native_caller_decision.py','tools/check_native_caller_decision.py',
 'tools/run_native_caller_decision.py','tools/caller_decision_transcript.py',
 'tools/caller_decision_build.py','tools/caller_decision_package.py',
 'tools/prepare_authored_caller_decision.py','tests/test_caller_decision_preparation.py',
 'tests/fixtures/caller-decision-preparation/entry_controls.py',
 'tests/fixtures/caller-decision-preparation/package_controls.py')
SCALAR_KEYS=('version','r','known','cpsr','flags','steps','memory','cycles','compiled',
 'path','now','turns','deadline','q','next','remaining','pending','events','journal')


def validate_pins():
    pins={**HISTORY_PINS,'source ledger':SOURCE_SHA,'caller contract':CALLER_SHA,'runtime freeze':RUNTIME_FREEZE_SHA}
    for name,value in [('runtime review',RUNTIME_REVIEW_SHA),('source review',SOURCE_REVIEW_SHA),
                       ('generation',GENERATION_SHA),('CMake integration',CMAKE_INTEGRATION_SHA)]:
        if value is not None:pins[name]=value
    for name,value in pins.items():
        if type(value) is not str or not re.fullmatch('[a-f0-9]{64}',value):raise ValueError('canonical SHA-256 pin: '+name)


def source_review():
    validate_pins()
    for path,wanted in [(RUNTIME_REVIEW_PATH,RUNTIME_REVIEW_SHA),(SOURCE_REVIEW_PATH,SOURCE_REVIEW_SHA)]:
        if not wanted:raise ValueError('runtime and new preparation/generator/admission SOURCE reviews must close before private mutation')
        if sha((REPO/path).read_bytes())!=wanted:raise ValueError('qualified source review receipt changed')


def snapshot():
    raw=(REPO/RUNTIME_FREEZE_PATH).read_bytes()
    if sha(raw)!=RUNTIME_FREEZE_SHA:raise ValueError('coherent runtime source inventory changed')
    frozen=strict_json(raw);support={RUNTIME_FREEZE_PATH:RUNTIME_FREEZE_SHA}
    for name,wanted in frozen['files'].items():
        if name=='CMakeLists.txt' and CMAKE_INTEGRATION_SHA:wanted=CMAKE_INTEGRATION_SHA
        if sha((REPO/name).read_bytes())!=wanted:raise ValueError('runtime source epoch drift: '+name)
        support[name]=wanted
    for name in ('tests/native_caller_decision_harness.c','tests/caller_decision_entry.inc',
                 'tests/caller_decision_witness.inc','cmake/CallerDecisionPrivate.cmake',
                 'cmake/CallerDecisionIntegration01.patch',
                 'tests/fixtures/caller-decision-preparation/CMakeLists.txt',
                 'tests/fixtures/caller-decision-preparation/entry.c',
                 'tests/fixtures/return-epilogue-v1/compiler/unprofiled_cpu.vcxproj'):
        support[name]=sha((REPO/name).read_bytes())
    for path,wanted in [(RUNTIME_REVIEW_PATH,RUNTIME_REVIEW_SHA),(SOURCE_REVIEW_PATH,SOURCE_REVIEW_SHA)]:
        if wanted:
            if sha((REPO/path).read_bytes())!=wanted:raise ValueError('qualified source review receipt drift')
            support[path]=wanted
    return {'python':capture(REPO,ROOTS),'support':support}


def stable(before):
    if snapshot()!=before:raise ValueError('complete caller preparation source/import/support closure changed')


def historical_binding(reads,manifest,admission,archive):
    historical={**manifest['source_snapshot']['python']['sources'],**manifest['source_snapshot']['support']}
    if len(historical)!=275 or len(admission['checked'])!=3751:raise ValueError('accepted236 exact275/3751 epoch required')
    if {p.relative_to(archive).as_posix() for p in archive.rglob('*') if p.is_file()}!=set(historical):raise ValueError('exact accepted236 source archive')
    names={previous.windows_path(REPO/n):n for n in historical}
    for n,h in historical.items():reads.read(archive/n,h,'public')
    for name,wanted in admission['checked'].items():
        relative=names.get(previous.windows_path(name));path=Path(name).resolve()
        if relative:
            if historical[relative]!=wanted:raise ValueError('historical admission/source relationship differs')
            path=archive/relative
        inherited.read_bound(reads,path,wanted)


def parent_projection(contract,result):
    # Access ONLY scalar fields from the accepted retained236 diagnostic rows.
    # Original frame/stack fields are neither inspected nor serialized here.
    parent=contract['authority']['diagnostic_projection']
    rows=result['outcome_rows']['witnesses']
    values=[{k:v[k] for k in ('case','first','quantum','fixture')+SCALAR_KEYS} for v in rows if v['stage']=='exit']
    matrix={(c,f,q,v) for c in range(2) for f in range(2) for q in (1,2,4) for v in range(4)}
    if len(rows)!=96 or len(values)!=48 or {tuple(v[k] for k in ('case','first','quantum','fixture')) for v in values}!=matrix:
        raise ValueError('qualified236 exact48 scalar diagnostics required')
    return {'caller_prefix_sha256':parent['caller_prefix_sha256'],'caller_rows':parent['caller_rows'],'input236':values}


def authority(args,before):
    source_review()  # Read-only private admission also requires the closed new logic.
    reads=inherited.prepared.Reads(args.private_root,args.source)
    directory=reads.root/'FunctionProbes'/HISTORY
    records={n:reads.load(directory/n,h) for n,h in HISTORY_PINS.items() if not n.endswith('.log')}
    manifest=records[old.MANIFEST];contract=records['source-contract-private.json'];admission=records['admission-frozen-private.json']
    seal=records['execution-seal-private.json'];result=records['execution-result-private.json']
    if manifest['source_contract_sha256']!=HISTORY_PINS['source-contract-private.json'] or \
       not same(seal['checked'],admission['checked']) or not same(result['checked'],admission['checked']) or \
       type(result['exit_code']) is not int or result['exit_code']!=0 or result['timed_out'] is not False or \
       result['native_verified'] is not True or result['actual_live_gate']!='PASS' or \
       result['control_synced'] is not True or result['control_error'] is not None:
        raise ValueError('immutable qualified236 full successful result required')
    historical_binding(reads,manifest,admission,PARENT_ARCHIVE)
    state,consumed=attempt_control.inspect(directory,manifest['attempt_control'])
    if state!='CONSUMED' or not same(consumed,seal['control_consumption']):raise ValueError('accepted236 consumed authority')
    raw=reads.read(directory/'native-execution-private.log',HISTORY_PINS['native-execution-private.log'])
    if result['execution_log_sha256']!=sha(raw) or result['admission_sha256']!=HISTORY_PINS['admission-frozen-private.json']:
        raise ValueError('retained result/log/admission relationship differs')
    projection=parent_projection(contract,result)
    parent=contract['authority'];report=reads.load(reads.root/'FunctionProbes'/SOURCE_REPORT,SOURCE_SHA)
    lineage=reads.load(reads.root/'FunctionProbes'/CALLER_CONTRACT,CALLER_SHA)['authority']['profile']
    origin=[list(t) for t in parent['origin_targets']]
    for pc in parent['profile']['pc']+[parent['profile']['stop']]:
        if [0,pc,0,31] not in origin:origin.append([0,pc,0,31])
    p=derive(report,parent['profile'],lineage,origin)
    if report['source']!=parent['source_mapping']:raise ValueError('same retained source mapping')
    image=reads.read(report['source']['file'],report['source']['sha256'])
    if len(image)!=report['source']['size']:raise ValueError('retained image extent')
    for row in report['facts']:
        offset=row['pc']-report['source']['base']
        if not 0<=offset<=len(image)-4 or struct.unpack_from('<I',image,offset)[0]!=row['word']:raise ValueError('retained29 facts differ')
    for name,wanted in manifest['required_files'].items():reads.read(directory/name,wanted)
    data={'profile':p,'origin_targets':origin,'source_mapping':report['source'],'generator':parent['generator'],
      'accepted236_manifest_sha256':HISTORY_PINS[old.MANIFEST],'accepted236_result_sha256':HISTORY_PINS['execution-result-private.json'],
      'source_report_sha256':SOURCE_SHA,'static_facts_cumulative':29,'fact_cap':32,'actual236_gate':'UNSATISFIED',
      'actual_W_supplied':False,'diagnostic_projection':projection,
      'factory_coverage':'source family returns known R0 zero; no skipped full-factory claim'}
    reads.stable();stable(before)
    return reads,projection,directory,manifest,data


def verify_emission(reads,directory,reference,data):
    p=data['profile'];body=reads.read(directory/'caller_decision_arm9.c').decode()
    dispatch=reads.read(directory/'caller_decision_arm9_dispatch.c').decode()
    inherited.prepared.generated_bank(body,dispatch,{pc:(w,0) for pc,w in zip(p['pc'],p['words'])})
    text=reads.read(reference/'authored_cpu0.c').decode();authored.check_emission(text,0)
    check_private_emission(body,text,p,public_profile()['profile'])


def generate(args):
    source_review();before=snapshot();reads,_,_,_,data=authority(args,before)
    out=inherited.prepared.private_path(reads.root,args.experiment)
    if out!=reads.root/'FunctionProbes'/GENERATION or out.exists() or ARCHIVE.exists():raise ValueError('fresh designated generation/source archive required')
    ARCHIVE.parent.mkdir(parents=True,exist_ok=True);ARCHIVE.mkdir()
    for n,h in {**before['python']['sources'],**before['support']}.items():
        raw=(REPO/n).read_bytes()
        if sha(raw)!=h:raise ValueError('generation source drift')
        dst=ARCHIVE/n;dst.parent.mkdir(parents=True,exist_ok=True);dst.write_bytes(raw)
    out.mkdir();reference=out/'reference-authored';authored.generate(reads.source,reference)
    bank=out/'caller-bank';bank.mkdir();p=data['profile'];mapping=data['source_mapping'];name='caller_decision_arm9'
    image=reads.read(mapping['file'],mapping['sha256']);(bank/(name+'.bin')).write_bytes(image)
    config='[program]\nname="bounded result copy and authenticated stack return"\nid="%s"\ncpu="arm9"\nload_address=%d\nsize=%d\nentry_pc=%d\nauthoritative_entry_points=true\n[identity]\nsha1="%s"\n'%(name,mapping['base'],len(image),p['pc'][0],hashlib.sha1(image).hexdigest())
    for pc in p['pc']:config+='[[entry_point]]\naddr=%d\nmode="arm"\nname="instruction_%08x"\nsize=4\n'%(pc,pc)
    (bank/(name+'.toml')).write_text(config,encoding='utf-8')
    inherited.prepared.tool(data['generator'],'generator',[data['generator']['path'],'--config',str(bank/(name+'.toml')),
        '--bin',str(bank/(name+'.bin')),'--out',str(bank),'--bank',name,'--validate-live-bytes','--inline-leaf-max-insns','0'],bank/(name+'-translation-private.log'),60)
    (bank/(name+'_identity.c')).write_text('#include "runtime_arm.h"\n_Static_assert(NDS_STATIC_CPU==0,"compiled CPU identity");\nunsigned caller_decision_arm9_static_cpu(void){return NDS_STATIC_CPU;}\n',encoding='utf-8')
    verify_emission(reads,bank,reference,data);reads.stable();stable(before)
    write_json(out/'generation-private.json',{'schema':1,'profile':PROFILE,'scope':SCOPE,'authority':data,'source_snapshot':before,
        'inputs':dict(reads.inputs),'files':{f.name:sha(f.read_bytes()) for f in bank.iterdir() if f.is_file()},
        'reference_files':{f.relative_to(reference).as_posix():sha(f.read_bytes()) for f in reference.rglob('*') if f.is_file()},'original_execution':False,'actual236_gate':'UNSATISFIED'})
    print(json.dumps({'static_generation':'PASS','functions':2,'successors_generated':False,'receipt_sha256':sha((out/'generation-private.json').read_bytes()),'original_execution':False}))


def generated_authority(reads,data):
    if not GENERATION_SHA:raise ValueError('completed generation receipt needs independent pin')
    out=reads.root/'FunctionProbes'/GENERATION;receipt=reads.load(out/'generation-private.json',GENERATION_SHA)
    if not same(receipt['authority'],data) or receipt['scope']!=SCOPE or receipt['original_execution'] is not False:raise ValueError('generation authority differs')
    historical={**receipt['source_snapshot']['python']['sources'],**receipt['source_snapshot']['support']}
    if {p.relative_to(ARCHIVE).as_posix() for p in ARCHIVE.rglob('*') if p.is_file()}!=set(historical):raise ValueError('exact generation epoch archive required')
    for n,h in historical.items():reads.read(ARCHIVE/n,h,'public')
    for folder,key in [('caller-bank','files'),('reference-authored','reference_files')]:
        directory=out/folder
        if {f.relative_to(directory).as_posix() for f in directory.rglob('*') if f.is_file()}!=set(receipt[key]):raise ValueError('exact generated/reference files required')
        for n,h in receipt[key].items():reads.read(directory/n,h)
    verify_emission(reads,out/'caller-bank',out/'reference-authored',data);return receipt


def cases(data,prior):
    peers=[b['name'] for b in prior['bank_specs'] if b['cpu']==1]
    if len(peers)!=3:raise ValueError('accepted peer identity group differs')
    return package_c(data['profile'],data['origin_targets'],peers)


def contract(before,data,reads,prior,gate,control):
    return {'schema':1,'profile':PROFILE,'scope':SCOPE,'source_snapshot':before,'authority':data,'inputs':dict(reads.inputs),
        'copied_files':prior['required_files'],'original_execution':False,'live_gate':'UNSATISFIED','entry_gate':gate,'run_permission':'OFF','attempt_control':control}


def manifest_for(out,before,data,prior,generated,gate,control):
    required=dict(prior['required_files']);required.update({'caller-bank/'+n:h for n,h in generated['files'].items()})
    required['native_caller_decision_cases.c']=sha(cases(data,prior).replace('\n',os.linesep).encode())
    return {'schema':1,'profile':PROFILE,'scope':SCOPE,'run_gate':gate,'run_permission':'OFF','original_execution':False,
        'live_gate':'UNSATISFIED','source_snapshot':before,'attempt_control':control,'bootstrap':prior['bootstrap'],
        'legacy_cases':prior['legacy_cases'],'banks':str(out/'banks'),'bank_specs':prior['bank_specs'],'required_files':required,
        'generation_receipt_sha256':GENERATION_SHA,'accepted236_manifest_sha256':HISTORY_PINS[old.MANIFEST],
        'source_contract_sha256':sha((out/'source-contract-private.json').read_bytes())}


def prepare(args):
    source_review();before=snapshot();reads,_,old_dir,prior,data=authority(args,before);generated=generated_authority(reads,data)
    out=inherited.prepared.private_path(reads.root,args.experiment);archive=REPO/'build/caller-decision-prepare-01'/(out.name+'-public-snapshot')
    if out.exists() or archive.exists():raise ValueError('fresh candidate/source archive required')
    archive.mkdir()
    for n,h in {**before['python']['sources'],**before['support']}.items():
        raw=(REPO/n).read_bytes()
        if sha(raw)!=h:raise ValueError('package source drift')
        dst=archive/n;dst.parent.mkdir(parents=True,exist_ok=True);dst.write_bytes(raw)
    control=attempt_control.initialize_new_candidate(out)
    for n,h in prior['required_files'].items():
        dst=out/n;dst.parent.mkdir(parents=True,exist_ok=True);dst.write_bytes(reads.read(old_dir/n,h))
    (out/'caller-bank').mkdir();origin=reads.root/'FunctionProbes'/GENERATION/'caller-bank'
    for n,h in generated['files'].items():(out/'caller-bank'/n).write_bytes(reads.read(origin/n,h))
    (out/'native_caller_decision_cases.c').write_text(cases(data,prior),encoding='utf-8')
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


from caller_decision_build import build_checks

def build(args):
    source_review()
    if not CMAKE_INTEGRATION_SHA or sha((REPO/'CMakeLists.txt').read_bytes())!=CMAKE_INTEGRATION_SHA or \
       'include(cmake/CallerDecisionPrivate.cmake)' not in (REPO/'CMakeLists.txt').read_text():raise ValueError('reviewed main-CMake integration is not installed/pinned')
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
        '-DIVALICE_BUILD_POST_CLASSIFICATION_TESTS=OFF','-DIVALICE_BUILD_RETURN_EPILOGUE_TESTS=OFF','-DIVALICE_BUILD_CALLER_DECISION_TESTS=OFF',
        '-DIVALICE_UPSTREAM_SOURCE_DIR='+str(reads.source),'-DIVALICE_PRIVATE_CALLER_DECISION_DIR='+str(out)]
    command+=['-DIVALICE_'+n+'_ENABLE_RUN=OFF' for n in ('RECORD_CLEAR','STATUS_RETURN','CALLER_EXCHANGE','RESULT_CLASSIFICATION','POST_CLASSIFICATION','RETURN_EPILOGUE','CALLER_DECISION')]
    if args.entry_gate=='guarded':
        command.remove('-DIVALICE_CALLER_DECISION_ENABLE_RUN=OFF');command.append('-DIVALICE_CALLER_DECISION_ENABLE_RUN=ON')
    command+=['-DIVALICE_PRIVATE_'+n+'_DIR=' for n in ('SYNC','DELAY','PROTOCOL','POST_SYNC','EXMEM','LEAF','MEMORY','PAIR','INIT','RECORD_CLEAR','STATUS_RETURN','CALLER_EXCHANGE','RESULT_CLASSIFICATION','POST_CLASSIFICATION','RETURN_EPILOGUE')]
    reads.stable();stable(before)
    inherited.prepared.tool({},'cmake',command,out/'configure-private.log',180)
    inherited.prepared.tool({},'cmake',[str(cmake),'--build',str(directory),'--config','Release','--target',
        'native_caller_decision_test','--parallel','1','--','/nr:false','/p:BuildInParallel=false'],out/'build-private.log',180)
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
