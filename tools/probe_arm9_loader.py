"""Translate and verify the supported connected loader path. Detailed evidence private."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
from arm9_memory_probe import private_paths,BASE,SIZE
from arm9_pair_probe import logged,TRANSLATOR_SHA256,REPO
from arm9_init_probe import verify_generated
from arm9_symbol_names import block_name,naming_record
from probe_arm9_translation import ROM_SHA256,UPSTREAM_COMMIT,digest
from prepare_arm9_loader import authored,prepare
from native_probe_paths import native_init_executable
import ivalice_paths


def run(args):
    private_paths(args.private_root,[p for p in (args.out,args.rom,args.analysis,getattr(args,'post_analysis',None),getattr(args,'proof_review',None),getattr(args,'ipc_analysis',None),getattr(args,'ime_certificate',None),getattr(args,'accepted_run',None)) if p])
    out=args.out.resolve();source=args.source.resolve()
    if out.exists():raise RuntimeError('Fresh private output required')
    if subprocess.check_output(['git','--git-dir='+str(source/'.git'),'rev-parse','HEAD'],text=True).strip()!=UPSTREAM_COMMIT:
        raise RuntimeError('Upstream revision differs')
    translator=source/'recompiler/build-ivalice'/('nds_recompile.exe' if os.name=='nt' else 'nds_recompile')
    if os.name=='nt' and digest(translator)!=TRANSLATOR_SHA256:raise RuntimeError('Translator differs')
    if args.synthetic:
        if args.ipc:
            from prepare_arm9_ipc import authored as ipc_authored
            image,base,plan=ipc_authored();kind='authored_ipc_connected_initialization'
        elif args.post:
            from prepare_arm9_post_init import authored as post_authored
            image,base,plan=post_authored();kind='authored_post_initialization'
        else:image,base,plan=authored();kind='authored_loader'
    else:
        if not args.rom or not args.analysis:raise RuntimeError('Original needs ROM and completed analysis')
        if args.rom.stat().st_size!=134217728 or digest(args.rom)!=ROM_SHA256:raise RuntimeError('ROM identity differs')
        with args.rom.open('rb') as stream:
            header=stream.read(64)
            if struct.unpack_from('<4I',header,0x20)!=(0x4000,0x02000800,BASE,SIZE):raise RuntimeError('Main image layout differs')
            stream.seek(0x4000);image=stream.read(SIZE)
        base=BASE;plan=json.loads(args.analysis.read_text());kind='original_connected_copy_zero_clear'
        certificate=plan['prior_initialization_proof']
        if certificate['critical_input_overlap'] is not False or not certificate['inherited_precondition']:
            raise RuntimeError('Earlier-state certificate absent')
        if plan['guard']['result']['write_bytes']:raise RuntimeError('Earlier helper transformed the input')
        for r in plan['rows']:
            if r['pc']%4 or not BASE<=r['pc']<=BASE+SIZE-4 or struct.unpack_from('<I',image,r['pc']-BASE)[0]!=r['raw']:
                raise RuntimeError('Instruction provenance differs')
        plan['clearing_ranges']=[r for r in plan['connected']['write_ranges'] if BASE<=r[0]<BASE+SIZE]
        plan['clearing_entry']=plan['connected']['events'][-2]['target']
        if args.post:
            if not args.post_analysis or not args.proof_review:raise RuntimeError('Post-loader run requires candidate and corrected certificate audit')
            review=json.loads(args.proof_review.read_text())
            if review['accepted']!='PASS' or review['candidate']!='PASS' or review['analysis_sha256']!=digest(args.analysis) or review['candidate_sha256']!=digest(args.post_analysis) or review['image_sha256']!=hashlib.sha256(image).hexdigest() or review['certificate_source_sha256']!=digest(REPO/'tools/arm9_loader_state.py'):
                raise RuntimeError('corrected certificate audit does not match inputs/source')
            plan['prior_initialization_proof']=review['certificates']['candidate']
            from prepare_arm9_post_init import extend_plan,add_block_names
            plan=add_block_names(extend_plan(plan,json.loads(args.post_analysis.read_text())))
            for r in plan['rows']:
                if not BASE<=r['pc']<=BASE+SIZE-4 or struct.unpack_from('<I',image,r['pc']-BASE)[0]!=r['raw']:
                    raise RuntimeError('post-loader executable bytes need a different verified runtime mapping')
            kind='original_post_loader_to_ipc_boundary'
            if args.ipc:
                if not args.ipc_analysis or not args.ime_certificate or not args.accepted_run:raise RuntimeError('IPC admission evidence absent')
                cert=json.loads(args.ime_certificate.read_text());saved=json.loads((args.accepted_run/'result.json').read_text())
                if not cert['verified'] or cert['ime']!=0 or cert.get('final_ime_values')!=[0] or cert.get('certificate_source_sha256')!=digest(REPO/'tools/certify_arm9_ipc_entry.py') or cert['analysis_sha256']!=digest(args.analysis) or cert['image_sha256']!=hashlib.sha256(image).hexdigest() or cert['run_sha256']!=digest(args.accepted_run/'result.json') or cert.get('candidate_sha256')!=digest(args.ipc_analysis) or cert['prefix_source_sha256']!=digest(REPO/'tools/arm9_loader_state.py') or not saved['native_verified'] or digest(native_init_executable(args.accepted_run))!=saved['executable_sha256']:
                    raise RuntimeError('IPC certificate or accepted evidence differs')
                from prepare_arm9_ipc import extend
                plan=extend(plan,json.loads(args.ipc_analysis.read_text()))
                prior=json.loads((args.accepted_run/'loader-reference-private.json').read_text())['cases']
                plan['extensions']['ipc']['prior_cases']=prior
                for r in plan['rows']:
                    if not BASE<=r['pc']<=BASE+SIZE-4 or struct.unpack_from('<I',image,r['pc']-BASE)[0]!=r['raw']:raise RuntimeError('IPC instruction provenance differs')
                kind='original_connected_ipc_parameterized_state_to_sync_boundary'
    # Validate name fingerprints and derive deterministic seed names; no symbol
    # heuristic or guessed gameplay purpose becomes an execution permission.
    reviewed_names=[]
    for record in plan['names']:
        a=record['address'];words=list(struct.unpack_from('<{}I'.format(record['size']//4),image,a-base))
        reviewed_names.append(naming_record(a,words,record['name'],record['confidence'],record['evidence'],record))
    plan['names']=reviewed_names
    out.mkdir(parents=True)
    result={'input_kind':kind,'source_generated':False,'provenance_verified':False,'compiled_linked':False,
            'native_verified':False,'interpreter_linked':False,'game_booted':False,'platform':os.name,'evidence_directory':str(out)}
    try:
        bodies,cases=prepare(out,source/'recompiler/armv4t/runtime_arm.h',image,base,plan)
        if args.post:(out/'post-plan-private.json').write_text(json.dumps(plan,indent=2)+'\n')
        table=json.loads((out/'loader-reference-private.json').read_text())['table']
        copies=[{'module':'main_arm9','source_address':e['source'],'source_image_offset':e['source']-base,
                 'runtime_address':e['destination'],'size':e['copy_size'],
                 'sha256':hashlib.sha256(image[e['source']-base:e['source']-base+e['copy_size']]).hexdigest(),
                 'kind':'verified_byte_copy','responsibility':'unknown','executable_ownership':'unproved'} for e in table['entries']]
        (out/'copied-range-mappings-private.json').write_text(json.dumps(copies,indent=2)+'\n')
        (out/'main-image-private.bin').write_bytes(image)
        (out/'symbol-names-private.json').write_text(json.dumps(plan['names'],indent=2)+'\n')
        config='[program]\nname="verified copy zero clear"\nid="loader"\nload_address={}\nsize={}\nentry_pc={}\nauthoritative_entry_points=true\n[identity]\nsha1="{}"\n'.format(base,len(image),plan['entry'],hashlib.sha1(image).hexdigest())
        mappings=[]
        for start,words in bodies.items():
            records=[r for r in plan['names'] if r['address']<=start<r['address']+r['size']]
            if len(records)!=1:raise RuntimeError('Ambiguous block naming ownership')
            name=block_name(records[0],start);mappings.append({'address':start,'name':name,'words':len(words)})
            config+='[[entry_point]]\naddr={}\nmode="arm"\nname="{}"\nsize={}\n'.format(start,name,len(words)*4)
        (out/'block-names-private.json').write_text(json.dumps(mappings,indent=2)+'\n')
        (out/'loader.toml').write_text(config)
        env=os.environ.copy();env['NDSRECOMP_NO_RELOC_SCAN']='1'
        common=[translator,'--config',out/'loader.toml','--bin',out/'main-image-private.bin']
        logged(common+['--audit'],out,'audit.log',env)
        logged(common+['--out',out,'--bank','native_arm9_init','--validate-live-bytes','--inline-leaf-max-insns','0'],out,'translation.log',env)
        result['source_generated']=True;verify_generated(out,bodies,allow_calls=True);result['provenance_verified']=True
        shutil.copyfile(REPO/'tests/arm9_init_harness.c',out/'arm9_init_harness.c')
        build=out/'cmake-build';configure=[args.cmake,'-S',REPO,'-B',build,'-DCMAKE_BUILD_TYPE=Release','-DBUILD_TESTING=ON',
            '-DIVALICE_UPSTREAM_SOURCE_DIR='+str(source),'-DIVALICE_PRIVATE_INIT_DIR='+str(out)]
        if os.name=='nt':configure+=['-G','Visual Studio 18 2026','-A','x64']
        logged(configure,out,'cmake-configure.log')
        logged([args.cmake,'--build',build,'--config','Release','--target','native_init_test','--parallel','2'],out,'cmake-build.log')
        result['compiled_linked']=True
        ctest=Path(args.cmake).with_name('ctest.exe' if os.name=='nt' else 'ctest')
        logged([ctest,'--test-dir',build,'-C','Release','-R','^native_init','--output-on-failure'],out,'ctest.log')
        test_count=36 if args.ipc else 32 if args.post else 23
        if '100% tests passed, 0 tests failed out of {}'.format(test_count) not in (out/'ctest.log').read_text():raise RuntimeError('Private checks incomplete')
        exe=build/('Release/native_init_test.exe' if os.name=='nt' else 'native_init_test')
        if os.name=='nt':
            with exe.open('rb') as stream:
                if stream.read(2)!=b'MZ':raise RuntimeError('Missing PE')
                stream.seek(0x3c);offset=struct.unpack('<I',stream.read(4))[0];stream.seek(offset)
                if stream.read(6)!=b'PE\0\0\x64\x86':raise RuntimeError('Not AMD64')
        table=json.loads((out/'loader-reference-private.json').read_text())['table']
        result.update(native_verified=True,cases=len(cases),rejection_controls=test_count-1,static_instructions=len(plan['rows']),basic_blocks=len(bodies),
            instructions=[r['counts']['instructions'] for r in cases],reads=[r['counts']['memory_reads'] for r in cases],
            writes=[r['counts']['memory_writes'] for r in cases],calls=[r['counts']['calls'] for r in cases],
            processor_operations=[r['counts'].get('processor_operations',0) for r in cases],checkpoints=len(cases[0]['events']),
            copied_bytes=sum(e['copy_size'] for e in table['entries']),table_zero_bytes=sum(e['zero_size'] for e in table['entries']),
            clearing_bytes=sum(n for a,n in plan['clearing_ranges']),executable_sha256=digest(exe),
            translator_sha256=digest(translator),verification='independent table/byte oracle, complete boundary/final CPU state, memory, guards, exact counts and compact path/processor fingerprints')
        if args.post:result.update(pending_frames=[len(r['pending_returns']) for r in cases],
            tail_transfers=[r['counts'].get('tail_transfers',0) for r in cases],computed_transfers=[r['counts'].get('computed_transfers',0) for r in cases],
            status_reads=[r['counts'].get('status_reads',0) for r in cases],status_writes=[r['counts'].get('status_writes',0) for r in cases],
            completed_returns=[sum(e['kind']==2 for e in r['events']) for r in cases])
        if args.ipc:result.update(ipc_events=[len(r['ipc_trace']) for r in cases],
            device_state='explicit parameterized nonempty queues/control/IF; no actual boot-state or peer-order proof',
            arm7_native_executed=False,peer_responses_injected=False)
        if not args.synthetic:
            if digest(args.rom)!=ROM_SHA256:raise RuntimeError('Post-run ROM differs')
            result['post_run_rom_identity']='PASS unchanged'
    finally:(out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result,indent=2))


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','out'):parser.add_argument('--'+name,type=Path,required=True)
    for name in ('rom','analysis'):parser.add_argument('--'+name,type=Path)
    parser.add_argument('--synthetic',action='store_true')
    parser.add_argument('--post',action='store_true');parser.add_argument('--post-analysis',type=Path)
    parser.add_argument('--proof-review',type=Path)
    parser.add_argument('--ipc',action='store_true')
    for name in ('ipc-analysis','ime-certificate','accepted-run'):parser.add_argument('--'+name,type=Path)
    parser.add_argument('--source',type=Path,default=ivalice_paths.NDSRECOMP)
    parser.add_argument('--cmake',type=Path,default=Path(shutil.which('cmake') or 'C:/Program Files/Microsoft Visual Studio/18/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'))
    args=parser.parse_args()
    if args.ipc:args.post=True
    run(args)
