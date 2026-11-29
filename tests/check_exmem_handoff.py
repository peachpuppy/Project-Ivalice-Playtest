"""Bounded authored actual-handoff validator. Never accepts original markers."""
import re
import subprocess
import sys

def validate(output):
    lines=output.splitlines();wanted={(c,f,q,x) for c in (0,1) for f in (0,1) for q in (1,2,4) for x in range(4)}
    old={};new={};offsets={(0,1):86,(0,2):87,(0,4):89,(1,1):85,(1,2):85,(1,4):85}
    for i,line in enumerate(lines[:-1]):
        pattern=r'AUTHORED_EXMEM_(OLD_CHECKPOINT|CASE)_PASS case=([01]) first=([01]) quantum=([124]) fixture=([0-3]) steps=(\d+)(?: cpu0=128 cpu1=21 io=4)? history=(\d+) now=(\d+) deadline=(\d+) pending=1'
        m=re.fullmatch(pattern,line)
        if not m:raise ValueError('malformed authored handoff marker')
        if (' cpu0=128 cpu1=21 io=4' in line)!=(m[1]=='CASE'):raise ValueError('authored handoff full CPU/I/O payload required')
        key=tuple(map(int,m.groups()[1:5]));payload=tuple(map(int,m.groups()[5:]));table=old if m[1]=='OLD_CHECKPOINT' else new
        if key in table:raise ValueError('duplicate handoff key')
        target=(141,6,1143,1002+offsets[key[1],key[2]]+1024) if table is old else (149,10,1151,1002+offsets[key[1],key[2]]+1024)
        if payload!=target:raise ValueError('authored handoff payload differs')
        if table is new and (key not in old or old[key]!=i-1):raise ValueError('handoff checkpoint/final order differs')
        table[key]=i
    if set(old)!=wanted or set(new)!=wanted or len(lines)!=97 or lines[-1]!='AUTHORED_EXMEM_HANDOFF_PASS cases=48 root_unchanged=1 unknown_not_inputs=1':
        raise ValueError('incomplete authored actual-handoff matrix')

if __name__=='__main__':
    if len(sys.argv)!=2:raise SystemExit('one authored executable required')
    r=subprocess.run([sys.argv[1],'--handoff'],capture_output=True,text=True,timeout=20)
    if r.returncode or r.stderr:sys.stderr.write(r.stderr);raise SystemExit(r.returncode or 2)
    validate(r.stdout);sys.stdout.write(r.stdout)
