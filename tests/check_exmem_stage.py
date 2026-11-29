"""Exact authored-only stage output validator; no private/native replay inputs."""
import re
import subprocess
import sys

CASE=re.compile(r'EXMEM_STAGE_CASE case=([01]) first=([01]) quantum=([124]) fixture=([0-3]) retired=149 cpu0=128 cpu1=21 io=4 pending=1')
FINAL=re.compile(r'EXMEM_STAGE_PASS cases=48 controls=([0-9]+) assertions=([0-9]+) original_execution=0')
BUDGET='EXMEM_STAGE_BUDGET_PASS connected=4 prefix=8 rejections=14'

def validate(text):
    lines=text.splitlines()
    if len(lines)!=50:raise ValueError('expected exactly 48 case markers, budget summary and final marker')
    keys=[]
    for line in lines[:-2]:
        m=CASE.fullmatch(line)
        if not m:raise ValueError('invalid authored stage case marker')
        keys.append(tuple(map(int,m.groups())))
    expected={(c,f,q,x) for c in range(2) for f in range(2) for q in (1,2,4) for x in range(4)}
    if len(set(keys))!=48 or set(keys)!=expected:raise ValueError('duplicate or missing authored stage key')
    m=FINAL.fullmatch(lines[-1])
    if lines[-2]!=BUDGET:raise ValueError('missing exact-budget fixtures/controls')
    if not m or int(m[1])!=95 or int(m[2])<1000:raise ValueError('missing authored stage controls/checks')
    return keys

if __name__=='__main__':
    if len(sys.argv)!=2:raise SystemExit('expected one authored test executable')
    result=subprocess.run([sys.argv[1]],capture_output=True,text=True,timeout=15)
    if result.returncode or result.stderr:
        sys.stderr.write(result.stderr);sys.stdout.write(result.stdout)
        raise SystemExit(result.returncode or 2)
    validate(result.stdout);sys.stdout.write(result.stdout)
