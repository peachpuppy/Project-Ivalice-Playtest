"""Exact-frame capture checks with authored pixels/folders; no guest CPU run."""
import argparse
import importlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import run_dev_boot as runner
import retain_private_dev_boot as retention

exe=Path(sys.argv[1]).resolve()
root=Path(tempfile.mkdtemp(prefix='scene-samples-authored-',dir=sys.argv[2])).resolve()
checks=0
def check(value):
    global checks
    checks+=1
    if not value:raise AssertionError('scene capture check %d failed'%checks)

def run(label, frames=None, count=5, existing=False, checkpoint=None):
    directory=root/label
    env=os.environ.copy()
    for variable in ('IVALICE_DEV_CAPTURE_FRAMES','IVALICE_DEV_CAPTURE_FRAME_DIR','IVALICE_DEV_FRAME_DIR',
                     'IVALICE_DEV_CHECKPOINT_FRAME_DIR','IVALICE_DEV_PERFORMANCE','IVALICE_DEV_CPU_SAMPLE','IVALICE_DEV_CPU_DEVICE_SAMPLE'):
        env.pop(variable,None)
    if frames is not None:
        env['IVALICE_DEV_CAPTURE_FRAMES']=frames
        env['IVALICE_DEV_CAPTURE_FRAME_DIR']=str(directory)
    if existing:
        directory.mkdir();(directory/'preserved.txt').write_text('authored sentinel')
    argument = str(count)
    if checkpoint is not None:
        argument = 'checkpoint'
        env['IVALICE_DEV_CHECKPOINT_FRAME_DIR'] = str(checkpoint)
        env['IVALICE_DEV_WIDE'] = '0'
        env['IVALICE_DEV_RENDER_SCALE'] = '1'
        env['IVALICE_DEV_SPRITE_DUMP'] = '0'
    result = subprocess.run([str(exe), argument], env=env, capture_output=True, text=True, timeout=10)
    return directory,result

directory,result=run('ordered','5,1,3')
check(result.returncode==0)
check(re.findall(r'DEV_SAMPLE_FRAME_CAPTURED frame=([0-9]+)',result.stderr)==['1','3','5'])
check({p.name for p in directory.iterdir()}=={'frame-1','frame-3','frame-5'})
for frame in (1,3,5):
    for screen in ('top','bottom'):
        data=(directory/('frame-%d'%frame)/(screen+'.bmp')).read_bytes()
        check(data[:2]==b'BM' and len(data)==196730)
        check(data[122:126]==(bytes((3,2,frame,255)) if screen=='top' else bytes((9,frame,7,255))))
_,plain=run('disabled')
check(plain.returncode==0 and plain.stdout==result.stdout and 'DEV_SAMPLE' not in plain.stderr)
check(not (root/'disabled').exists())
eight,result=run('eight','8,7,6,5,4,3,2,1',8)
check(result.returncode==0)
check(sum(p.stat().st_size for p in eight.rglob('*.bmp'))==3147680)
late,result=run('not-reached','1,9999')
check(result.returncode==0 and {p.name for p in late.iterdir()}=={'frame-1'})
for index,value in enumerate(('0','1,1','-1','1,','1,,2','1 2','18446744073709551616','1,2,3,4,5,6,7,8,9')):
    directory,result=run('invalid-%d'%index,value)
    check(result.returncode==86 and not directory.exists())
directory,result=run('existing','1',existing=True)
check(result.returncode==86 and (directory/'preserved.txt').read_text()=='authored sentinel')

# A checkpoint uses the first finished picture. Later requests leave it intact while sampling continues.
checkpoint = root / 'checkpoint'
samples, result = run('checkpoint-samples', '2,1', checkpoint=checkpoint)
check(result.returncode == 0)
check(re.findall(r'DEV_CHECKPOINT_FRAME_CAPTURED frame=([0-9]+)', result.stderr) == ['1'])
check({path.name for path in checkpoint.iterdir()} == {'top.bmp', 'bottom.bmp'})
for name in ('top.bmp', 'bottom.bmp'):
    saved = (checkpoint / name).read_bytes()
    check(saved == (samples / 'frame-1' / name).read_bytes())
    check(saved != (samples / 'frame-2' / name).read_bytes())

check(runner.capture_frame_list('10124,9710,9900')==[9710,9900,10124])
for value in ('', '0', '1,1', '-1', '1,', '1,,2', ' 1', '1.0', '18446744073709551616', '9'*5000, ','.join(str(n) for n in range(1,10))):
    try:runner.capture_frame_list(value)
    except argparse.ArgumentTypeError:checks+=1
    else:raise AssertionError('runner accepted invalid frame list')

private=root/'runner'/'DevBoot';private.mkdir(parents=True)
out=private/'startup-20261114-100'/'run-01';out.parent.mkdir()
args=SimpleNamespace(performance=False,cpu_sample=False,replay_tail_frames=None,input_replay=None,
    window=False,save_scratch=False,frame_diagnostic=False,copy_diagnostic=False,
    capture_frames=[1,3,9],out=out,exe=exe,seconds=1)
def execute(command,stdout,stderr,timeout,env):
    check(env['IVALICE_DEV_CAPTURE_FRAMES']=='1,3,9')
    check(Path(env['IVALICE_DEV_CAPTURE_FRAME_DIR'])==out/'sampled-frames')
    for frame in (1,3):
        folder=out/'sampled-frames'/('frame-%d'%frame);folder.mkdir(parents=True)
        (folder/'top.bmp').write_bytes(b'authored')
        if frame==1:(folder/'bottom.bmp').write_bytes(b'authored')
        stderr.write(('DEV_SAMPLE_FRAME_CAPTURED frame=%d\n'%frame).encode())
    stderr.write(b'DEV_SAMPLE_FRAME_CAPTURED frame=999\n')
    return SimpleNamespace(returncode=0)
with patch.object(runner,'DEFAULT_ROOT',private),patch.object(runner.subprocess,'run',side_effect=execute):
    runner.execute(args)
record=json.loads((out/'process.json').read_text())
check(record['capture_frames_requested']==[1,3,9])
check(record['frame_captures']==[dict(frame=1,top='sampled-frames/frame-1/top.bmp',bottom='sampled-frames/frame-1/bottom.bmp')])
args.out=root/'outside-private';args.capture_frames=[1]
with patch.object(runner,'DEFAULT_ROOT',private),patch.object(runner.subprocess,'run') as launched:
    try:runner.execute(args)
    except ValueError:checks+=1
    else:raise AssertionError('outside private sample output accepted')
    check(not launched.called and not args.out.exists())
# Lexical aliases must not be resolved away before the private-output guard.
alias=private/'alias';alias.mkdir()
args.out=alias/'..'/'alias-output';args.capture_frames=[1]
with patch.object(runner,'DEFAULT_ROOT',private),patch.object(runner.subprocess,'run') as launched:
    try:runner.execute(args)
    except ValueError:checks+=1
    else:raise AssertionError('aliased sample output accepted')
    check(not launched.called and not (private/'alias-output').exists())
configured=SimpleNamespace(resolve=lambda:private,absolute=lambda:private)
args.out=private/'root-redirect-output'
with patch.object(runner,'DEFAULT_ROOT',configured),patch.object(runner,'checked',side_effect=ValueError('redirected root')), \
     patch.object(runner.subprocess,'run') as launched:
    try:runner.execute(args)
    except ValueError:checks+=1
    else:raise AssertionError('redirected configured root accepted')
    check(not launched.called and not args.out.exists())
args.out=out.parent/'run-02';args.capture_frames=[]
def disabled(command,stdout,stderr,timeout,env):
    check('IVALICE_DEV_CAPTURE_FRAMES' not in env and 'IVALICE_DEV_CAPTURE_FRAME_DIR' not in env)
    return SimpleNamespace(returncode=0)
with patch.dict(os.environ,{'IVALICE_DEV_CAPTURE_FRAMES':'1','IVALICE_DEV_CAPTURE_FRAME_DIR':'outside'}), \
     patch.object(runner.subprocess,'run',side_effect=disabled):
    runner.execute(args)
check('frame_captures' not in json.loads((args.out/'process.json').read_text()))

# Old-package cleanup must preserve intermediate BMPs just like first/last frames.
for n in range(1,5):
    package=private/('startup-20261114-%d'%n);package.mkdir()
    (package/'preparation.json').write_text('{"extra_banks":[]}')
    folder=package/'run-01'/'sampled-frames'/'frame-1';folder.mkdir(parents=True)
    (folder/'top.bmp').write_bytes(b'authored preserved screenshot')
    (folder/'bottom.bmp').write_bytes(b'authored preserved screenshot')
(out.parent/'preparation.json').write_text('{"extra_banks":[]}')
plan=retention.plan(private,out.parent,keep_recent=3)
check(not plan['files'])
check(all(p.read_bytes()==b'authored preserved screenshot' for p in private.glob('startup-*/run-01/sampled-frames/frame-1/*.bmp') if p.parent.parent.parent.parent!=out.parent))
# Keep the scratch folder for diagnosis if a check above fails.
shutil.rmtree(root)
print('SCENE_SAMPLES_PASS checks=%d'%checks)
