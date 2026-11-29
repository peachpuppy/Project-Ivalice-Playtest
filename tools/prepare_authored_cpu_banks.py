"""Generate two CPU-identified banks from authored instructions only. No ROM input."""
import argparse
import hashlib
import json
import re
from pathlib import Path
import struct
import subprocess
from probe_arm9_function import abi_globals
from probe_arm9_translation import UPSTREAM_COMMIT,digest,inside
from arm9_pair_probe import TRANSLATOR_SHA256

ARM=[0xe3b00000,0xe2b11000,0xe5821000,0xe12fff1e]
THUMB=[0x2000,0x4149,0x6011,0x4770]
BASE=0x02010000
EXTRA=[('shift',16,[0xe1a01211,0xe12fff1e]),
       # Six authored operations, stopped before the existing Thumb service.
       ('exmem_ownership',72,[0xe1d210b0,0xe3811b02,0xe1c210b0,0xe1d210b0,0xe3811080,0xe1c210b0]),
       ('conditional',32,[0xe3500000,0x03a01005,0x12811002,0xe12fff1e]),
       ('loop',48,[0xe2500001,0x1afffffd,0xe12fff1e]),
       ('nested',128,[0xe92d4010,0xe3a04001,0xeb000004,0xe8bd8010]),
       ('callee',160,[0xe2800003,0xe12fff1e]),
       ('sync_write',176,[0xe1c210b0,0xe12fff1e]),
       ('sync_read',184,[0xe1d230b0,0xe12fff1e]),
       ('status',200,[0xe10f4000,0xe3c440c0,0xe121f004,0xe12fff1e]),
       ('memory',224,[0xe5d23000,0xe5c23001,0xe0204391,0xe12fff1e]),
       ('exchange',112,[0xe1021090,0xe12fff1e]),('exchange_byte',120,[0xe1421090,0xe12fff1e]),
       ('exchange_false',144,[0x01021090,0xe12fff1e]),('exchange_same',152,[0xe1020090,0xe12fff1e])]

def prepare(source,out,fixture=None,fixture_tool=None):
    if inside(out,source):raise ValueError('authored outputs must not modify the upstream checkout')
    if subprocess.check_output(['git','--git-dir='+str(source/'.git'),'rev-parse','HEAD'],text=True).strip()!=UPSTREAM_COMMIT:raise ValueError('pinned upstream differs')
    translator=source/'recompiler/build-ivalice/nds_recompile.exe'
    if not translator.exists():translator=translator.with_suffix('')
    if translator.suffix=='.exe' and digest(translator)!=TRANSLATOR_SHA256:raise ValueError('translator differs')
    if (out/'authored-bank-manifest.json').exists():
        saved=json.loads((out/'authored-bank-manifest.json').read_text())
        if saved['tool_sha256']!=digest(Path(__file__)) or saved.get('fixture_tool_sha256')!=(digest(fixture_tool) if fixture_tool else None) or saved.get('metadata_tool_sha256')!=digest(Path(__file__).with_name('native_arm_admission.py')) or any(digest(out/k)!=v for k,v in saved['files'].items()):raise ValueError('authored output changed; use fresh build directory')
        return
    if out.exists():raise ValueError('fresh authored output required')
    out.mkdir(parents=True);image=bytearray(256);struct.pack_into('<4I',image,0,*ARM);struct.pack_into('<4H',image,64,*THUMB)
    struct.pack_into('<2H',image,96,0xdf03,0x4770)
    for _,offset,words in EXTRA:struct.pack_into('<{}I'.format(len(words)),image,offset,*words)
    struct.pack_into('<I',image,240,0xe1a00000) # Authored top-level stop, never executed.
    entries=[('arm',BASE,'arm',16),('thumb',BASE+64,'thumb',8),('delay',BASE+96,'thumb',4)]+[(n,BASE+o,'arm',4*len(w)) for n,o,w in EXTRA]
    if fixture is not None:image,entries=fixture
    (out/'authored.bin').write_bytes(image)
    for cpu in (0,1):
        config='[program]\nname="authored cpu identity"\nid="authored_cpu{}"\ncpu="arm{}"\nload_address={}\nsize={}\nentry_pc={}\nauthoritative_entry_points=true\n[identity]\nsha1="{}"\n'.format(cpu,9 if cpu==0 else 7,BASE,len(image),entries[0][1],hashlib.sha1(image).hexdigest())
        for name,pc,mode,size in entries:
            config+='[[entry_point]]\naddr={}\nmode="{}"\nname="authored_cpu{}_{}"\nsize={}\n'.format(pc,mode,cpu,name,size)
        path=out/('cpu{}.toml'.format(cpu));path.write_text(config)
        with (out/('translation-cpu{}.log'.format(cpu))).open('wb') as log:
            subprocess.run([str(translator),'--config',str(path),'--bin',str(out/'authored.bin'),'--out',str(out),'--bank','authored_cpu'+str(cpu),'--validate-live-bytes','--inline-leaf-max-insns','0'],stdout=log,stderr=subprocess.STDOUT,timeout=30,check=True)
        body=(out/('authored_cpu{}.c'.format(cpu))).read_text()
        dispatch=(out/('authored_cpu{}_dispatch.c'.format(cpu))).read_text()
        expected={pc:bytes(image[pc-BASE:pc-BASE+size]) for _,pc,_,size in entries}
        arrays={name:bytes(int(v,16) for v in re.findall(r'0x([0-9a-fA-F]{2})u',data)) for name,data in re.findall(r'static const uint8_t (\w+)_bytes\[\] = \{(.*?)\};',dispatch,re.S)}
        regions=re.findall(r'static const NdsStaticValidation (\w+) = \{0x([0-9a-fA-F]+)u, (\d+)u,',dispatch)
        if len(regions)!=len(entries) or {int(pc,16) for _,pc,_ in regions}!=set(expected) or any(int(size)!=len(expected.get(int(pc,16),b'')) or arrays.get(name)!=expected.get(int(pc,16)) for name,pc,size in regions):raise ValueError('authored generated-byte provenance differs')
        records=re.findall(r'/\* ([0-9a-fA-F]{8})\s+([0-9a-fA-F]{8}) [AT] ',body)
        expected_pc={pc+i for _,pc,mode,size in entries for i in range(0,size,2 if mode=='thumb' else 4)}
        if len(records)!=len(expected_pc) or {int(pc,16) for pc,_ in records}!=expected_pc or any(int(pc,16)!=int(source_pc,16) for pc,source_pc in records):raise ValueError('authored executable ownership differs')
        plain=re.sub(r'/\*.*?\*/','',body,flags=re.S)
        if 'runtime_unimplemented_op(' in plain or plain.count('runtime_swi(')!=1:raise ValueError('unexpected authored operation/service')
        (out/('cpu{}_identity.c'.format(cpu))).write_text('#include "runtime_arm.h"\nconst unsigned authored_cpu%d_metadata=%du;\nunsigned authored_cpu%d_static(void){return NDS_STATIC_CPU;}\n'%(cpu,cpu,cpu))
    (out/'abi_globals.inc').write_text(abi_globals((source/'recompiler/armv4t/runtime_arm.h').read_text()))
    from native_arm_admission import metadata
    kinds={'data':'DATA','call':'CALL','return':'RETURN','tail':'TAIL','branch':'BRANCH','load':'LOAD','store':'STORE',
           'save_block':'SAVE_BLOCK','load_block':'LOAD_BLOCK','store_block':'STORE_BLOCK','mrs':'MRS','msr':'MSR','exchange':'EXCHANGE'}
    records=[]
    for name,offset,words in [('arm',0,ARM)]+EXTRA:
        for i,word in enumerate(words):
            m=metadata(word)
            records.append('{%du,0x%08xu,%du,%du,%du,IVNA_%s,%du,%du},'%(offset+4*i,word,
                m['reads'],m['writes'],m['flags_required'],kinds[m['kind']],m['register_list'],offset))
    records.append('{240u,0xe1a00000u,0,0,0,IVNA_DATA,0,240u},')
    (out/'authored_arm_metadata.inc').write_text('\n'.join(records)+'\n')
    files={p.name:digest(p) for p in out.iterdir() if p.is_file()}
    (out/'authored-bank-manifest.json').write_text(json.dumps({'authored_only':True,'tool_sha256':digest(Path(__file__)),
        'fixture_tool_sha256':digest(fixture_tool) if fixture_tool else None,
        'metadata_tool_sha256':digest(Path(__file__).with_name('native_arm_admission.py')),'files':files,'cpu_compile_contract':{'authored_cpu0':0,'authored_cpu1':1}},indent=2)+'\n')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',type=Path,required=True);p.add_argument('--out',type=Path,required=True)
    a=p.parse_args();prepare(a.source.resolve(),a.out.resolve())
