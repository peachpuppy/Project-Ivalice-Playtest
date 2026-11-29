"""Check the compiled AUTHORED formatter only; no original target accepted."""
from pathlib import Path
import subprocess
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from run_native_post_classification import witness_row

def main():
    exe=Path(sys.argv[1]).resolve()
    if exe.stem!='authored_post_witness_test':raise ValueError('authored formatter executable only')
    result=subprocess.run([str(exe)],stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=10)
    if result.returncode or result.stderr:raise ValueError('authored formatter failed')
    lines=result.stdout.decode('ascii').splitlines()
    if len(lines)!=2:raise ValueError('exact authored formatter record count required')
    for stage,line in zip(('input','exit'),lines):
        value=witness_row(line,'e'*64)
        expected={'stage':stage,'manifest':'e'*64,'case':1,'first':1,'quantum':4,'fixture':3,
            'version':1,'destination':6,'r':[0x12340000+i for i in range(16)],'known':0xefff,'cpsr':0xa00000df,'flags':0xc0000000,
            'steps':[12345678901,22345678901],'memory':[31,32],'cycles':[41,42],'compiled':[51,52],'path':[0x87654321,0xfedcba98],
            'now':61,'turns':62,'deadline':100,'next':0,'remaining':2,'q':[4,8],'pending':1,'events':0,'journal':[71,512]}
        if value!=expected:raise ValueError('every compiled authored scalar must match its literal oracle')
    print('AUTHORED_POST_WITNESS_PASS scalars=all records=2 original_execution=0')
if __name__=='__main__':main()
