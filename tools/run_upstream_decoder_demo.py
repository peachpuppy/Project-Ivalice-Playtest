"""Build/run authored decoder/finder demo. No game/file inputs to the helper.

Upstream implementation stays in its external checkout. Outputs are local and
ignored; no packages, interpreter, runner, TOML loader or code generator needed.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import uuid
import ivalice_paths

UPSTREAM = '54967a4e26bcd6ad46445d51bab3214decc3fd59'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ivalice_paths.NDSRECOMP)
    parser.add_argument('--vcvars', type=Path, default=Path('C:/Program Files/Microsoft Visual Studio/18/Community/VC/Auxiliary/Build/vcvars64.bat'))
    args = parser.parse_args()
    repo = Path(__file__).resolve().parents[1]
    source, vcvars = args.source.resolve(), args.vcvars.resolve()
    revision = subprocess.check_output(['git','--git-dir='+str(source/'.git'),'rev-parse','HEAD'],text=True).strip()
    if revision != UPSTREAM:
        raise RuntimeError('Unexpected upstream revision')
    core = source/'external/arm-recomp-core/common'
    inputs = [repo/'tests/upstream_decoder_demo.cpp',source/'recompiler/finder/function_finder.cpp']
    inputs += [core/name for name in ('arm_decode.cpp','thumb_decode.cpp','arm_ir.cpp')]
    for path in inputs + [vcvars, source]:
        if any(c in str(path) for c in '\"%\r\n!&|<>^'):
            raise RuntimeError('Unsupported shell character in tool path')
        if not path.exists():
            raise RuntimeError('Missing public source/compiler input')
    work = repo/'build/upstream-decoder-demo'/('authored-'+uuid.uuid4().hex)
    work.mkdir(parents=True)
    exe = work/'authored_decoder_demo.exe'
    flags = ' '.join('"'+str(p)+'"' for p in inputs)
    command = ('cl /nologo /EHsc /std:c++20 /W3 /I"{}" /I"{}" {} /Fe:"{}"'.format(
        core,source/'recompiler/finder',flags,exe))
    wrapper = work/'build.cmd'
    wrapper.write_text('@echo off\ncall "{}" > compiler-environment.log 2>&1\nif errorlevel 1 exit /b 1\n{} > build.log 2>&1\nexit /b %errorlevel%\n'.format(vcvars,command),encoding='utf-8')
    subprocess.run([os.environ.get('COMSPEC','cmd.exe'),'/d','/c',str(wrapper)],cwd=str(work),check=True,timeout=120)
    result = subprocess.run([str(exe)],cwd=str(work),stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,timeout=30)
    (work/'demo.log').write_text(result.stdout,encoding='utf-8')
    if result.returncode or 'DEMO_PASS' not in result.stdout:
        raise RuntimeError('Authored demo failed; inspect '+str(work/'demo.log'))
    rejected = subprocess.run([str(exe),'--no-input-arguments'],cwd=str(work),capture_output=True,timeout=30)
    if rejected.returncode != 2:
        raise RuntimeError('Helper argument rejection failed')
    metadata = {'upstream_commit':revision, 'result':'PASS', 'demo_exit':result.returncode,
                'argument_rejection_exit':rejected.returncode, 'game_data_accessed':False,
                'source_sha256':{str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs}}
    (work/'result.json').write_text(json.dumps(metadata,indent=2)+'\n',encoding='utf-8')
    print(result.stdout,end='')
    print('Evidence: '+str(work))


if __name__ == '__main__':
    main()
