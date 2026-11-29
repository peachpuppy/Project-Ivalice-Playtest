"""Serialize independent authored observations; never reads private inputs."""
from pathlib import Path
import argparse
import hashlib
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from prepare_native_exmem import emit_observations
from prepare_exmem_proposal import derive,PARAMETERS
from test_exmem_proposal import authored_row,RAW

BASE=0x02010000
def rows():
    output=[]
    for c in (0,1):
        for first in (0,1):
            for q in (1,2,4):
                r=authored_row(c,first,q);e=r['endpoint'];start=r['start_accounting']
                start.update(now=1002,turns=702,cpu_steps=[11,21],memory_ops=[7,9],history_events=4,delay_used=7)
                e.update(now=1143,turns=843,cpu_steps=[131,42],memory_ops=[9,11],whole_history_events=6,delay_used=1031)
                r['additional_memory_ops']=[2,2]
                # Literal authored register/stack identities after two compiled BLs.
                for cpu in (0,1):
                    registers=[0x12340000+cpu*0x100+i for i in range(16)]
                    registers[0]=1024;registers[2]=0x04000204;registers[4]=29 if c else 17
                    registers[7]=(BASE+160)|1;registers[8]=BASE+1024;registers[10]=0x02410000+1024
                    registers[13]=BASE+1280+cpu*384;registers[14]=BASE+(20 if cpu else 4)
                    registers[15]=BASE+(160 if cpu else 736)
                    if cpu:registers[5]=registers[4]
                    p=e['cpu'][cpu];p.update(registers=registers,pc=registers[15],known_registers=[i for i in range(16) if i!=11 and (cpu or i!=1)],
                        flags=0x300000df|(32 if cpu else 0),flags_known=0x40000000,steps=21 if cpu else 120,
                        pending=[[cpu,registers[14],31,registers[13]] for _ in range(3)])
                r['stop_instruction']['pc']=BASE+736
                pending=e['pending'];pending.update(entered_at=pending['entered_at']+2,deadline=pending['deadline']+2,
                    request_pc=BASE+160,continuation=BASE+162,frames=e['cpu'][1]['pending'],sp=BASE+1664,lr=BASE+20,control=255)
                e['events']=[[2,1,BASE+140,BASE+161,0,pending['entered_at']-2],
                             [3,1,BASE+160,1024,1,pending['entered_at']]]
                for fixture in PARAMETERS:output.append(derive(r,RAW,fixture))
    return output

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--out',type=Path,required=True);a=p.parse_args()
    text=emit_observations(rows(),[int.from_bytes(RAW[i:i+4],'little') for i in range(0,32,4)])
    a.out.parent.mkdir(parents=True,exist_ok=True)
    if a.out.exists() and a.out.read_text()!=text:raise ValueError('authored serialized observations changed; fresh source identity required')
    if not a.out.exists():a.out.write_text(text)
