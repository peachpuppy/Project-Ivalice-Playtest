"""Generate authored native banks, including the translator's declared code_copy API."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
from probe_arm9_function import abi_globals
from probe_arm9_translation import UPSTREAM_COMMIT,digest,inside
from arm9_pair_probe import TRANSLATOR_SHA256
BASE=0x02010000

def prepare(source,out,fixture,fixture_tool):
    if inside(out,source):raise ValueError('authored output cannot modify translator checkout')
    if subprocess.check_output(['git','--git-dir='+str(source/'.git'),'rev-parse','HEAD'],text=True).strip()!=UPSTREAM_COMMIT:raise ValueError('translator checkout differs')
    manifest=out/'authored-dev-manifest.json'
    if manifest.exists():
        saved=json.loads(manifest.read_text())
        if saved['generator']!=digest(Path(__file__)) or saved['fixture']!=digest(fixture_tool) or any(digest(out/name)!=sha for name,sha in saved['files'].items()):raise ValueError('use fresh authored output directory')
        return
    if out.exists():raise ValueError('fresh authored output required')
    translator=source/'recompiler/build-ivalice/nds_recompile.exe'
    if not translator.exists():translator=translator.with_suffix('')
    if translator.suffix=='.exe' and digest(translator)!=TRANSLATOR_SHA256:raise ValueError('translator differs')
    out.mkdir(parents=True);image,entries=fixture;(out/'authored.bin').write_bytes(image)
    env=os.environ.copy();env['NDSRECOMP_NO_RELOC_SCAN']='1'
    for cpu in (0,1):
        own=list(entries)
        cfg='[program]\nname="authored development"\nid="authored_cpu%d"\ncpu="arm%d"\nload_address=%d\nsize=%d\nentry_pc=%d\nauthoritative_entry_points=true\n[identity]\nsha1="%s"\n'%(cpu,9 if cpu==0 else 7,BASE,len(image),BASE,hashlib.sha1(image).hexdigest())
        expected={}
        for name,pc,mode,size in own:
            cfg+='[[entry_point]]\naddr=%d\nmode="%s"\nname="%s"\nsize=%d\n'%(pc,mode,name,size)
            offset=pc-BASE if BASE<=pc<BASE+len(image) else 768+pc-0x037f8000
            expected[pc]=bytes(image[offset:offset+size])
        config=out/('cpu%d.toml'%cpu);config.write_text(cfg)
        with (out/('translation-cpu%d.log'%cpu)).open('xb') as log:subprocess.run([str(translator),'--config',str(config),'--bin',str(out/'authored.bin'),'--out',str(out),'--bank','authored_cpu%d'%cpu,'--validate-live-bytes','--inline-leaf-max-insns','0'],stdout=log,stderr=subprocess.STDOUT,env=env,timeout=30,check=True)
        dispatch=(out/('authored_cpu%d_dispatch.c'%cpu)).read_text()
        arrays={name:bytes(int(v,16) for v in re.findall(r'0x([0-9a-fA-F]{2})u',data)) for name,data in re.findall(r'static const uint8_t (\w+)_bytes\[\] = \{(.*?)\};',dispatch,re.S)}
        regions=re.findall(r'static const NdsStaticValidation (\w+) = \{0x([0-9a-fA-F]+)u, (\d+)u,',dispatch)
        if len(regions)!=len(own) or any(int(size)!=len(expected.get(int(pc,16),b'')) or arrays.get(name)!=expected.get(int(pc,16)) for name,pc,size in regions):raise ValueError('authored live-byte validation mismatch')
        (out/('cpu%d_identity.c'%cpu)).write_text('#include "runtime_arm.h"\nunsigned authored_cpu%d_static(void){return NDS_STATIC_CPU;}\n'%cpu)
    raw=bytes(image[768:848]);(out/'arm7_wram.bin').write_bytes(raw)
    cfg='[program]\nname="authored copied ARM7"\nid="arm7_wram"\ncpu="arm7"\nload_address=%d\nsize=80\nentry_pc=%d\nauthoritative_entry_points=true\n[identity]\nsha1="%s"\n'%(0x037f8000,0x037f8000,hashlib.sha1(raw).hexdigest())
    for i in (0,4):cfg+='[[entry_point]]\naddr=%d\nmode="arm"\nname="copied_%d"\nsize=4\n'%(0x037f8000+i,i)
    for offset,size in [(64,2),(66,2),(68,2),(70,2),(72,2),(76,2),(78,2)]:cfg+='[[entry_point]]\naddr=%d\nmode="thumb"\nname="copied_thumb_%d"\nsize=%d\n'%(0x037f8000+offset,offset,size)
    config=out/'arm7_wram.toml';config.write_text(cfg)
    with (out/'arm7-wram-translation.log').open('xb') as log:subprocess.run([str(translator),'--config',str(config),'--bin',str(out/'arm7_wram.bin'),'--out',str(out),'--bank','arm7_wram','--validate-live-bytes','--inline-leaf-max-insns','0'],stdout=log,stderr=subprocess.STDOUT,env=env,timeout=30,check=True)
    (out/'arm7_wram_identity.c').write_text('#include "runtime_arm.h"\nunsigned arm7_wram_static(void){return NDS_STATIC_CPU;}\n')
    (out/'abi_globals.inc').write_text(abi_globals((source/'recompiler/armv4t/runtime_arm.h').read_text()))
    (out/'dev_image.inc').write_text('static const unsigned char authored_image[]={'+','.join(str(b) for b in image)+'};\n')
    manifest.write_text(json.dumps({'generator':digest(Path(__file__)),'fixture':digest(fixture_tool),'files':{p.name:digest(p) for p in out.iterdir() if p.is_file()}},indent=2))
