"""Execute only two freshly compiled invented entry stubs, never game banks."""
import argparse
import subprocess
from pathlib import Path


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--default',type=Path,required=True)
    p.add_argument('--guarded',type=Path,required=True)
    args=p.parse_args();count=0
    flag='--reviewed-caller-decision-batch'
    for image,extra,expected in (
        (args.default,[],64),(args.default,[flag,'authored-exact-token'],64),
        (args.guarded,[],64),(args.guarded,[flag],64),
        (args.guarded,['wrong','authored-exact-token'],64),
        (args.guarded,[flag,'wrong'],64),
        (args.guarded,[flag,'disabled'],64),
        (args.guarded,[flag,'authored-exact-token','extra'],64),
        (args.guarded,[flag,'authored-exact-token'],23)):
        result=subprocess.run([str(image)]+extra,timeout=3,capture_output=True)
        if result.returncode!=expected or result.stdout or result.stderr:
            raise ValueError('invented entry stub differs: '+str(extra))
        count+=1
    print('AUTHORED_CALLER_ENTRY_PASS cases='+str(count)+' original_inputs=0')


if __name__=='__main__':main()
