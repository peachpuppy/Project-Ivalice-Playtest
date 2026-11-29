"""Prepare a bounded native bank from a loader image or explicit ROM overlay.

Source banks are compiler inputs only; original guest loading remains required.
"""
import argparse
from retain_private_dev_boot import DEFAULT_ROOT, activity
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
from private_dev_copies import enable_copy_diagnostic,copied_target_allowed,copied_config_sources

def seed_end(row, overlay, bound):
    pc=row['pc']
    end=min(row['runtime_start']+row['size'],(pc if overlay else row['runtime_start'])+4096)
    if bound is None:return end
    width=2 if row['thumb'] else 4
    if overlay or type(bound) is not int or bound<=0 or pc%width or bound%width or pc+bound>end:
        raise ValueError('copied seed bound must be aligned, positive and within the matched loader window')
    return pc+bound

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--run',type=Path,required=True)
    for name in ('package','out','source'):p.add_argument('--'+name,type=Path)
    p.add_argument('--plan-only',action='store_true',
                   help='print the reachable ARM9 loader-copy entries from --run using --copied-arm-cfg')
    p.add_argument('--rom-overlay',type=Path,help='explicit private direct-overlay evidence; never seed these bytes into guest RAM')
    p.add_argument('--overlay-coverage', choices=('current','both'), help='prepare a whole observed overlay, one immutable bank per ISA mode')
    seeds=p.add_mutually_exclusive_group()
    seeds.add_argument('--copied-seed-bytes',type=int,help='register only this reviewed prefix from the stopped PC in a matched loader copy')
    seeds.add_argument('--copied-arm-cfg',type=Path,metavar='DECODER',help='use the project ARM decoder to follow a matched ARM9 loader-copy frontier')
    a=p.parse_args()
    if a.plan_only:
        if not a.copied_arm_cfg or a.out or a.source or a.rom_overlay or a.overlay_coverage:
            p.error('--plan-only requires --copied-arm-cfg and accepts no output, translator or overlay options')
        if a.package is None:a.package=a.run.parent
        try:
            report=prepare(a)
        except (OSError,ValueError,subprocess.SubprocessError) as error:
            p.exit(1,f'{p.prog}: {error}\n')
        print(json.dumps(report,indent=2))
        return
    if not all((a.package,a.out,a.source)):
        p.error('--package, --out and --source are required to generate a bank')
    with activity(DEFAULT_ROOT, 'prepare'):
        return prepare(a)


def prepare(a):
    root=DEFAULT_ROOT.resolve()
    preview=getattr(a,'plan_only',False)
    if preview and (not a.copied_arm_cfg or a.rom_overlay or getattr(a,'copied_seed_bytes',None) is not None):
        raise ValueError('a preview requires a copied ARM CFG and a loader-copy observation')
    wide=getattr(a,'overlay_coverage',None)
    if wide and not a.rom_overlay:raise ValueError('--overlay-coverage requires verified overlay evidence')
    if a.package.resolve().parent!=root or a.run.resolve().parent!=a.package.resolve():raise ValueError('bounded private package and run paths required')
    if not preview and (a.out.exists() or a.out.resolve().parent!=root):raise ValueError('fresh bounded private package paths required')
    process=json.loads((a.run/'process.json').read_text())
    if process['status']!='RETURNED' or process['exit']!=86:raise ValueError('completed native stop required')
    meta=json.loads((a.package/'preparation.json').read_text())
    if a.rom_overlay:
        from private_overlay_source import load_overlay
        row,raw=load_overlay(a.package,a.run,a.rom_overlay)
    else:
        copy_evidence=a.run/'native-copy.json'
        evidence_bytes=copy_evidence.read_bytes()
        row=json.loads(evidence_bytes)
        stop=re.search(r'reason=(?:missing native code|changed or unmapped compiled code|changed or unmapped native dependency) cpu=(\d+) pc=([0-9a-f]+) mode=(ARM|Thumb)',(a.run/'stderr.log').read_text())
        if not stop or (int(stop[1]),int(stop[2],16),int(stop[3]=='Thumb'))!=(row['cpu'],row['pc'],row['thumb']):raise ValueError('copy diagnostic differs from native frontier')
    cpu=row['cpu'];end=row['runtime_start']+row['size']
    if not copied_target_allowed(cpu,row['runtime_start'],row['pc'],row['size'],bool(a.rom_overlay)):raise ValueError('bounded ARM9 ITCM/main or ARM7 main/WRAM mapping required')
    bound=getattr(a,'copied_seed_bytes',None)
    decoder=getattr(a,'copied_arm_cfg',None)
    if decoder is not None and (bound is not None or a.rom_overlay or cpu or row['thumb']):
        raise ValueError('copied CFG requires an ARM9 ARM loader copy and no separate seed bound')
    linear_end=seed_end(row,bool(a.rom_overlay),bound)
    if not a.rom_overlay:
        image=meta['images'][cpu];initial_bytes=raw=(a.package/('image%d.bin'%cpu)).read_bytes();offset=row['source_start']-image['load']
        if len(raw)!=image['bytes'] or offset<0 or offset+row['size']>len(raw):raise ValueError('source outside same known CPU loader image')
        raw=raw[offset:offset+row['size']]
    if not preview:
        if subprocess.check_output(['git','-C',str(a.source),'rev-parse','HEAD'],text=True).strip()!='54967a4e26bcd6ad46445d51bab3214decc3fd59':raise ValueError('pinned translator checkout differs')
        if hashlib.sha256((a.source/'recompiler/build-ivalice/nds_recompile.exe').read_bytes()).hexdigest()!='b64d41cf1ef73fafe322d9df63dbdb9df7de27415986d1f2b6a77ec29b9c2055':raise ValueError('pinned translator binary differs')
    extra=list(meta.get('extra_banks',[]))
    from private_preparation_limits import require_bank_capacity
    added_banks=2 if wide=='both' else 1
    require_bank_capacity(extra, added_banks)
    bank='copy_cpu%d_%d'%(cpu,len(extra))
    output_ids={'copy_cpu%d_%d'%(cpu,len(extra)+i) for i in range(added_banks)}
    parent_files=['image0.bin','image1.bin','image0.inc','image1.inc','cpu0_identity.c','cpu1_identity.c','abi_globals.inc','authored_cpu0.c','authored_cpu0_dispatch.c','authored_cpu0.h','authored_cpu1.c','authored_cpu1_dispatch.c','authored_cpu1.h','cpu0.toml','cpu1.toml']
    for previous in extra:
        name=previous['id']
        if not re.fullmatch(r'(?:wram|copy)_cpu[01]_\d+',name):raise ValueError('invalid extra bank identifier')
        if name in output_ids:raise ValueError('new copied bank identifier collides with a retained bank')
        parent_files.extend(name+suffix for suffix in ('.bin','.toml','.c','_dispatch.c','.h','_identity.c'))
    if meta.get('logo_reference'):
        parent_files.extend(('logo_reference.bin','logo_reference.inc'))
    if meta.get('boot_header'):
        parent_files.extend(('boot_header.bin','boot_header.inc'))
    if meta.get('card_source'):
        parent_files.extend(('card_boot.bin','card_boot.inc'))
    if decoder is not None:
        from copied_arm_cfg import plan
        configs=copied_config_sources(a.package,extra,cpu,row['source_start'],row['runtime_start'],image['load'],initial_bytes)
        cfg_keys,decoder_hash=plan(a.package,meta,row,raw,initial_bytes,configs,decoder)
        if preview:
            if copy_evidence.read_bytes()!=evidence_bytes or (a.package/'image0.bin').read_bytes()!=initial_bytes:
                raise ValueError('copied instruction evidence changed during planning')
            return dict(status='PLAN_ONLY',cpu=cpu,mode='arm',pc=row['pc'],runtime_start=row['runtime_start'],
                        source_start=row['source_start'],witness_bytes=len(raw),entry_count=len(cfg_keys),
                        entries=sorted(address for address,_ in cfg_keys),decoder_sha256=decoder_hash,
                        source_sha256=hashlib.sha256(initial_bytes).hexdigest(),copy_sha256=hashlib.sha256(raw).hexdigest(),
                        evidence_sha256=hashlib.sha256(evidence_bytes).hexdigest())
    from prepare_private_resident_links import copy_parent_files
    a.out.mkdir()
    parent_hashes,storage=copy_parent_files(a.package,a.out,parent_files,meta)
    if not a.rom_overlay:
        source_digest=hashlib.sha256(initial_bytes).hexdigest()
        if parent_hashes[f'image{cpu}.bin']!=source_digest:
            raise ValueError('loader image changed before parent copy')
    if wide:
        from private_overlay_coverage import compile_overlay
        added=compile_overlay(a,row,raw,extra)
        extra.extend(added)
        entry_count=sum(b['entry_count'] for b in added)
    else:
        known=set()
        if a.rom_overlay:
            # Equal virtual addresses in another overlay are separate code versions.
            # Suppress only entries already prepared from this exact source mapping.
            previous_configs=[a.package/(b['id']+'.toml') for b in extra if b['cpu']==cpu and
                              b.get('source_kind')=='owned_rom_overlay' and b.get('overlay_sha256')==row['overlay_sha256'] and
                              b.get('source_rom_offset')==row['source_rom_offset'] and b['runtime_start']==row['runtime_start']]
        elif decoder is None:
            previous_configs=copied_config_sources(a.package,extra,cpu,row['source_start'],row['runtime_start'],image['load'],initial_bytes)
        else:
            previous_configs=[]
        for config in previous_configs:
            known|={(int(address),mode) for address,mode in re.findall(r'addr=(\d+)\nmode="(arm|thumb)"',config.read_text())}
        mode='thumb' if row['thumb'] else 'arm';entries={};pc=row['pc'];end=linear_end
        if decoder is not None:entries={key:4 for key in cfg_keys}
        while decoder is None and len(entries)<2048 and pc<end:
            width=2 if row['thumb'] else 4
            if row['thumb'] and pc+4<=end:
                first=int.from_bytes(raw[pc-row['runtime_start']:pc-row['runtime_start']+2],'little')
                second=int.from_bytes(raw[pc-row['runtime_start']+2:pc-row['runtime_start']+4],'little')
                # The pinned emitter retires BL high/low separately. Keep both entries.
                if first&0xf800==0xf000 and second&0xf800 in (0xf800,0xe800) and len(entries)==2047:break
            if pc+width>end:break
            if (pc,mode) not in known:entries[(pc,mode)]=width
            pc+=width
        if not entries or (row['pc'],mode) not in entries:raise ValueError('frontier already linked or incomplete instruction')
        (a.out/(bank+'.bin')).write_bytes(raw)
        header='[program]\nname="known copied CPU slice"\nid="%s"\ncpu="%s"\nload_address=%d\nsize=%d\nentry_pc=%d\nauthoritative_entry_points=true\n[identity]\nsha1="%s"\n'%(bank,'arm7' if cpu else 'arm9',row['runtime_start'],len(raw),row['pc'],hashlib.sha1(raw).hexdigest())
        seed_entries=set(entries);expanded=False;filtered=set();direct_added=0
        for attempt in range(4):
            cfg=header
            for (pc,m),size in sorted(entries.items()):cfg+='[[entry_point]]\naddr=%d\nmode="%s"\nname="mapped_%x_%s"\nsize=%d\n'%(pc,m,pc,m,size)
            config=a.out/(bank+'.toml');config.write_text(cfg)
            with (a.out/('translate-wram-%d.log'%attempt)).open('xb') as log:subprocess.run([str(a.source/'recompiler/build-ivalice/nds_recompile.exe'),'--config',str(config),'--bin',str(a.out/(bank+'.bin')),'--out',str(a.out),'--bank',bank,'--validate-live-bytes','--inline-leaf-max-insns','0'],stdout=log,stderr=subprocess.STDOUT,env=dict(os.environ,NDSRECOMP_NO_RELOC_SCAN='1'),check=True,timeout=30)
            dispatch=a.out/(bank+'_dispatch.c');empty={int(v,16) for v in re.findall(r'NdsStaticValidation\s+\w+\s*=\s*\{0x([0-9a-fA-F]+)u,\s*0u,',dispatch.read_text())}
            if bound is not None or decoder is not None:
                from extend_private_dev_boot import restrict_dispatch
                from private_overlay_coverage import prune_unused_empty_validations
                if any(pc in empty for pc,_ in entries):raise ValueError('empty validation inside reviewed copied seed range')
                # The emitter can add helpers beyond its requested seed list.
                text,_=restrict_dispatch(dispatch.read_text(),bank,entries)
                text,_=prune_unused_empty_validations(text)
                dispatch.write_text(text)
                break
            if empty:
                if row['pc'] in empty:raise ValueError('empty actual copied-code translation')
                shutil.copyfile(dispatch,a.out/(bank+'.before-empty-filter-%d.c.txt'%attempt))
                rejected={k for k in entries if k[0] in empty}
                if not rejected:raise ValueError('unresolved empty copied translation')
                filtered|=rejected;entries={k:v for k,v in entries.items() if k not in rejected}
                continue
            if not expanded:
                expanded=True;before_direct=len(entries);full_end=row['runtime_start']+len(raw)
                emitted=(a.out/(bank+'.c')).read_text()
                targets=re.findall(r'NdsLinkSlot\s+_lnk_[0-9A-Fa-f]+_[bc]\s*=\s*\{0,\s*0u,\s*0x([0-9A-Fa-f]+)u,\s*0\}',emitted)
                for encoded in targets:
                    target=int(encoded,16);target_mode='thumb' if target&1 else 'arm';address=target&~1;width=2 if target_mode=='thumb' else 4
                    if target_mode!=mode or address%width or not row['runtime_start']<=address<full_end:continue
                    for i in range(min(16,(full_end-address)//width)):
                        key=(address+i*width,target_mode)
                        if key in entries or key in known or key in filtered:continue
                        if len(entries)>=2048 or direct_added>=1024:break
                        entries[key]=width;direct_added+=1
                    if len(entries)>=2048 or direct_added>=1024:break
                if len(entries)>before_direct:continue
            break
        else:raise ValueError('copied translation preparation bound reached')
        (a.out/(bank+'_identity.c')).write_text('#include "runtime_arm.h"\nunsigned %s_static(void){return NDS_STATIC_CPU;}\n'%bank)
        new_bank=dict(id=bank,cpu=cpu,runtime_start=row['runtime_start'],source_start=row['source_start'],size=len(raw),entry_count=len(entries),direct_target_entries=len(set(entries)-seed_entries),linear_seed_bytes=end-row['pc'])
        if bound is not None:new_bank['copied_seed_bytes']=bound
        if decoder is not None:
            new_bank.update(linear_seed_bytes=0,seed_kind='observed_arm_copy_cfg',root_pc=row['pc'],decoder_sha256=decoder_hash)
        if a.rom_overlay:
            for key in ('source_kind','source_rom_offset','overlay_sha256','overlay_id','file_id','evidence'):new_bank[key]=row[key]
        else:
            new_bank.update(source_kind='loader_image_copy',source_image=cpu,source_sha256=source_digest,
                copy_sha256=hashlib.sha256(raw).hexdigest(),evidence=str(copy_evidence.resolve()),
                evidence_sha256=hashlib.sha256(evidence_bytes).hexdigest())
        extra.append(new_bank)
        entry_count=len(entries)
    include='#include <stdlib.h>\n#include <stdio.h>\nstatic NdsDispatchEntry* private_bank_storage[2];\n'
    for b in extra:include+='extern const NdsDispatchEntry g_dispatch_%s[];\nextern const unsigned g_dispatch_%s_len;\nextern unsigned %s_static(void);\n'%(b['id'],b['id'],b['id'])
    include+='static void private_bind_banks(DevBootProfile* p){\n'
    for i,b in enumerate(extra):
        include+=' {DevNativeBank bank={g_dispatch_%s,g_dispatch_%s_len,%s_static};size_t count=(size_t)p->banks[%d].count+bank.count;NdsDispatchEntry* storage=(NdsDispatchEntry*)calloc(count,sizeof(*storage));if(!storage || !dev_boot_merge_bank(&p->banks[%d],&bank,storage,count)){fprintf(stderr,"Private bank merge failed\\n");exit(86);}free(private_bank_storage[%d]);private_bank_storage[%d]=storage;}\n'%(b['id'],b['id'],b['id'],b['cpu'],b['cpu'],b['cpu'],b['cpu'])
    include+='}\nstatic void private_release_banks(void){free(private_bank_storage[0]);free(private_bank_storage[1]);}\n'
    (a.out/'extra_banks.inc').write_text(include)
    main=enable_copy_diagnostic((a.package/'private_main.c').read_text())
    if '#include "extra_banks.inc"' not in main:
        main=main.replace('static const DevRamRegion regions[]','#include "extra_banks.inc"\nstatic const DevRamRegion regions[]',1).replace('DevBootReport report;','private_bind_banks(&p);DevBootReport report;',1).replace('dev_boot_shutdown();','dev_boot_shutdown();private_release_banks();',1)
    (a.out/'private_main.c').write_text(main)
    profile='set(dev_dir "${CMAKE_CURRENT_LIST_DIR}")\nset(dev_cli "${CMAKE_CURRENT_LIST_DIR}/private_main.c")\n'
    for cpu in (0,1):
        files=[b['id']+suffix for b in extra if b['cpu']==cpu for suffix in ('.c','_dispatch.c','_identity.c')]
        profile+='set(dev_cpu%d_extra_sources %s)\n'%(cpu,' '.join('"${CMAKE_CURRENT_LIST_DIR}/'+name+'"' for name in files))
    (a.out/'profile.cmake').write_text(profile)
    for name, digest in parent_hashes.items():
        for folder in (a.package,a.out):
            if hashlib.sha256((folder/name).read_bytes()).hexdigest()!=digest:
                raise ValueError('copied parent preparation input changed')
    meta['status']='COPIED_NATIVE_BANK_GENERATED_NOT_RUN';meta['extra_banks']=extra;meta['copied_code_parent']=str(a.package);meta['copy_diagnostic_run']=str(a.run)
    meta['parent_storage']=storage
    if a.rom_overlay:
        meta['status']='ROM_OVERLAY_NATIVE_BANK_GENERATED_NOT_RUN'
        meta['overlay_preparation']={'source':row,'guest_preload_added':False,'original_loader_required':True,'live_validation_required':True}
    if not a.rom_overlay and copy_evidence.read_bytes()!=evidence_bytes:
        raise ValueError('native copy observation changed during preparation')
    (a.out/'preparation.json').write_text(json.dumps(meta,indent=2))
    print('CPU native bank generated from %s: %d bytes, %d instruction entries; NOT RUN.'%('owned ROM overlay' if a.rom_overlay else 'known image',len(raw),entry_count))


if __name__ == '__main__':
    main()
