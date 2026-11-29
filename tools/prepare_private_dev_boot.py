"""Prepare (never execute) a small private native startup package from owner ROM."""
import argparse
import os
from private_dev_copies import enable_copy_diagnostic
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
from probe_arm9_function import abi_globals
import ivalice_paths

ROM=ivalice_paths.ROM
ROM_SHA='3b5d469aae5d351de31a89cf2bf592c98cb5b68cb4efc30b34426a119fee2372'
ROOT=ivalice_paths.DEVBOOT
def identity(s):return s.st_dev,s.st_ino,s.st_size,s.st_mtime_ns


def prepare(source,out):
    if out.exists():raise ValueError('fresh private preparation directory required')
    if out.resolve().parent!=ROOT.resolve():raise ValueError('private output area differs')
    if subprocess.check_output(['git','-C',str(source),'rev-parse','HEAD'],text=True).strip()!='54967a4e26bcd6ad46445d51bab3214decc3fd59':raise ValueError('translator checkout differs')
    translator=source/'recompiler/build-ivalice/nds_recompile.exe'
    if hashlib.sha256(translator.read_bytes()).hexdigest()!='b64d41cf1ef73fafe322d9df63dbdb9df7de27415986d1f2b6a77ec29b9c2055':raise ValueError('translator binary differs')
    with ROM.open('rb') as f:
        initial=identity(os.fstat(f.fileno()));header=f.read(0x200);f.seek(0);digest=hashlib.sha256();total=0
        while True:
            chunk=f.read(65536)
            if not chunk:break
            total+=len(chunk)
            if total>134217728:raise ValueError('ROM oversized')
            digest.update(chunk)
        if total!=134217728 or digest.hexdigest()!=ROM_SHA:raise ValueError('ROM identity differs')
        if identity(ROM.stat())!=initial or identity(os.fstat(f.fileno()))!=initial:raise ValueError('ROM changed')
        images=[]
        for cpu,offset in enumerate((0x20,0x30)):
            romoff,entry,load,size=struct.unpack_from('<4I',header,offset)
            if not(0<size<=4*1024*1024 and romoff+size<=total and load<= (entry&~1) <load+size):raise ValueError('invalid CPU image range')
            if not((0x02000000<=load and load+size<=0x02400000) or (cpu==1 and 0x03800000<=load and load+size<=0x03810000)):raise ValueError('CPU image outside initial mapped RAM')
            f.seek(romoff);raw=f.read(size)
            if len(raw)!=size:raise ValueError('short CPU image')
            images.append((entry,load,raw))
        if identity(ROM.stat())!=initial or identity(os.fstat(f.fileno()))!=initial:raise ValueError('ROM changed')
    out.mkdir(parents=True)
    for cpu,(entry,load,raw) in enumerate(images):
        (out/('image%d.bin'%cpu)).write_bytes(raw)
        with (out/('image%d.inc'%cpu)).open('x',encoding='ascii') as h:
            h.write('static const unsigned char image%d[]={\n'%cpu)
            for start in range(0,len(raw),32):h.write(','.join(str(b) for b in raw[start:start+32])+',\n')
            h.write('};\n')
        thumb=entry&1;pc=entry&~1;width=2 if thumb else 4
        count=min(16,(load+len(raw)-pc)//width)
        cfg='[program]\nname="private development startup"\nid="authored_cpu%d"\ncpu="arm%d"\nload_address=%d\nsize=%d\nentry_pc=%d\nauthoritative_entry_points=true\n[identity]\nsha1="%s"\n'%(cpu,9 if cpu==0 else 7,load,len(raw),pc,hashlib.sha1(raw).hexdigest())
        for n in range(count):cfg+='[[entry_point]]\naddr=%d\nmode="%s"\nname="startup_%d"\nsize=%d\n'%(pc+n*width,'thumb' if thumb else 'arm',n,width)
        config=out/('cpu%d.toml'%cpu);config.write_text(cfg)
        with (out/('translate%d.log'%cpu)).open('xb') as log:
            subprocess.run([str(translator),'--config',str(config),'--bin',str(out/('image%d.bin'%cpu)),'--out',str(out),'--bank','authored_cpu%d'%cpu,'--validate-live-bytes','--inline-leaf-max-insns','0'],stdout=log,stderr=subprocess.STDOUT,check=True,timeout=30,env=dict(os.environ,NDSRECOMP_NO_RELOC_SCAN='1'))
        (out/('cpu%d_identity.c'%cpu)).write_text('#include "runtime_arm.h"\nunsigned authored_cpu%d_static(void){return NDS_STATIC_CPU;}\n'%cpu)
    (out/'abi_globals.inc').write_text(abi_globals((source/'recompiler/armv4t/runtime_arm.h').read_text()))
    text='''#include "dev_boot.h"
#include <stdio.h>
#include "image0.inc"
#include "image1.inc"
extern const NdsDispatchEntry g_dispatch_authored_cpu0[],g_dispatch_authored_cpu1[];
extern const unsigned g_dispatch_authored_cpu0_len,g_dispatch_authored_cpu1_len;
extern unsigned authored_cpu0_static(void),authored_cpu1_static(void);
static const DevRamRegion regions[]={{0x02000000,0x400000,3,7},{0x03000000,0x8000,3,3},{0x03800000,0x10000,2,7}};
static DevBootProfile p;
int main(void){
 p.name="private-BIOS-free-startup";p.ram=regions;p.ram_count=3;p.instruction_limit=10000;p.main_ram_mirrors=1;p.ds_wram=1;p.initial_wramcnt=3;
 p.banks[0]=(DevNativeBank){g_dispatch_authored_cpu0,g_dispatch_authored_cpu0_len,authored_cpu0_static};
 p.banks[1]=(DevNativeBank){g_dispatch_authored_cpu1,g_dispatch_authored_cpu1_len,authored_cpu1_static};
 p.ipc.known=IVALICE_IPC_KNOWN_ALL;p.ipc.event_limit=1000000;
 p.exmem=(IvaliceExmemParameters){IVALICE_EXMEM_DS_IDLE_V1,{0x4000,0x4000},1};
 static const DevImageSegment images[]={SEGMENTS};p.images=images;p.image_count=2;
 for(unsigned c=0;c<2;++c){p.cpu[c].cpsr=0xdf;p.cpu[c].R[13]=c?0x0380ff00:0x023ff000;p.stops[c]=(DevStop){0xfffffffcu,0};}
 ENTRIES
 DevBootReport report;dev_boot_run(&p,&report);dev_boot_shutdown();
 printf("DEV_STARTUP_RETURN instructions=%llu\\n",report.instructions);return 0;
}
'''
    segments=','.join('{0x%x,%d,image%d,sizeof(image%d)}'%(load,2 if load>=0x03800000 else 3,cpu,cpu) for cpu,(_,load,_) in enumerate(images))
    entries='\n'.join('p.cpu[%d].R[15]=0x%x;p.cpu[%d].cpsr|=%d;'%(cpu,entry&~1,cpu,32 if entry&1 else 0) for cpu,(entry,_,_) in enumerate(images))
    (out/'private_main.c').write_text(enable_copy_diagnostic(text.replace('SEGMENTS',segments).replace('ENTRIES',entries)))
    (out/'profile.cmake').write_text('set(dev_dir "${CMAKE_CURRENT_LIST_DIR}")\nset(dev_cli "${CMAKE_CURRENT_LIST_DIR}/private_main.c")\n')
    (out/'preparation.json').write_text(json.dumps({'status':'PREPARED_NOT_RUN','ROM_sha256':ROM_SHA,'images':[{'cpu':cpu,'entry':entry,'load':load,'bytes':len(raw),'native_entry_window_instructions':16} for cpu,(entry,load,raw) in enumerate(images)],'assumptions':['SYS mode, IRQ/FIQ masked','explicit main/shared/private RAM','zero initial RAM except ROM CPU images','assumed stacks; no BIOS/firmware','declared CP15 profile and zero TCM; coherent caches; MPU permissions not enforced','main RAM mirrors and WRAMCNT3 ownership','no original execution during preparation']},indent=2))
    print('Private startup package prepared: two CPU images, up to16 initial native instructions per CPU; NOT RUN.')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',type=Path,required=True);p.add_argument('--out',type=Path,required=True);a=p.parse_args();prepare(a.source.resolve(),a.out.resolve())
