"""Generate, link and execute one register-only ARM leaf on Windows x64.

No DS runner or interpreter is linked. Reference answers are computed offline
by a deliberately narrow independent decoder, before the native process runs.
All retail code and code-derived answers stay in the approved private root.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

from find_arm9_leaf import operation, reference
from probe_arm9_translation import ROM_SHA256, UPSTREAM_COMMIT, digest, inside, run_logged, verify_provenance


def abi_globals(header):
    declarations = {}
    for match in re.finditer(r'^extern\s+([^;\n]+);', header, re.M):
        declaration = match[1].strip()
        if '(' in declaration or declaration.startswith('"'):
            continue
        name = re.search(r'(\w+)\s*(?:\[[^]]*\])?$', declaration)
        if not name or name[1] == 'g_nds_active':
            continue
        declarations[name[1]] = declaration + ' = {0};'
    if 'g_cpu' not in declarations:
        raise RuntimeError('Unrecognized ABI header')
    return '\n'.join(declarations.values()) + '\n'


def test_cases(words):
    # Finite numeric examples cover zero, sign boundaries, carries, truncation
    # and distinct arguments. This is not a performance/gameplay matrix.
    pairs = [(0,0), (1,0), (0,1), (1,1), (2,3), (0xffffffff,0),
             (0xffffffff,1), (0x7fffffff,1), (0x80000000,0), (0x80000000,0xffffffff),
             (0xffff,0), (0x10000,1), (0x12345678,0x89abcdef),
             (0x80000001,31), (31,0x80000001), (0xaaaaaaaa,0x55555555)]
    flags = [0,0x80000000,0x40000000,0x20000000,0x10000000,0xf0000000,0x08000000,0xf8000000]
    return [(a,b,reference(words,a,b),flags[i % len(flags)]) for i,(a,b) in enumerate(pairs)]


def command(arguments, output, log_name, expected=0):
    with (output / log_name).open('wb') as log:
        result = subprocess.run(arguments, cwd=str(output), stdout=log,
                                stderr=subprocess.STDOUT, timeout=30)
    if result.returncode != expected:
        raise RuntimeError('Unexpected exit status; inspect private/local ' + log_name)
    return result.returncode


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    choice = parser.add_mutually_exclusive_group(required=True)
    choice.add_argument('--synthetic', action='store_true')
    choice.add_argument('--candidate', type=Path)
    parser.add_argument('--rom', type=Path)
    parser.add_argument('--private-root', type=Path)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--public-repo', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--vcvars', type=Path, required=True)
    args = parser.parse_args()
    source, output, public_repo, vcvars = (p.resolve() for p in
        (args.source,args.out,args.public_repo,args.vcvars))
    if output.exists() or inside(output, source) or inside(output, public_repo):
        raise RuntimeError('Use a fresh output outside both repositories')
    revision = subprocess.run(['git','--git-dir='+str(source/'.git'),'rev-parse','HEAD'],
        stdout=subprocess.PIPE,stderr=subprocess.PIPE,check=True).stdout.decode().strip()
    if revision != UPSTREAM_COMMIT:
        raise RuntimeError('Translator checkout revision changed')
    rom_offset = None
    if args.synthetic:
        # Independently authored: double r0, add r1, return.
        words, address = [0xE1A00080,0xE0800001], 0x02010000
        image = struct.pack('<3I',*(words+[0xE12FFF1E]))
        kind, calls = 'synthetic_leaf', None
    else:
        if args.private_root is None or args.rom is None:
            raise RuntimeError('Retail mode needs explicit private root and ROM')
        private_root, rom, candidate = (p.resolve() for p in
            (args.private_root,args.rom,args.candidate))
        if not all(inside(p,private_root) for p in (output,rom,candidate)) or output == private_root:
            raise RuntimeError('Retail paths must stay inside the private root')
        if rom.stat().st_size != 134217728 or digest(rom) != ROM_SHA256:
            raise RuntimeError('Original ROM identity mismatch')
        description = json.loads(candidate.read_text(encoding='utf-8'))
        address, rom_offset = description['address'], description['rom_offset']
        image = (candidate.parent/'function.bin').read_bytes()
        if (description['rom_sha256'] != ROM_SHA256 or description['bytes'] != len(image)
                or hashlib.sha256(image).hexdigest() != description['sha256']
                or len(image) not in (8,12,16,20) or address % 4
                or not 0x02000000 <= address < address+len(image) <= 0x02121678
                or rom_offset != 0x4000+address-0x02000000):
            raise RuntimeError('Candidate metadata/identity mismatch')
        with rom.open('rb') as stream:
            stream.seek(rom_offset)
            if stream.read(len(image)) != image:
                raise RuntimeError('Candidate is not the original ROM slice')
        encoded = list(struct.unpack('<{}I'.format(len(image)//4), image))
        words = encoded[:-1]
        if encoded[-1] != 0xE12FFF1E or words != description['words']:
            raise RuntimeError('Candidate does not have the verified return boundary')
        if any(operation(word) is None for word in words):
            raise RuntimeError('Candidate exceeds the numeric leaf contract')
        # Independently recheck each declared direct ARM BL caller in the ROM.
        calls = description['direct_call_sites']
        if not calls:
            raise RuntimeError('No direct call evidence')
        with rom.open('rb') as stream:
            for site in calls:
                if site % 4 or not 0x02000000 <= site < 0x02121678-3:
                    raise RuntimeError('Invalid direct caller address')
                stream.seek(0x4000+site-0x02000000)
                word = struct.unpack('<I',stream.read(4))[0]
                displacement = word & 0xffffff
                if displacement & 0x800000: displacement -= 0x1000000
                if ((word>>24)&15 != 11 or word>>28 == 15 or site+8+4*displacement != address):
                    raise RuntimeError('Direct call evidence differs from ROM')
        kind = 'original_arm9_numeric_leaf'
    if any(operation(word) is None for word in words):
        raise RuntimeError('Unsupported reference operation')
    for path in (source,output,vcvars):
        if any(c in str(path) for c in '\"%\r\n!&|<>^'):
            raise RuntimeError('Unsupported build path character')
    executable=source/'recompiler'/'build-ivalice'/'nds_recompile.exe'
    if not executable.is_file() or not vcvars.is_file():
        raise RuntimeError('Existing translator/compiler environment not found')
    output.mkdir(parents=True)
    bank='native_arm9_leaf'
    result={'input_kind':kind,'address':'0x{:08X}'.format(address),'bytes':len(image),
            'instruction_count':len(words)+1,'direct_call_site_count':len(calls) if calls else None,
            'upstream_commit':revision,'translator_sha256':digest(executable),
            'source_generated':False,'provenance_verified':False,'linked_x64_executable':False,
            'native_execution_verified':False,'interpreter_linked':False,
            'hardware_services_supported':False,'gameplay_role_verified':False,'game_booted':False}
    try:
        cases=test_cases(words)
        # Offline reference answers are fixed before generation/native execution.
        (output/'reference-cases-private.json').write_text(json.dumps(cases,indent=2)+'\n')
        (output/'reference_cases.inc').write_text('\n'.join(
            '{{0x{:08X}u,0x{:08X}u,0x{:08X}u,0x{:08X}u}},'.format(*case) for case in cases)+'\n')
        (output/'fragment.bin').write_bytes(image)
        config=output/'fragment.toml'
        config.write_text('[program]\nname="numeric leaf"\nid="numeric_leaf"\n'
            'load_address={}\nsize={}\nentry_pc={}\nauthoritative_entry_points=true\n'
            '[identity]\nsha1="{}"\n[[entry_point]]\naddr={}\nmode="arm"\n'
            'name="entry_fragment"\nsize={}\n'.format(address,len(image),address,
                hashlib.sha1(image).hexdigest(),address,len(image)))
        env=os.environ.copy();env['NDSRECOMP_NO_RELOC_SCAN']='1'
        common=[str(executable),'--config',str(config),'--bin',str(output/'fragment.bin')]
        run_logged(common+['--audit'],output,'audit.log',env)
        run_logged(common+['--out',str(output),'--bank',bank,'--validate-live-bytes',
                           '--inline-leaf-max-insns','0'],output,'translation.log',env)
        result['source_generated']=True
        count=verify_provenance(output,bank,image,address,rom_offset)
        if count != len(words)+1:
            raise RuntimeError('Incomplete function emission')
        result['provenance_verified']=True
        header=(source/'recompiler'/'armv4t'/'runtime_arm.h').read_text(encoding='utf-8')
        (output/'abi_globals.inc').write_text(abi_globals(header))
        (output/'probe_config.h').write_text('#include "native_arm9_leaf.h"\n'
            'extern const NdsDispatchEntry g_dispatch_native_arm9_leaf[];\n'
            'extern const unsigned g_dispatch_native_arm9_leaf_len;\n'
            '#define PROBE_ENTRY 0x{:08X}u\n#define PROBE_RETURN_PC 0x0F000000u\n'
            '#define PROBE_INSTRUCTIONS {}u\n#define PROBE_DISPATCH g_dispatch_native_arm9_leaf\n'
            '#define PROBE_DISPATCH_LEN g_dispatch_native_arm9_leaf_len\n'.format(address,count))
        harness=Path(__file__).resolve().parents[1]/'tests'/'arm9_leaf_harness.c'
        shutil.copyfile(str(harness),str(output/'arm9_leaf_harness.c'))
        includes='/I"{}" /I"{}"'.format(source/'recompiler'/'armv4t',source/'external'/'arm-recomp-core'/'common')
        batch=['@echo off','call "{}" > developer-environment.log 2>&1'.format(vcvars),
            'if errorlevel 1 exit /b 1',
            'cl /nologo /TC /std:c11 /O2 /W3 /DNDS_STATIC_CPU=0 {} '
            'native_arm9_leaf.c native_arm9_leaf_dispatch.c arm9_leaf_harness.c '
            '/Fenative_leaf_test.exe /link /MACHINE:X64 > build.log 2>&1'.format(includes),
            'if errorlevel 1 exit /b 1','exit /b 0']
        (output/'build.cmd').write_text('\r\n'.join(batch)+'\r\n')
        command([os.environ.get('COMSPEC','cmd.exe'),'/d','/c',str(output/'build.cmd')],output,'build-driver.log')
        native=output/'native_leaf_test.exe'
        with native.open('rb') as stream:
            if stream.read(2)!=b'MZ': raise RuntimeError('Missing PE executable')
            stream.seek(0x3c);pe=struct.unpack('<I',stream.read(4))[0]
            stream.seek(pe)
            if stream.read(6)!=b'PE\x00\x00\x64\x86': raise RuntimeError('Executable is not AMD64 PE')
        result['linked_x64_executable']=True
        command([str(native)],output,'native-execution.log')
        text=(output/'native-execution.log').read_text()
        if 'NATIVE_LEAF_PASS cases={} instructions_per_case={} interpreter_linked=0'.format(len(cases),count) not in text:
            raise RuntimeError('Native result summary missing')
        command([str(native),'--wrong-answer-control'],output,'wrong-answer-control.log',expected=2)
        command([str(native),'--forbidden-service-control'],output,'forbidden-service-control.log',expected=86)
        if 'RESULT_MISMATCH case=0' not in (output/'wrong-answer-control.log').read_text():
            raise RuntimeError('Wrong-answer control did not catch the changed expectation')
        if 'FORBIDDEN_SERVICE: memory access' not in (output/'forbidden-service-control.log').read_text():
            raise RuntimeError('Hardware access control did not reach the tripwire')
        result.update(native_execution_verified=True,test_case_count=len(cases),
            wrong_answer_control='PASS: rejected with exit 2',
            forbidden_service_control='PASS: rejected with exit 86',
            executable_sha256=digest(native),reference_method='independent narrow offline ARM evaluator',
            checked_state='r0 result; all other registers; CPSR/banked state; PC return; retired instruction count')
    finally:
        (output/'result.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result,indent=2))
    print('Local evidence: '+str(output))


if __name__=='__main__':
    try:
        main()
    except (OSError,RuntimeError,subprocess.SubprocessError) as exc:
        print('Function probe stopped: '+str(exc),file=sys.stderr)
        sys.exit(1)
