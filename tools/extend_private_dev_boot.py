"""Extend native coverage from a private development stop, never execute guest code."""
import argparse
from collections import deque
from retain_private_dev_boot import DEFAULT_ROOT, activity
import hashlib
import os
from private_dev_copies import enable_copy_diagnostic
import json
from pathlib import Path
import re
import shutil
import subprocess
from private_preparation_limits import require_bank_capacity

# Measured existing keys plus a bounded <=65536-row region exceed the old cap.
# Per-chunk generation and bank/version limits remain separate and finite.
MAX_BANK_ENTRIES=393216
MAX_FOLLOW_ENTRIES=8192
NEARBY_HALF_ENTRIES=3072


def frontier_arm_paths(known, thumb_words, load, raw, pc, budget):
    """Propose same-mode entries from an observed ARM PC and its immediate B/BL targets."""
    added, scanned, queued_targets = {}, set(), set()
    end = load + len(raw)
    frontier_entries = 0
    limit = min(512, budget)
    pending = deque([(pc, 64)])
    while pending and len(scanned) < 512 and len(added) < limit:
        start, words = pending.popleft()
        for address in range(start, min(start + 4*words, end - 3), 4):
            if address != pc and address in thumb_words:
                break
            if len(added) >= limit or len(scanned) >= 512:
                break
            key = (address, 'arm')
            if key not in known:
                added[key] = 4
            if address in scanned:
                continue
            scanned.add(address)
            offset = address - load
            word = int.from_bytes(raw[offset:offset+4], 'little')
            # Ordinary ARM conditional-space B/BL. cond=1111 rewrites this encoding
            # to BLX immediate on ARMv5T and must not seed a same-mode target.
            if word >> 28 == 15 or (word >> 25) & 7 != 5:
                continue
            displacement = ((word & 0xffffff) ^ 0x800000) - 0x800000
            target = (address + 8 + 4*displacement) & 0xffffffff
            if not load <= target <= end - 4 or target in thumb_words or target in queued_targets:
                continue
            queued_targets.add(target)
            pending.append((target, 16))
        if start == pc and words == 64:
            frontier_entries = len(added)
    return added, dict(frontier_window_entries=frontier_entries, branch_window_entries=len(added)-frontier_entries,
                       scanned_words=len(scanned), distinct_direct_targets=len(queued_targets))


def resident_arm_gaps(known, load, size, pc, budget=MAX_FOLLOW_ENTRIES, source_bytes=None):
    """Plan an immutable batch from links to the same resident image and CPU."""
    remaining = min(budget, MAX_FOLLOW_ENTRIES, MAX_BANK_ENTRIES - len(known))
    end = load + size
    if remaining < 1 or pc % 4 or not load <= pc <= end - 4 or (pc, 'arm') in known:
        raise ValueError('new aligned resident ARM frontier and available bank capacity required')
    arm = sorted(a for a, m in known if m == 'arm' and a % 4 == 0 and load <= a <= end - 4)
    thumb_words = {a & ~3 for a, m in known if m == 'thumb' and load <= a < end}
    # A stopped ARM PC is authoritative even when Thumb also enters the word.
    added = {(pc, 'arm'): 4}
    path_stats = {}
    if source_bytes is not None:
        if len(source_bytes) != size:
            raise ValueError('resident ARM compiler input size differs')
        added, path_stats = frontier_arm_paths(known, thumb_words, load, source_bytes, pc, remaining)
    short = []
    edges = []
    for i, left in enumerate(arm):
        start = left + 4
        right = arm[i+1] if i+1 < len(arm) else end
        missing = (right - start) // 4
        if missing < 1:
            continue
        if i+1 < len(arm) and missing <= 16 and all(a not in thumb_words for a in range(start, right, 4)):
            short.append((missing, abs(start - pc), start))
        else:
            edges.append((abs(start - pc), start, missing))
    closed = 0
    for missing, _, start in sorted(short):
        if len(added) >= remaining:
            break
        keys = [(a, 'arm') for a in range(start, start+4*missing, 4)]
        needed = sum(key not in added for key in keys)
        if len(added) + needed > remaining:
            continue
        added.update(dict.fromkeys(keys, 4))
        closed += 1
    hole_entries = len(added)
    # Breadth first: reach distinct long-gap boundaries before extending any one run.
    edges.sort()
    for offset in range(4):
        if len(added) >= remaining:
            break
        for _, start, missing in edges:
            if len(added) >= remaining:
                break
            if offset < missing and all(start+4*k not in thumb_words for k in range(offset+1)):
                added[(start+4*offset, 'arm')] = 4
    return added, dict(budget=remaining, planned_entries=len(added), candidate_short_holes=len(short),
                       planned_complete_holes=closed, planned_edge_entries=len(added)-hole_entries, **path_stats)

def empty_validation_addresses(source):
    return {int(address,16) for address in re.findall(r'NdsStaticValidation\s+\w+\s*=\s*\{0x([0-9A-Fa-f]+)u,\s*0u,',source)}


def dispatch_keys(source):
    return {(int(address,16),'thumb' if int(thumb) else 'arm') for address,thumb in re.findall(r'\{0x([0-9a-fA-F]+)u,\s*([01])u,\s*\w+,\s*&g_validation_\w+\}',source)}


def restrict_dispatch(source,bank,entries):
    # The emitter may add helper entry points beyond the authoritative list.
    # Register only requested new keys; leave generated instruction functions
    # and their live validation/dependency data completely unchanged.
    table=re.search(r'(const NdsDispatchEntry g_dispatch_'+re.escape(bank)+r'\[\] = \{\n)(.*?)(\n\};\nconst unsigned g_dispatch_'+re.escape(bank)+r'_len = )(\d+)u;',source,re.S)
    if not table:raise ValueError('native dispatch table grammar differs')
    kept=[];seen=set();removed=0
    for line in table[2].splitlines():
        keys=dispatch_keys(line)
        if len(keys)!=1:raise ValueError('native dispatch row grammar differs')
        key=next(iter(keys))
        if key in entries:
            if key in seen:raise ValueError('duplicate requested dispatch entry')
            kept.append(line);seen.add(key)
        else:removed+=1
    if seen!=set(entries):raise ValueError('requested resident dispatch entries missing')
    replacement=table[1]+'\n'.join(kept)+table[3]+str(len(kept))+'u;'
    return source[:table.start()]+replacement+source[table.end():],removed


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--package',type=Path,required=True);p.add_argument('--run',type=Path,required=True);p.add_argument('--out',type=Path,required=True);p.add_argument('--source',type=Path,required=True);p.add_argument('--follow-links',action='store_true',help='add bounded direct targets already emitted by the native translator')
    p.add_argument("--separate-bank",action="store_true",help="compile only new resident entries into an immutable additional bank")
    p.add_argument('--fill-arm-gaps', action='store_true', help='fill short gaps between resident ARM9 dispatch runs in a separate bank')
    a=p.parse_args()
    with activity(DEFAULT_ROOT, 'prepare'):
        return prepare(a)


def prepare(a):
    root=DEFAULT_ROOT.resolve()
    if a.out.exists() or a.out.resolve().parent!=root:raise ValueError('fresh private development output required')
    diagnostic=(a.run/'stderr.log').read_text()
    stop=re.search(r'DEV_BOOT_STOP reason=missing native code cpu=(\d+) pc=([0-9a-f]+) mode=(ARM|Thumb)',diagnostic)
    if not stop:raise ValueError('not a missing-code stop; no automatic semantic expansion')
    cpu=int(stop[1]);pc=int(stop[2],16);mode=stop[3].lower()
    gaps = getattr(a, 'fill_arm_gaps', False)
    if gaps and (cpu != 0 or mode != 'arm' or not a.separate_bank or not a.follow_links):
        raise ValueError('--fill-arm-gaps requires a resident ARM9 ARM stop with --follow-links --separate-bank')
    meta=json.loads((a.package/'preparation.json').read_text());image=meta['images'][cpu]
    if not image['load']<=pc<image['load']+image['bytes']:raise ValueError('missing code outside loaded image; loader/TCM/overlay decision required')
    extra=list(meta.get('extra_banks',[]))
    if a.separate_bank:
        if not a.follow_links or a.package.resolve().parent!=root or a.run.resolve().parent!=a.package.resolve():raise ValueError('bounded resident follow-links package required')
        process=json.loads((a.run/'process.json').read_text())
        if process.get('status')!='RETURNED' or process.get('exit')!=86:raise ValueError('completed native stop required')
        require_bank_capacity(extra)
        if subprocess.check_output(['git','-C',str(a.source),'rev-parse','HEAD'],text=True).strip()!='54967a4e26bcd6ad46445d51bab3214decc3fd59':raise ValueError('pinned translator checkout differs')
        if hashlib.sha256((a.source/'recompiler/build-ivalice/nds_recompile.exe').read_bytes()).hexdigest()!='b64d41cf1ef73fafe322d9df63dbdb9df7de27415986d1f2b6a77ec29b9c2055':raise ValueError('pinned translator binary differs')
    chunk='copy_cpu%d_%d'%(cpu,len(extra))
    a.out.mkdir()
    for name in ['image0.bin','image1.bin','image0.inc','image1.inc','cpu0_identity.c','cpu1_identity.c','abi_globals.inc','profile.cmake']:
        shutil.copyfile(a.package/name,a.out/name)
    for bank in meta.get('extra_banks',[]):
        if not re.fullmatch(r'(?:wram|copy)_cpu[01]_\d+',bank['id']):raise ValueError('invalid extra bank identifier')
        for suffix in ('.bin','.toml','.c','_dispatch.c','.h','_identity.c'):shutil.copyfile(a.package/(bank['id']+suffix),a.out/(bank['id']+suffix))
    if meta.get('extra_banks'):shutil.copyfile(a.package/'extra_banks.inc',a.out/'extra_banks.inc')
    if meta.get('logo_reference'):
        for name in ('logo_reference.bin','logo_reference.inc'):shutil.copyfile(a.package/name,a.out/name)
    if meta.get('boot_header'):
        for name in ('boot_header.bin','boot_header.inc'):shutil.copyfile(a.package/name,a.out/name)
    if meta.get('card_source'):
        for name in ('card_boot.bin','card_boot.inc'):shutil.copyfile(a.package/name,a.out/name)
    main=re.sub(r'\bp\.instruction_limit=(\d+)', lambda m:'p.instruction_limit=%d'%min(64000000000,max(1000000,int(m[1]))), (a.package/'private_main.c').read_text())
    if 'p.main_ram_mirrors=' not in main:main=main.replace('p.instruction_limit=1000000;', 'p.instruction_limit=1000000;p.main_ram_mirrors=1;')
    if 'p.ds_wram=' not in main:main=main.replace('p.main_ram_mirrors=1;', 'p.main_ram_mirrors=1;p.ds_wram=1;p.initial_wramcnt=3;')
    (a.out/'private_main.c').write_text(enable_copy_diagnostic(main))
    added_total=0;filtered_empty_entries=0;filtered_dispatch_entries=0;frontier_only_fallback=False;frontier_forward_fallback=False;omitted_speculative_entries=0
    for c in range(2):
        cfg=(a.package/('cpu%d.toml'%c)).read_text();header=cfg.split('[[entry_point]]')[0]
        entries={(int(addr),m):int(size) for addr,m,size in re.findall(r'addr=(\d+)\nmode="(arm|thumb)"\nname="[^"]+"\nsize=(\d+)',cfg)}
        resident_chunks=[b for b in extra if b['cpu']==c and b.get('source_kind')=='resident_initial_image']
        if resident_chunks and not a.separate_bank:raise ValueError('resident chunks require separate-bank continuation')
        source_bytes=(a.package/('image%d.bin'%c)).read_bytes()
        if len(source_bytes)!=meta['images'][c]['bytes']:raise ValueError('resident initial image size differs')
        source_hash=hashlib.sha256(source_bytes).hexdigest()
        for b in resident_chunks:
            if b.get('source_image')!=c or b.get('source_sha256')!=source_hash or b['runtime_start']!=meta['images'][c]['load'] or b['size']!=len(source_bytes) or hashlib.sha256((a.package/(b['id']+'.bin')).read_bytes()).hexdigest()!=source_hash:raise ValueError('resident chunk source identity differs')
            old=(a.package/(b['id']+'.toml')).read_text()
            old_entries={(int(addr),m):int(size) for addr,m,size in re.findall(r'addr=(\d+)\nmode="(arm|thumb)"\nname="[^"]+"\nsize=(\d+)',old)}
            if set(entries)&set(old_entries):raise ValueError('resident chunks overlap prior resident entries')
            entries.update(old_entries)
        if a.separate_bank:
            emitted=set()
            for name in ['authored_cpu%d_dispatch.c'%c]+[b['id']+'_dispatch.c' for b in resident_chunks]:
                keys=dispatch_keys((a.package/name).read_text())
                if emitted&keys:raise ValueError('existing resident dispatch entries overlap')
                emitted|=keys
            if not set(entries)<=emitted:raise ValueError('configured resident entries absent from existing dispatch')
            for address,m in emitted:entries.setdefault((address,m),2 if m=='thumb' else 4)
        before_entries=dict(entries);before=set(entries)
        if c==cpu and gaps:
            planned, gap_stats = resident_arm_gaps(before, image['load'], image['bytes'], pc, source_bytes=source_bytes)
            entries.update(planned)
        elif c==cpu:
            width=2 if mode=='thumb' else 4
            if a.follow_links:
                # A finite same-mode neighborhood, not a pointer/data scan. Mixed
                # ARM/Thumb data is speculative; the actual frontier cannot be
                # filtered, and execution still validates bytes and CPU mode.
                low=(max(image['load'],pc-NEARBY_HALF_ENTRIES*width)+width-1)&~(width-1)
                high=min(image['load']+image['bytes'],pc+NEARBY_HALF_ENTRIES*width)
            else:
                low=pc;high=min(image['load']+image['bytes'],pc+64*width)
            for address in range(low,high-width+1,width):entries.setdefault((address,mode),width)
        added_total+=len(set(entries)-before)
        if a.follow_links and c==cpu and not gaps:
            bank='\n'.join((a.package/name).read_text() for name in ['authored_cpu%d.c'%c]+[b['id']+'.c' for b in resident_chunks])
            targets=re.findall(r'NdsLinkSlot\s+_lnk_([0-9A-Fa-f]+)_[bc]\s*=\s*\{0,\s*0u,\s*0x([0-9A-Fa-f]+)u,\s*0\}',bank)
            # Prefer direct links near the observed frontier, then close the
            # remaining known links in address order. No arbitrary data scanning.
            targets.sort(key=lambda pair:(abs(int(pair[0],16)-pc),int(pair[0],16),int(pair[1],16)))
            bounds=meta['images'][c]
            for _,encoded in targets:
                target=int(encoded,16);m='thumb' if target&1 else 'arm';address=target&~1;width=2 if m=='thumb' else 4
                if (address,m) in entries or address%width or not bounds['load']<=address<bounds['load']+bounds['bytes']:continue
                for i in range(min(16,(bounds['load']+bounds['bytes']-address)//width)):
                    key=(address+i*width,m)
                    if key in entries:continue
                    if added_total>=MAX_FOLLOW_ENTRIES or len(entries)>=MAX_BANK_ENTRIES:break
                    entries[key]=width;added_total+=1
                if added_total>=MAX_FOLLOW_ENTRIES:break
        if len(entries)>MAX_BANK_ENTRIES:raise ValueError('development bank entry bound reached')
        if entries==before_entries:
            for name in ('cpu%d.toml'%c,'authored_cpu%d.c'%c,'authored_cpu%d_dispatch.c'%c,'authored_cpu%d.h'%c):
                shutil.copy2(a.package/name,a.out/name)
            continue
        bank_name='authored_cpu%d'%c
        binary=a.out/('image%d.bin'%c)
        if a.separate_bank:
            if c!=cpu:raise ValueError('separate bank unexpectedly changes the peer CPU')
            for name in ('cpu%d.toml'%c,'authored_cpu%d.c'%c,'authored_cpu%d_dispatch.c'%c,'authored_cpu%d.h'%c):shutil.copy2(a.package/name,a.out/name)
            entries={key:value for key,value in entries.items() if key not in before}
            if (pc,mode) not in entries or not 0<len(entries)<=MAX_FOLLOW_ENTRIES:raise ValueError('bounded new resident frontier required')
            bank_name=chunk
            header,count=re.subn(r'(?m)^id="[^"]+"$', 'id="'+chunk+'"',header)
            if count!=1:raise ValueError('resident program identity field differs')
            binary=a.out/(chunk+'.bin');shutil.copyfile(a.package/('image%d.bin'%c),binary)
        for attempt in range(3 if a.separate_bank else 2):
            text=header
            for (address,m),size in sorted(entries.items()):text+='[[entry_point]]\naddr=%d\nmode="%s"\nname="dev_%x_%s"\nsize=%d\n'%(address,m,address,m,size)
            config=a.out/(chunk+'.toml' if a.separate_bank else 'cpu%d.toml'%c);config.write_text(text)
            suffix=('', '-after-empty-filter', '-frontier-retry')[attempt]
            with (a.out/('translate%d%s.log'%(c,suffix))).open('xb') as log:
                subprocess.run([str(a.source/'recompiler/build-ivalice/nds_recompile.exe'),'--config',str(config),'--bin',str(binary),'--out',str(a.out),'--bank',bank_name,'--validate-live-bytes','--inline-leaf-max-insns','0'],stdout=log,stderr=subprocess.STDOUT,timeout=30,check=True,env=dict(os.environ,NDSRECOMP_NO_RELOC_SCAN='1'))
            dispatch=a.out/(bank_name+'_dispatch.c')
            empty=empty_validation_addresses(dispatch.read_text())
            if a.separate_bank:empty&={key[0] for key in entries} # unrequested index rows are removed below
            if not empty:break
            if a.separate_bank and attempt<2 and not frontier_only_fallback and (pc in empty or frontier_forward_fallback or (gaps and attempt)):
                # Speculative neighboring entries can affect the emitter's code/
                # data classification. Retry a small forward window, then only the
                # observed instruction. Never accept empty registered validation.
                shutil.copyfile(dispatch,a.out/(chunk+'.before-frontier-narrow-%d.c.txt'%attempt))
                shutil.copyfile(config,a.out/(chunk+'.before-frontier-narrow-%d.toml.txt'%attempt))
                original_count=len(entries);width=2 if mode=='thumb' else 4
                if not attempt and not gaps:
                    entries={(address,mode):width for address in range(pc,min(pc+64,image['load']+image['bytes'])-width+1,width) if (address,mode) not in before}
                    frontier_forward_fallback=True
                else:
                    entries={(pc,mode):width};frontier_only_fallback=True
                if (pc,mode) not in entries:raise ValueError('frontier instruction extends beyond original image')
                omitted_speculative_entries+=original_count-len(entries)
                added_total=len(entries)
                continue
            if not a.follow_links or attempt or (c==cpu and pc in empty):raise ValueError('actual frontier or existing translation has zero validation bytes; translator support required')
            rejected={key for key in entries if key[0] in empty and key not in before}
            if not rejected:raise ValueError('existing translation has zero validation bytes')
            shutil.copyfile(dispatch,a.out/('cpu%d.before-empty-filter.c.txt'%c))
            shutil.copyfile(config,a.out/('cpu%d.before-empty-filter.toml'%c))
            for key in rejected:del entries[key]
            added_total-=len(rejected);filtered_empty_entries+=len(rejected)
        if a.separate_bank:
            dispatch=a.out/(chunk+'_dispatch.c');original=dispatch.read_text()
            restricted,removed=restrict_dispatch(original,chunk,entries)
            if empty_validation_addresses(restricted)&{key[0] for key in entries}:raise ValueError('registered resident entry has empty validation')
            if removed:
                (a.out/(chunk+'.before-entry-filter.c.txt')).write_text(original)
                dispatch.write_text(restricted)
            filtered_dispatch_entries+=removed
            (a.out/(chunk+'_identity.c')).write_text('#include "runtime_arm.h"\nunsigned %s_static(void){return NDS_STATIC_CPU;}\n'%chunk)
            extra.append(dict(id=chunk,cpu=cpu,runtime_start=image['load'],source_start=image['load'],size=image['bytes'],entry_count=len(entries),source_kind='resident_initial_image',source_image=cpu,source_sha256=hashlib.sha256(binary.read_bytes()).hexdigest()))
    if a.separate_bank:
        if not extra or extra[-1]['id']!=chunk:raise ValueError('new resident chunk was not prepared')
        include='#include <stdlib.h>\n#include <stdio.h>\nstatic NdsDispatchEntry* private_bank_storage[2];\n'
        for b in extra:include+='extern const NdsDispatchEntry g_dispatch_%s[];\nextern const unsigned g_dispatch_%s_len;\nextern unsigned %s_static(void);\n'%(b['id'],b['id'],b['id'])
        include+='static void private_bind_banks(DevBootProfile* p){\n'
        for b in extra:
            include+=' {DevNativeBank bank={g_dispatch_%s,g_dispatch_%s_len,%s_static};size_t count=(size_t)p->banks[%d].count+bank.count;NdsDispatchEntry* storage=(NdsDispatchEntry*)calloc(count,sizeof(*storage));if(!storage || !dev_boot_merge_bank(&p->banks[%d],&bank,storage,count)){fprintf(stderr,"Private bank merge failed\\n");exit(86);}free(private_bank_storage[%d]);private_bank_storage[%d]=storage;}\n'%(b['id'],b['id'],b['id'],b['cpu'],b['cpu'],b['cpu'],b['cpu'])
        include+='}\nstatic void private_release_banks(void){free(private_bank_storage[0]);free(private_bank_storage[1]);}\n'
        (a.out/'extra_banks.inc').write_text(include)
        if '#include "extra_banks.inc"' not in main:
            main=main.replace('static const DevRamRegion regions[]','#include "extra_banks.inc"\nstatic const DevRamRegion regions[]',1).replace('DevBootReport report;','private_bind_banks(&p);DevBootReport report;',1).replace('dev_boot_shutdown();','dev_boot_shutdown();private_release_banks();',1)
            (a.out/'private_main.c').write_text(enable_copy_diagnostic(main))
        profile='set(dev_dir "${CMAKE_CURRENT_LIST_DIR}")\nset(dev_cli "${CMAKE_CURRENT_LIST_DIR}/private_main.c")\n'
        for c in (0,1):
            files=[b['id']+suffix for b in extra if b['cpu']==c for suffix in ('.c','_dispatch.c','_identity.c')]
            profile+='set(dev_cpu%d_extra_sources %s)\n'%(c,' '.join('"${CMAKE_CURRENT_LIST_DIR}/'+name+'"' for name in files))
        (a.out/'profile.cmake').write_text(profile)
        meta['extra_banks']=extra
    meta['status']='COVERAGE_EXTENDED_NOT_RUN';meta['extension']={'cpu':cpu,'pc':pc,'mode':mode,'maximum_added_instructions':MAX_FOLLOW_ENTRIES if a.follow_links else 64,'added_instructions':added_total,'follow_direct_links':a.follow_links,'same_mode_neighborhood_half_entries':NEARBY_HALF_ENTRIES if a.follow_links else 0,'direct_target_order':'nearest observed frontier first','filtered_empty_speculative_entries':filtered_empty_entries}
    meta['extension']['separate_resident_bank']=a.separate_bank
    meta['extension']['filtered_unrequested_dispatch_entries']=filtered_dispatch_entries
    meta['extension']['frontier_only_fallback']=frontier_only_fallback
    meta['extension']['frontier_forward_fallback']=frontier_forward_fallback
    meta['extension']['omitted_speculative_entries']=omitted_speculative_entries
    if gaps:
        meta['extension'].update(resident_arm_gaps=gap_stats, follow_direct_links=False, direct_target_order=None,
                                 same_mode_neighborhood_half_entries=0, maximum_added_instructions=gap_stats['budget'])
    if frontier_only_fallback or frontier_forward_fallback:meta['extension']['same_mode_neighborhood_half_entries']=0
    (a.out/'preparation.json').write_text(json.dumps(meta,indent=2))
    print('Private native coverage extended: %d instruction entries; bounded to loaded images; NOT RUN.'%added_total)


if __name__ == '__main__':
    main()
