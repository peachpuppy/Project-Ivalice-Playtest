"""Project-authored protocol; no ROM/private input or instruction execution."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from prepare_authored_cpu_banks import BASE,prepare
from native_arm_admission import metadata

def branch(pc,target,condition=14,link=False):
    assert (target-pc-8)%4==0
    return condition<<28|0x0a000000|(int(link)<<24)|((target-pc-8)//4&0xffffff)

def fixture():
    # See tests/PORT_DELAY_PROTOCOL_CASES.md, authored before implementation.
    a9=[0xe1d830b0,0xe203300f,0xe1530004,branch(268,256,1),
        0xe1a01404,0xe1c810b0,0xe2844001,0xe3540004,branch(288,256,1),0xe12fff1e]
    a7=[0xe92d4020,0xe1a00006,branch(328,384,link=True),0xe1a01404,
        0xe1c810b0,0xe1d830b0,0xe203300f,0xe1530004,branch(352,340,1),
        0xe2844001,0xe3540004,branch(364,324,1),0xe8bd8020]
    image=bytearray(512)
    baseline=[0xe1d840b0,0xe204400f,0xe1d830b0,0xe203300f,0xe1530004,
              branch(20,8,0),0xe1c810b0,0xe12fff1e]
    blocks=[('baseline',0,baseline),('poll',256,a9),('peer',320,a7),('veneer',384,[0xe12fff17]),
            ('carry',416,[0xe2b11000,0xe12fff1e]),('status',432,[0xe10f4000,0xe12fff1e])]
    entries=[]
    for name,offset,words in blocks:
        struct.pack_into('<%dI'%len(words),image,offset,*words)
        entries.append((name,BASE+offset,'arm',len(words)*4))
    struct.pack_into('<2H',image,400,0xdf03,0x4770)
    entries.append(('delay',BASE+400,'thumb',4))
    struct.pack_into('<2I',image,448,0xe1a00000,0xe1a00000)
    return image,entries,blocks

def main(source,out):
    image,entries,blocks=fixture()
    prepare(source,out,(image,entries),Path(__file__))
    # Deterministic auxiliary outputs are bound separately, never overwrite an
    # existing generated manifest or use these authored identities for a game.
    path=out/'port-bank-manifest.json'
    if path.exists():
        saved=json.loads(path.read_text())
        for name,sha in saved['files'].items():
            if hashlib.sha256((out/name).read_bytes()).hexdigest()!=sha:raise ValueError('port outputs changed')
        return
    records=[]
    kinds={'data':'DATA','call':'CALL','return':'RETURN','tail':'TAIL','branch':'BRANCH',
           'load':'LOAD','store':'STORE','save_block':'SAVE_BLOCK','load_block':'LOAD_BLOCK',
           'store_block':'STORE_BLOCK','mrs':'MRS','msr':'MSR'}
    for _,offset,words in blocks:
        for i,w in enumerate(words):
            m=metadata(w)
            records.append('{%du,0x%08xu,%du,%du,%du,IVNA_%s,%du,%du,0},'%
                (offset+4*i,w,m['reads'],m['writes'],m['flags_required'],kinds[m['kind']],m['register_list'],offset))
    records+=['{400,0xdf03,0xe001,0,0,IVNA_SERVICE,0,400,1},',
              '{402,0x4770,0x6000,0,0,IVNA_RETURN,0,400,1},',
              '{448,0xe1a00000,0,0,0,IVNA_DATA,0,448,0},',
              '{452,0xe1a00000,0,0,0,IVNA_DATA,0,452,0},']
    files={}
    def save(name,text):
        (out/name).write_text(text)
        files[name]=hashlib.sha256((out/name).read_bytes()).hexdigest()
    bank_sha=hashlib.sha256(image).hexdigest()
    site_sha=hashlib.sha256(image[400:404]).hexdigest()
    save('port_metadata.inc','\n'.join(records)+'\n')
    save('port_identity.h','#define PORT_BANK_SHA256 "%s"\n#define PORT_SITE_SHA256 "%s"\n'%(bank_sha,site_sha))
    for c in (0,1):
        save('port%d_identity.c'%c,'#include "runtime_arm.h"\nunsigned port%d_static(void){return NDS_STATIC_CPU;}\nconst char* port%d_bank_sha256(void){return "%s";}\nconst char* port%d_site_sha256(void){return "%s";}\n'%(c,c,bank_sha,c,site_sha))
    path.write_text(json.dumps({'authored_only':True,'api':'IvalicePortDelayV1','files':files,
        'bank_sha256':bank_sha,'site_sha256':site_sha,'site_offset':400,'pc_convention':'site+2'},indent=2)+'\n')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',required=True,type=Path);p.add_argument('--out',required=True,type=Path)
    a=p.parse_args();main(a.source.resolve(),a.out.resolve())
