"""Run authored native loads and stores through the ordinary development bus."""
from pathlib import Path
import subprocess
import sys
import tempfile

exe=Path(sys.argv[1]).resolve()
cases=[(1,'w8',0,True),(1,'w16',2,True),(1,'w32',4,True),
       (1,'w8',0x3fff,True),(1,'w16',0x3ffe,True),(1,'w32',0x3ffc,True),
       (1,'w8',0x4000,False),(1,'w16',0x4000,False),(1,'w32',0x4000,False),
       (1,'cross',0x3ffe,False),(0,'w32',4,False),(1,'r32',4,False),(1,'mapped',4,True)]
with tempfile.TemporaryDirectory() as temp:
    for cpu,op,address,ok in cases:
        run=subprocess.run([str(exe),temp,'boot-rom-bus',str(cpu),op,hex(address)],capture_output=True,text=True)
        if ok:
            assert run.returncode==0 and 'DEV_BOOT_PASS boot-rom-bus' in run.stdout, (cpu,op,address,run.stderr)
        else:
            reason = 'unmapped memory' if op=='r32' else 'unmapped or read-only memory'
            assert run.returncode==86 and reason in run.stderr,(cpu,op,address,run.stderr)
print(f'{len(cases)} authored CPU, read/write, mapped, width and boundary cases passed')
