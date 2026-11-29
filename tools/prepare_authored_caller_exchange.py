"""Six synthetic ARM sites and a separately pinned scalar oracle, no game data."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

import prepare_authored_cpu_banks as banks
from caller_exchange_profile import derive, branch, package_c, check_exchange_emission
from reference_source_guard import capture

ROOT=Path(__file__).resolve().parents[1]
ORACLE_SHA='625be0b6e4a0b9405fd99b7c9fa47b7171aa9dc6b94647d012683a9af29a235c'


def fixture():
    image=bytearray(0x5004)
    pc=[0x1000,0x1004,0x1008,0x100c,0x2000,0x2004]
    words=[0xe1a05000,0xe1a00009,0xe1a01008,branch(0x100c,0x2000),0xe1010090,0xe12fff1e]
    for address,word in zip(pc,words):struct.pack_into('<I',image,address-0x1000,word)
    struct.pack_into('<I',image,0x10,0xe1a06000)
    struct.pack_into('<2H',image,0x5000,0xdf03,0x4770)
    p=derive([{'pc':a,'raw':w} for a,w in zip(pc,words)],{'pc':0x1010,'raw':0xe1a06000},0x6000)
    entries=[('instruction_%08x'%a,a,'arm',4) for a in pc]+[('unused_delay',0x6000,'thumb',4)]
    return image,entries,p


def main(source,out):
    raw=(ROOT/'tests/fixtures/caller-exchange-v1/vectors.json').read_bytes()
    if hashlib.sha256(raw).hexdigest()!=ORACLE_SHA:raise ValueError('independent exchange oracle differs')
    sources=capture(ROOT,('tools/prepare_authored_caller_exchange.py','tools/caller_exchange_profile.py'))
    image,entries,p=fixture();banks.BASE=0x1000
    banks.prepare(source,out,(image,entries),Path(__file__))
    manifest=out/'caller-exchange-manifest.json'
    if manifest.exists():
        saved=json.loads(manifest.read_text())
        if saved['sources']!=sources or any(banks.digest(out/n)!=h for n,h in saved['files'].items()):
            raise ValueError('fresh authored exchange output required')
        return
    for cpu in (0,1):check_exchange_emission((out/('authored_cpu%d.c'%cpu)).read_text(),p['pc'][4])
    (out/'caller_exchange_package.c').write_text(package_c(p,[[0,0x1000,0,31],[1,0x6000,1,31],[1,0x6002,1,31]],
        'authored_cpu0_authored_cpu0','authored_cpu0_static','authored_cpu1_static','authored_caller_exchange_package'))
    oracle=json.loads(raw)
    cases=['{'+','.join(x+'u' for x in row[1:8])+'}' for row in oracle['cases']]
    (out/'caller_exchange_oracle.inc').write_text('static const uint32_t oracle_cases[6][7]={'+','.join(cases)+'};\n')
    if capture(ROOT,('tools/prepare_authored_caller_exchange.py','tools/caller_exchange_profile.py'))!=sources:
        raise ValueError('authored source drift')
    manifest.write_text(json.dumps({'authored_only':True,'sources':sources,
        'oracle_sha256':ORACLE_SHA,'facts':6,'files':{f.name:banks.digest(f) for f in out.iterdir() if f.is_file()}},indent=2)+'\n')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source',type=Path,required=True);parser.add_argument('--out',type=Path,required=True)
    args=parser.parse_args();main(args.source.resolve(),args.out.resolve())
