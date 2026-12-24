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
# ARM7 DMA0: source, destination, control, mapped RAM below 0x4000, expected output (None: the run must stop).
dma=[(0,0,0x81400001,False,'control=01400001 flags=00000000'),
     (0,0,0xc1400001,False,'control=41400001 flags=00000100'),
     (0x3ffc,0,0x85400001,False,'control=05400001 flags=00000000'),
     (0,0,0x81400003,False,'control=01400003 flags=00000000'),
     (0x3ffc,0,0x84400002,False,None),(0x4000,0,0x81400001,False,None),(0,0x4000,0x81400001,False,None),
     (0,0x02060000,0x81400001,False,None),(0x01000000,0,0x81400001,False,None),
     (0x02050000,0x02060000,0x85400001,False,'control=05400001 flags=00000000 stored=11223344'),
     (0x100,0x200,0x85400001,True,'control=05400001 flags=00000000 stored=11223344')]
with tempfile.TemporaryDirectory() as temp:
    for source,destination,control,mapped,expected in dma:
        run=subprocess.run([str(exe),temp,'boot-rom-dma',hex(source),hex(destination),hex(control),*(['mapped'] if mapped else [])],capture_output=True,text=True)
        case=(hex(source),hex(destination),hex(control),mapped,run.stdout,run.stderr)
        if expected:
            assert run.returncode==0 and expected+' DEV_BOOT_PASS boot-rom-dma' in run.stdout,case
        else:
            assert run.returncode==86 and 'unmapped memory' in run.stderr,case
print(f'{len(cases)} authored CPU, read/write, mapped, width and boundary cases passed; {len(dma)} ARM7 DMA cases passed')
