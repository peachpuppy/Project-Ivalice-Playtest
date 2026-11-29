"""Generate C metadata exclusively from the public invented source family."""
import argparse
from pathlib import Path
import sys
ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/'tools'))
from caller_decision_profile import authored
from caller_decision_package import package_c


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--out',type=Path,required=True)
    args=p.parse_args();d=authored()
    text=package_c(d['profile'],d['origin'],['invented_peer_a','invented_peer_b','invented_peer_c'])
    if args.out.exists():
        if args.out.read_text()!=text:raise ValueError('authored package output drift')
    else:
        with args.out.open('x',encoding='utf-8',newline='\n') as stream:stream.write(text)


if __name__=='__main__':main()
