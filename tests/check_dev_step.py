"""Production step protocol with authored RGB and no guest execution."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time

exe=Path(sys.argv[1]).resolve()
root=Path(tempfile.mkdtemp(prefix='dev-step-authored-',dir=sys.argv[2])).resolve()
checks=0
def check(value):
    global checks
    checks+=1
    if not value:raise AssertionError('step check %d failed'%checks)
def start(name,at=10,maximum=256,wait=3,enabled=True,step_name='interactive-step'):
    work=root/name;work.mkdir();session=work/step_name
    env=os.environ.copy()
    for key in list(env):
        if key.startswith('IVALICE_DEV_STEP_'):env.pop(key)
    if enabled:
        env.update(IVALICE_DEV_STEP_DIR=str(session),IVALICE_DEV_STEP_AT=str(at),
            IVALICE_DEV_STEP_MAX_COMMANDS=str(maximum),IVALICE_DEV_STEP_WAIT_SECONDS=str(wait))
    output=(work/'stdout.log').open('wb');error=(work/'stderr.log').open('wb')
    child=subprocess.Popen([str(exe)],env=env,stdout=output,stderr=error)
    return dict(work=work,session=session,child=child,streams=(output,error))
def state(run,seq):
    path=run['session']/('state-%04d.json'%seq)
    deadline=time.monotonic()+15
    while True:
        # Poll before reading so a child that writes its final state and exits
        # between these two operations still gets its acknowledgement read.
        exit_code=run['child'].poll()
        try:
            return json.loads(path.read_text(encoding='utf-8'))
        except FileNotFoundError as missing:
            if exit_code is not None:
                stderr=(run['work']/'stderr.log').read_text()
                raise AssertionError(f'{path}: host exited {exit_code} before acknowledgement\n{stderr}') from missing
            if time.monotonic()>=deadline:
                raise AssertionError(f'timed out waiting for {path}') from missing
        except (PermissionError,json.JSONDecodeError) as unreadable:
            # A newly published acknowledgement can be briefly locked on Windows.
            # Give an unreadable record at most one second of the original budget.
            now=time.monotonic()
            deadline=min(deadline,now+1)
            if now>=deadline:
                raise AssertionError(f'could not read {path}: {unreadable}') from unreadable
        time.sleep(.01)
def command(run,seq,text):
    directory=run['session']/'commands'
    temporary=directory/('command-%04d.tmp'%seq)
    with temporary.open('x') as file:file.write(text+'\n')
    temporary.rename(directory/('command-%04d.txt'%seq))
def finish(run,expected=0):
    check(run['child'].wait(timeout=15)==expected)
    for stream in run['streams']:stream.close()
    return (run['work']/'stdout.log').read_text()

plain=start('disabled',enabled=False)
check('AUTHORED_STEP_DONE frame=3 excluded_ns=0 buttons=0' in finish(plain))
check(not plain['session'].exists())

timing=start('timing')
initial=state(timing,0)
check(initial==dict(seq=0,supports_touch=True,status='paused',reason='ready',frame=10,mask=0,hold=0,settle=0,press_frame=None,release_frame=None,capture_dir='snapshots/slot-0'))
pixels=(timing['session']/initial['capture_dir']/'top.bmp').read_bytes()
check(len(pixels)==196730 and pixels[122:126]==bytes((7,0,10,255)))
command(timing,1,'1 16 4 3')
first=state(timing,1)
check((first['frame'],first['press_frame'],first['release_frame'])==(18,11,15))
check((first['mask'],first['hold'],first['settle'])==(16,4,3))
check((timing['session']/first['capture_dir']/'bottom.bmp').read_bytes()[122:126]==bytes((7,1,18,255)))
command(timing,2,'2 close')
closed=state(timing,2)
check(closed['status']=='closed' and closed['frame']==18 and closed['capture_dir'] is None)
output=finish(timing)
check(re.findall(r'AUTHORED_STEP_INPUT frame=([0-9]+) buttons=([0-9]+)',output)==[('11','16'),('15','0')])

# Drive the actual CLI and published acknowledgements against the native frame producer.
private=root/'DevBoot'
package=private/'startup-20261118-1'
package.mkdir(parents=True)
(package/'preparation.json').write_text('{}')
stylus=start(package/'run-01',wait=15,step_name='step')
(stylus['work']/'step-settings.json').write_text(json.dumps(dict(at=10,max_commands=256,wait_seconds=15)))
def cli(*args):
    tool=Path(__file__).resolve().parents[1]/'tools'/'step_dev_boot.py'
    result=subprocess.run([sys.executable,'-B',str(tool),'--private-root',str(private),str(stylus['work']),
                           '--wait','10',*args],capture_output=True,text=True,check=True,timeout=15)
    return json.loads(result.stdout)
check(cli('ready')['state']['frame']==10)
ack=cli('touch','255','191','--hold','3','--settle','2')['state']
check((ack['x'],ack['y'],ack['press_frame'],ack['release_frame'],ack['frame'])==(255,191,11,14,16))
ack=cli('tap','B','--hold','1','--settle','1')['state']
check('x' not in ack and 'y' not in ack and ack['frame']==19)
exported=Path(cli('close')['cold_replay'])
check(exported.read_bytes()==b'11 0 255 191\n14 0\n17 2\n18 0\n19 0\n')
log=finish(stylus)
check(re.findall(r'AUTHORED_STEP_TOUCH frame=(\d+) down=(\d+) x=(\d+) y=(\d+)',log)==
      [('11','1','255','191'),('14','0','0','0')])
check(re.findall(r'AUTHORED_STEP_INPUT frame=(\d+) buttons=(\d+)',log)==[('17','2'),('18','0')])

idle=start('idle')
state(idle,0);command(idle,1,'1 0 0 5');ack=state(idle,1)
check(ack['frame']==15 and ack['press_frame'] is None and ack['release_frame'] is None)
command(idle,2,'2 close');state(idle,2)
check('AUTHORED_STEP_INPUT' not in finish(idle))

timeout=start('timeout',wait=1)
state(timeout,0);closed=state(timeout,1)
check(closed['reason']=='wait_timeout' and closed['frame']==10)
output=finish(timeout)
check(int(re.search(r'excluded_ns=([0-9]+)',output)[1])>=900000000)

for index,text in enumerate(('2 close','1 -1 4 3','1 4096 4 3','1 1 0 3','1 0 1 3','1 1 601 3','1 1 4 0','1 1 4 3601','1 close extra','1 touch 256 0 1 1','1 touch 0 192 1 1','1 touch 0 0 0 1','1 touch -1 0 1 1','1 '*100)):
    bad=start('bad-%d'%index);state(bad,0);command(bad,1,text);ack=state(bad,1)
    check(ack['reason']=='invalid_command' and ack['frame']==10)
    check('AUTHORED_STEP_INPUT' not in finish(bad))

bounded=start('bounded',at=1,maximum=256,wait=5)
state(bounded,0)
for seq in range(1,257):
    command(bounded,seq,'%d 0 0 1'%seq)
    ack=state(bounded,seq)
    check(ack['frame']==seq+1)
check(ack['status']=='closed' and ack['reason']=='command_limit')
finish(bounded)
check(len(list((bounded['session']/'snapshots').glob('slot-*/*.bmp')))==4)
check(sum(path.stat().st_size for path in (bounded['session']/'snapshots').glob('slot-*/*.bmp'))==786920)
check(len(list(bounded['session'].glob('state-*.json')))==257)

isolation=start('isolation')
state(isolation,0);command(isolation,1,'1 0 0 1');state(isolation,1)
slot=isolation['session']/'snapshots/slot-0';original=(slot/'top.bmp').read_bytes()
(slot/'preserve.txt').write_text('authored unrelated evidence')
command(isolation,2,'2 0 0 1');finish(isolation,86)
check((slot/'preserve.txt').read_text()=='authored unrelated evidence' and (slot/'top.bmp').read_bytes()==original)
check(not (isolation['session']/'state-0002.json').exists())

overwrite=start('ack-no-overwrite')
state(overwrite,0);sentinel=overwrite['session']/'state-0001.json';sentinel.write_text('authored old state')
command(overwrite,1,'1 0 0 1');finish(overwrite,86)
check(sentinel.read_text()=='authored old state')
high_limit=start('high-limit',maximum=2048)
state(high_limit,0);command(high_limit,1,'1 close');state(high_limit,1);finish(high_limit)
for label,at,maximum in (('zero-start',0,256),('too-many',1,2049)):
    invalid=start(label,at=at,maximum=maximum);finish(invalid,86)
    check(not invalid['session'].exists())

# Keep the scratch folder for diagnosis if a check above fails.
shutil.rmtree(root)
print('DEV_STEP_NATIVE_PASS checks=%d'%checks)
