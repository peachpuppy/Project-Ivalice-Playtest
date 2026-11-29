"""Private main-ARM9 memory milestone. No overlays, ARM7, hardware or fallback.

Public code contains generic tooling only. Original instructions, source, logs,
reference cases and executables are written only under an explicit private root.
"""
import argparse
import csv
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import uuid

from probe_arm9_translation import ROM_SHA256, UPSTREAM_COMMIT, digest, inside, run_logged, verify_provenance
from probe_arm9_function import abi_globals, command
from arm9_copy_reference import prove_copy, expected_registers
from arm9_symbol_names import naming_record
import ivalice_paths

BASE, SIZE = 0x02000000, 0x121678
REPO = Path(__file__).resolve().parents[1]


def private_paths(root, paths):
    root = root.resolve()
    if inside(root, REPO):
        raise RuntimeError('Private root must be outside repository')
    resolved = [p.resolve() for p in paths]
    if any(inside(p, REPO) or not inside(p, root) for p in resolved):
        raise RuntimeError('All private data paths must be outside repository and inside private root')
    return resolved


def build_adapter(source, vcvars):
    revision = subprocess.check_output(['git','--git-dir='+str(source/'.git'),'rev-parse','HEAD'],text=True).strip()
    if revision != UPSTREAM_COMMIT:
        raise RuntimeError('Upstream revision changed')
    work = REPO/'build/decoder-adapter'/uuid.uuid4().hex
    work.mkdir(parents=True)
    core=source/'external/arm-recomp-core/common'
    sources=[REPO/'tools/arm9_decode_stream.cpp']+[core/n for n in ('arm_decode.cpp','thumb_decode.cpp','arm_ir.cpp')]
    for p in sources+[vcvars]:
        if any(c in str(p) for c in '\"%\r\n!&|<>^'):
            raise RuntimeError('Unsupported shell path')
    exe=work/'decode.exe'
    batch='@echo off\ncall "{}" > environment.log 2>&1\nif errorlevel 1 exit /b 1\ncl /nologo /EHsc /std:c++20 /O2 /W3 /I"{}" {} /Fe:"{}" > build.log 2>&1\nexit /b %errorlevel%\n'.format(vcvars,core,' '.join('"'+str(p)+'"' for p in sources),exe)
    wrapper=work/'build.cmd';wrapper.write_text(batch,encoding='utf-8')
    subprocess.run([os.environ.get('COMSPEC','cmd.exe'),'/d','/c',str(wrapper)],cwd=str(work),check=True,timeout=120)
    return exe


def decode(exe, blob, base, mode='arm', output=None):
    # No filenames accepted by the adapter; it sees only supplied bounded bytes.
    if output:
        with output.open('wb') as stream:
            subprocess.run([str(exe),mode,str(base)],input=blob,stdout=stream,stderr=subprocess.PIPE,check=True,timeout=30)
        text=output.read_text(encoding='utf-8')
    else:
        text=subprocess.check_output([str(exe),mode,str(base)],input=blob,timeout=30).decode('utf-8')
    return [{k:(v if k=='op' else int(v)) for k,v in row.items()} for row in csv.DictReader(io.StringIO(text),delimiter='\t')]


def copy_contract(rows):
    """Strict symbolic copy proof from decoded facts, not a numerical oracle.

    Admit straight-line unconditional pointer-relative loads/stores/moves and a
    BX-lr. Track values symbolically; reject alias ambiguity, stack/hardware,
    unknown writes, flags and arithmetic. Runtime cases use separate buffers.
    """
    registers={0:('ptr',0,0),1:('ptr',1,0)}
    transfers=[]
    source_root=None
    for i,r in enumerate(rows):
        op=r['op'].lower()
        if r['cond']!=14 or r['undefined'] or r['flags']:
            return None
        is_return=(op=='bx' and r['rm']==14) or (op=='mov' and r['rd']==15 and not r['immediate'] and r['srm']==14 and not r['sreg'] and r['stype']==0 and r['samount']==0)
        if is_return:
            if i!=len(rows)-1 or not transfers:
                return None
            return {'transfers':transfers,'registers':registers,'source_root':source_root,'destination_root':1-source_root}
        if r['pcwrite'] or r['call'] or r['indirect']:
            return None
        if op=='mov' and not r['immediate'] and not r['sreg'] and r['stype']==0 and r['samount']==0:
            if r['rd']>=13 or r['srm'] not in registers:
                return None
            registers[r['rd']]=registers[r['srm']]
        elif op in ('add','sub') and r['immediate'] and r['rd']<13:
            pointer=registers.get(r['rn'])
            if not pointer or pointer[0]!='ptr':return None
            registers[r['rd']]=('ptr',pointer[1],pointer[2]+(r['imm'] if op=='add' else -r['imm']))
        elif op in ('ldm','stm'):
            pointer=registers.get(r['brn'])
            regs=[j for j in range(16) if r['regs']&(1<<j)]
            if not pointer or pointer[0]!='ptr' or not regs or max(regs)>=13:return None
            if r['bl_wb'] and r['brn'] in regs:return None
            count=len(regs)
            offset=pointer[2]+(4 if r['bl_pre'] else 0) if r['bl_add'] else pointer[2]-4*count+(0 if r['bl_pre'] else 4)
            if offset<0 or offset+4*count>128 or offset%4:return None
            if op=='ldm':
                if source_root is not None and source_root!=pointer[1]:return None
                source_root=pointer[1]
                for j,reg in enumerate(regs):registers[reg]=('value',offset+4*j,4)
            else:
                if source_root is None or pointer[1]==source_root:return None
                for j,reg in enumerate(regs):
                    value=registers.get(reg)
                    if not value or value[0]!='value' or value[2]!=4:return None
                    transfers.append((offset+4*j,value[1],4))
            if r['bl_wb']:registers[r['brn']]=('ptr',pointer[1],pointer[2]+4*count*(1 if r['bl_add'] else -1))
        elif op in ('ldr','str','ldrb','strb','ldrh','strh'):
            if not r['pre'] or r['wb'] or r['mreg'] or r['rd']>=13:
                return None
            pointer=registers.get(r['mrn'])
            if not pointer or pointer[0]!='ptr':
                return None
            offset=pointer[2]+(r['moffset'] if r['add'] else -r['moffset'])
            width=1 if op.endswith('b') else 2 if op.endswith('h') else 4
            if offset<0 or offset+width>128 or offset%width:
                return None
            if op.startswith('ldr'):
                if source_root is not None and source_root!=pointer[1]: return None
                source_root=pointer[1]
                registers[r['rd']]=('value',offset,width)
            else:
                value=registers.get(r['rd'])
                if source_root is None or pointer[1]==source_root or not value or value[0]!='value' or value[2]!=width:
                    return None
                transfers.append((offset,value[1],width))
        else:
            return None
    return None


def find_candidates(rows):
    targets={}
    for r in rows:
        if r['op'].lower()=='bl' and r['cond']==14:
            targets.setdefault(r['target'],[]).append(r['pc'])
    found=[]
    for index,r in enumerate(rows):
        if r['pc'] not in targets:
            continue
        for count in range(2,min(65,len(rows)-index+1)):
            block=rows[index:index+count]
            last=block[-1]
            if (last['op'].lower()=='bx' and last['rm']==14) or (last['op'].lower()=='mov' and last['rd']==15):
                contract=copy_contract(block)
                if contract and len(block)>=8 and len(contract['transfers'])>=3:
                    found.append({'address':r['pc'],'bytes':4*count,'instructions':count,
                                  'transfers':contract['transfers'],'contract':contract,'direct_sites':targets[r['pc']],
                                  'rows':block})
                break
            if last['pcwrite'] or last['undefined'] or last['cond']!=14:
                break
    return sorted(found,key=lambda c:(-len(c['transfers']),-c['bytes'],-len(c['direct_sites']),c['address']))


def analyze(args,exe):
    rom,out=private_paths(args.private_root,[args.rom,args.out])
    if out.exists():raise RuntimeError('Use a fresh private output')
    if rom.stat().st_size!=134217728 or digest(rom)!=ROM_SHA256:
        raise RuntimeError('ROM identity mismatch')
    with rom.open('rb') as stream:
        header=stream.read(64)
        if struct.unpack_from('<4I',header,0x20)!=(0x4000,0x02000800,BASE,SIZE):
            raise RuntimeError('Unexpected main ARM9 layout')
        stream.seek(0x4000);image=stream.read(SIZE)
    if len(image)!=SIZE:raise RuntimeError('Truncated ARM9')
    out.mkdir(parents=True)
    (out/'arm9-private.bin').write_bytes(image)
    rows=decode(exe,image,BASE,output=out/'decoded-arm-private.tsv')
    candidates=find_candidates(rows)
    (out/'candidates-private.json').write_text(json.dumps(candidates,indent=2)+'\n')
    summary={'rom_identity':'PASS','main_arm9_bytes':len(image),'decoded_arm_words':len(rows),
             'strict_copy_candidates':len(candidates),'largest_instructions':candidates[0]['instructions'] if candidates else None,
             'largest_transfer_count':len(candidates[0]['transfers']) if candidates else None,
             'evidence_directory':str(out),'execution_attempted':False}
    (out/'analysis-summary.json').write_text(json.dumps(summary,indent=2)+'\n')
    print(json.dumps(summary,indent=2))


def run_native(args,exe):
    paths=[p for p in (args.out,args.rom,args.candidate_file) if p is not None]
    private_paths(args.private_root,paths)
    out=args.out.resolve()
    if out.exists():raise RuntimeError('Use a fresh private output')
    provenance='authored'
    if args.synthetic:
        words=[0xE8B0003C,0xE8A1003C]*4+[0xE12FFF1E]
        address=0x02010000
        rows=decode(exe,struct.pack('<9I',*words),address)
        candidate={'rows':rows,'address':address,'direct_sites':[]}
    else:
        if args.rom.stat().st_size!=134217728 or digest(args.rom)!=ROM_SHA256:raise RuntimeError('ROM identity mismatch')
        candidates=json.loads(args.candidate_file.read_text(encoding='utf-8'))
        candidate=None
        for c in candidates:
            try:
                proof=prove_copy([r['raw'] for r in c['rows']])
                if c['bytes']>=32 and proof['copy_bytes']>=12:
                    candidate=c;break
            except ValueError:
                continue
        if candidate is None:raise RuntimeError('No independently provable sufficiently large copy candidate')
        words=[r['raw'] for r in candidate['rows']];address=candidate['address']
        if address%4 or not BASE<=address<address+4*len(words)<=BASE+SIZE:raise RuntimeError('Candidate outside main ARM9')
        with args.rom.open('rb') as stream:
            stream.seek(0x4000+address-BASE)
            if stream.read(4*len(words))!=struct.pack('<{}I'.format(len(words)),*words):raise RuntimeError('Original candidate bytes mismatch')
            if not candidate['direct_sites']:raise RuntimeError('No inbound-call evidence')
            for site in candidate['direct_sites']:
                if site%4 or not BASE<=site<=BASE+SIZE-4:raise RuntimeError('Bad caller metadata')
                stream.seek(0x4000+site-BASE);w=struct.unpack('<I',stream.read(4))[0]
                delta=w&0xffffff
                if delta&0x800000:delta-=0x1000000
                if w>>24!=0xEB or site+8+delta*4!=address:raise RuntimeError('Original direct-call evidence mismatch')
        provenance='original_main_arm9'
    proof=prove_copy(words)
    ir_contract=copy_contract(candidate['rows'])
    if not ir_contract or proof['transfers']!=[tuple(t) for t in ir_contract['transfers']]:raise RuntimeError('Independent/IR contracts disagree')
    copy_bytes=proof['copy_bytes']
    if any(term[0]=='value' and term[1]+term[2]>copy_bytes for term in proof['registers'].values()):raise RuntimeError('Register reads exceed proven copy range')
    count_reads=sum((r['regs'].bit_count() if hasattr(int,'bit_count') else bin(r['regs']).count('1')) if r['op'].lower()=='ldm' else 1 if r['op'].lower() in ('ldr','ldrb','ldrh') else 0 for r in candidate['rows'])
    out.mkdir(parents=True)
    result={'input_kind':provenance,'routine_bytes':4*len(words),'instructions':len(words),'copy_bytes':copy_bytes,
            'case_count':12,'direct_reference_count':len(candidate['direct_sites']),'source_generated':False,
            'provenance_verified':False,'compiled_linked_x64':False,'native_verified':False,
            'interpreter_linked':False,'game_booted':False,'evidence_directory':str(out)}
    try:
        # Independent expectations fixed before code generation and native runs.
        cases=[]
        for case in range(12):
            data=bytes((0 if case==0 else 255 if case==1 else i if case==2 else 255-i if case==3 else (i*(case*2+1)+case*37)^(i>>2))&255 for i in range(128))
            registers=[0x13570000+i for i in range(16)]
            registers[14]=0x0F000000;registers[15]=0x0F000000
            for reg,value in expected_registers(proof,data,0x02300000,0x02301000).items():registers[reg]=value
            cases.append({'input':list(data),'registers':registers,'flags':[0,0x80000000,0x40000000,0x20000000,0x10000000,0xf0000000][case%6]})
        (out/'reference-private.json').write_text(json.dumps({'proof':proof,'cases':cases},indent=2)+'\n')
        (out/'copy_cases.inc').write_text('\n'.join('{{{}}},'.format(','.join((
            '{'+','.join(str(n) for n in c['input'])+'}',str(c['flags'])+'u',
            '{'+','.join('0x{:08X}u'.format(n) for n in c['registers'])+'}'))) for c in cases)+'\n')
        blob=struct.pack('<{}I'.format(len(words)),*words)
        (out/'fragment.bin').write_bytes(blob)
        (out/'candidate-private.json').write_text(json.dumps(candidate,indent=2)+'\n')
        bank='native_arm9_memory'
        entry_name=f'arm9_copy_{copy_bytes}_bytes_aligned_disjoint'
        config=out/'fragment.toml'
        config.write_text('[program]\nname="bounded memory routine"\nid="memory_probe"\n'
                          'load_address={}\nsize={}\nentry_pc={}\nauthoritative_entry_points=true\n'
                          '[identity]\nsha1="{}"\n[[entry_point]]\naddr={}\nmode="arm"\n'
                          'name="{}"\nsize={}\n'.format(address,len(blob),address,hashlib.sha1(blob).hexdigest(),
                                                         address,entry_name,len(blob)))
        translator=args.source/'recompiler/build-ivalice/nds_recompile.exe'
        env=os.environ.copy();env['NDSRECOMP_NO_RELOC_SCAN']='1'
        common=[str(translator),'--config',str(config),'--bin',str(out/'fragment.bin')]
        run_logged(common+['--audit'],out,'audit.log',env)
        run_logged(common+['--out',str(out),'--bank',bank,'--validate-live-bytes','--inline-leaf-max-insns','0'],out,'translation.log',env)
        result['source_generated']=True
        if verify_provenance(out,bank,blob,address,None if args.synthetic else 0x4000+address-BASE)!=len(words):raise RuntimeError('Incomplete emission')
        result['provenance_verified']=True
        header=(args.source/'recompiler/armv4t/runtime_arm.h').read_text(encoding='utf-8')
        (out/'abi_globals.inc').write_text(abi_globals(header))
        (out/'probe_config.h').write_text('#include "native_arm9_memory.h"\nextern const NdsDispatchEntry g_dispatch_native_arm9_memory[];\nextern const unsigned g_dispatch_native_arm9_memory_len;\n#define PROBE_DISPATCH g_dispatch_native_arm9_memory\n#define PROBE_DISPATCH_LEN g_dispatch_native_arm9_memory_len\n#define PROBE_RETURN_PC 0x0F000000u\n#define PROBE_ENTRY {}u\n#define PROBE_INSTRUCTIONS {}u\n#define PROBE_COPY_BYTES {}u\n#define PROBE_READS {}u\n#define PROBE_WRITES {}u\n#define PROBE_SOURCE_REG {}u\n#define PROBE_DEST_REG {}u\n'.format(address,len(words),copy_bytes,count_reads,len(proof['transfers']),proof['source_root'],proof['destination_root']))
        shutil.copyfile(str(REPO/'tests/arm9_memory_harness.c'),str(out/'arm9_memory_harness.c'))
        for p in (args.source,args.vcvars,out):
            if any(c in str(p) for c in '\"%\r\n!&|<>^'):raise RuntimeError('Unsupported shell path')
        wrapper=out/'build.cmd'
        wrapper.write_text('@echo off\ncall "{}" > environment.log 2>&1\nif errorlevel 1 exit /b 1\ncl /nologo /TC /std:c11 /O2 /W3 /DNDS_STATIC_CPU=0 /DNDS_PROFILE_MEM_TIMING=1 /I"{}" /I"{}" native_arm9_memory.c native_arm9_memory_dispatch.c arm9_memory_harness.c /Fetest.exe /link /MACHINE:X64 > build.log 2>&1\nexit /b %errorlevel%\n'.format(args.vcvars,args.source/'recompiler/armv4t',args.source/'external/arm-recomp-core/common'))
        command([os.environ.get('COMSPEC','cmd.exe'),'/d','/c',str(wrapper)],out,'build-driver.log')
        native=out/'test.exe'
        with native.open('rb') as stream:
            if stream.read(2)!=b'MZ':raise RuntimeError('Missing executable')
            stream.seek(0x3c);offset=struct.unpack('<I',stream.read(4))[0];stream.seek(offset)
            if stream.read(6)!=b'PE\x00\x00\x64\x86':raise RuntimeError('Not AMD64 PE')
        result['compiled_linked_x64']=True
        command([str(native)],out,'native.log')
        if 'NATIVE_MEMORY_PASS cases=12' not in (out/'native.log').read_text():raise RuntimeError('Missing result summary')
        controls={}
        for control,code in [('wrong-answer',2),('read-oob',86),('write-oob',86),('source-write',86),('unknown-dispatch',86),('bad-return',86),('budget',86)]:
            command([str(native),'--'+control],out,control+'.log',expected=code)
            controls[control]=code
        verify_controls(out)
        symbol = naming_record(address, words, entry_name, 'observed_behavior', [
            'independent raw ARM copy proof and decoded transfer comparison',
            '12 native cases with disjoint aligned buffers and checked CPU/memory state',
        ])
        symbol['bank'] = bank
        (out/'symbol-names-private.json').write_text(json.dumps([symbol],indent=2)+'\n',encoding='utf-8')
        result.update(native_verified=True,controls=controls,executable_sha256=digest(native),translator_sha256=digest(translator),
                      input_sha256=hashlib.sha256(blob).hexdigest(),reference='independent raw encoding proof + direct byte-copy oracle',
                      checked_state='all CPU registers/banked state/CPSR, PC, source/destination/canaries, exact accesses and retired instructions')
    finally:
        (out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result,indent=2))


def verify_controls(out):
    for control,marker in [('wrong-answer','RESULT_MISMATCH case=0'),('read-oob','invalid read'),
                           ('write-oob','invalid write'),('source-write','invalid write'),
                           ('unknown-dispatch','unknown dispatch'),('bad-return','unexpected return PC'),
                           ('budget','execution budget')]:
        if marker not in (out/(control+'.log')).read_text(encoding='utf-8'):
            raise RuntimeError('Control failed for unexpected reason: '+control)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source',type=Path,default=ivalice_paths.NDSRECOMP)
    parser.add_argument('--vcvars',type=Path,default=Path('C:/Program Files/Microsoft Visual Studio/18/Community/VC/Auxiliary/Build/vcvars64.bat'))
    parser.add_argument('--private-root',type=Path)
    parser.add_argument('--rom',type=Path)
    parser.add_argument('--out',type=Path)
    parser.add_argument('--adapter',type=Path)
    parser.add_argument('--analyze',action='store_true')
    parser.add_argument('--run',action='store_true')
    parser.add_argument('--synthetic',action='store_true')
    parser.add_argument('--candidate-file',type=Path)
    args=parser.parse_args()
    args.source=args.source.resolve();args.vcvars=args.vcvars.resolve()
    if args.run and not all((args.private_root,args.out)):
        parser.error('Native tests require explicit private root/output')
    if args.run and not args.synthetic and not all((args.rom,args.candidate_file)):
        parser.error('Original native tests require explicit ROM and candidate file')
    if args.analyze and not all((args.private_root,args.rom,args.out)):
        parser.error('Analysis requires explicit private paths')
    if args.analyze:private_paths(args.private_root,[args.rom,args.out])
    if args.run:
        private_paths(args.private_root,[p for p in (args.out,args.rom,args.candidate_file) if p is not None])
        revision=subprocess.check_output(['git','--git-dir='+str(args.source/'.git'),'rev-parse','HEAD'],text=True).strip()
        if revision!=UPSTREAM_COMMIT:raise RuntimeError('Upstream revision changed')
        if digest(args.source/'recompiler/build-ivalice/nds_recompile.exe')!='b64d41cf1ef73fafe322d9df63dbdb9df7de27415986d1f2b6a77ec29b9c2055':raise RuntimeError('Translator identity changed')
    exe=args.adapter or build_adapter(args.source.resolve(),args.vcvars.resolve())
    if args.run:
        run_native(args,exe)
    elif args.analyze:
        analyze(args,exe)
    else:
        arm=decode(exe,struct.pack('<2I',0xE1D100B0,0xE12FFF1E),BASE)
        thumb=decode(exe,struct.pack('<2H',0x2001,0x4770),BASE,'thumb')
        assert arm[0]['op'].lower()=='ldrh' and arm[1]['ret']
        assert thumb[0]['op'].lower()=='mov' and thumb[1]['ret']
        pair=decode(exe,struct.pack('<2H',0xF000,0xF802),BASE,'thumb')
        assert pair[0]['pair_target']==BASE+8 and pair[0]['pair_bytes']==4 and pair[1]['continuation_half']==1
        for mode,base,blob in [('arm',BASE,b'\0'),('arm',BASE+2,b'\0'*4),('thumb',BASE,struct.pack('<H',0xF000)),('thumb',BASE,struct.pack('<H',0xF802))]:
            result=subprocess.run([str(exe),mode,str(base)],input=blob,stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=5)
            assert result.returncode==2
        print(json.dumps({'adapter_checks':'PASS','adapter':str(exe),'game_inputs':0}))


if __name__=='__main__':
    main()
