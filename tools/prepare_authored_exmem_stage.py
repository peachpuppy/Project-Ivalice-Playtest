"""Generate only authored connected-stage banks; no private inputs or execution."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from reference_source_guard import capture

REPO=Path(__file__).resolve().parents[1]
ROOTS=('tools/prepare_authored_exmem_stage.py','tools/prepare_authored_cpu_banks.py',
       'tools/native_arm_admission.py','tools/reference_source_guard.py')
SNAPSHOT=capture(REPO,ROOTS)  # Bind transitive source before importing generators.
from prepare_authored_cpu_banks import BASE,prepare
from native_arm_admission import metadata

PREFIX=[0xe1d210b0,0xe3811b02,0xe3a0602a,0xe3a07009,
        0xe1c210b0,0xe1d210b0,0xe3811080,0xe1c210b0]

def branch(pc,target):
    return 0xeb000000|((target-pc-8)//4&0xffffff)

def fixture():
    image=bytearray(1024)
    blocks=[('producer_entry',0,[branch(0,256)]),('consumer_entry',16,[branch(16,64)]),
            ('consumer',64,[0xe59a5000,0xe50d5004]+[0xe1a0c00c]*17+[0xe12fff17]),
            ('producer',256,[0xe5884000,0xe50d4004]+[0xe1a0c00c]*118+PREFIX)]
    entries=[]
    for name,offset,words in blocks:
        struct.pack_into('<%dI'%len(words),image,offset,*words)
        entries.append((name,BASE+offset,'arm',4*len(words)))
    struct.pack_into('<2H',image,160,0xdf03,0x4770)
    entries.append(('delay',BASE+160,'thumb',4))
    for offset in (4,20):struct.pack_into('<I',image,offset,0xe1a00000)
    struct.pack_into('<I',image,768,0xeb000000)  # Global stop; not generated.
    return image,entries,blocks

def main(source,out):
    if capture(REPO,ROOTS)!=SNAPSHOT:raise ValueError('authored stage sources changed')
    image,entries,blocks=fixture()
    prepare(source,out,(image,entries),Path(__file__))
    path=out/'exmem-stage-manifest.json'
    if path.exists():
        saved=json.loads(path.read_text())
        if saved['sources']!=SNAPSHOT or any(hashlib.sha256((out/n).read_bytes()).hexdigest()!=h for n,h in saved['files'].items()):
            raise ValueError('authored stage outputs/sources changed; fresh directory required')
    else:
        kinds={'data':'DATA','call':'CALL','return':'RETURN','tail':'TAIL','branch':'BRANCH',
               'load':'LOAD','store':'STORE'}
        records=[]
        for _,offset,words in blocks:
            for i,w in enumerate(words):
                m=metadata(w)
                records.append('{%du,0x%08xu,%du,%du,%du,IVNA_%s,%du,%du,0},'%
                    (offset+4*i,w,m['reads'],m['writes'],m['flags_required'],kinds[m['kind']],m['register_list'],offset))
        records+=['{160,0xdf03,0xe001,0,0,IVNA_SERVICE,0,160,1},',
                  '{162,0x4770,0x6000,0,0,IVNA_RETURN,0,160,1},']
        for o in (4,20,768):records.append('{%d,0x%08x,0,0,0,IVNA_DATA,0,%d,0},'%(o,0xeb000000 if o==768 else 0xe1a00000,o))
        files={}
        def save(n,text):
            (out/n).write_text(text)
            files[n]=hashlib.sha256((out/n).read_bytes()).hexdigest()
        bank=hashlib.sha256(image).hexdigest();site=hashlib.sha256(image[160:164]).hexdigest()
        save('exmem_stage_metadata.inc','\n'.join(records)+'\n')
        save('exmem_stage_identity.h','#define STAGE_BANK_SHA256 "%s"\n#define STAGE_SITE_SHA256 "%s"\n'%(bank,site))
        for c in (0,1):
            save('stage%d_identity.c'%c,'#include "runtime_arm.h"\nunsigned stage%d_static(void){return NDS_STATIC_CPU;}\nconst char* stage%d_bank_sha256(void){return "%s";}\nconst char* stage%d_site_sha256(void){return "%s";}\n'%(c,c,bank,c,site))
        path.write_text(json.dumps({'authored_only':True,'sources':SNAPSHOT,'files':files,
                                   'bank_sha256':bank,'site_sha256':site,'io_offsets':[0,4,5,7]},indent=2)+'\n')
    if capture(REPO,ROOTS)!=SNAPSHOT:raise ValueError('authored stage sources changed during generation')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--source',type=Path);p.add_argument('--out',type=Path)
    p.add_argument('--source-closure',action='store_true',help='print current public generator source identity; no translation')
    a=p.parse_args()
    if a.source_closure:
        if a.source or a.out:p.error('source-closure takes no paths')
        if capture(REPO,ROOTS)!=SNAPSHOT:raise ValueError('authored stage sources changed')
        print(json.dumps({'sha256':hashlib.sha256(json.dumps(SNAPSHOT,sort_keys=True).encode()).hexdigest(),
                          'files':list(SNAPSHOT['sources'])}))
    else:
        if not a.source or not a.out:p.error('source and out required for authored translation')
        main(a.source.resolve(),a.out.resolve())
