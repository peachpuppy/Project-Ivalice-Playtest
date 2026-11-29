"""Compile mode-separated immutable banks for one observed overlay. Source bytes only."""
import hashlib
import os
import re
import subprocess
from collections import Counter
from extend_private_dev_boot import dispatch_keys, restrict_dispatch


def prune_unused_empty_validations(source):
    """After restricting dispatch, remove only unused zero-length records and their empty arrays."""
    array = re.compile(r'(?m)^static const uint8_t (g_validation_\w+_bytes)\[\] = \{\s*\};[ \t]*\n?')
    arrays = {match[1] for match in array.finditer(source)}
    empty_initializer = r'=\s*\{\s*\}\s*;'
    if not arrays:
        if re.search(empty_initializer,source):
            raise ValueError('unexpected empty initializer in generated dispatch')
        return source, 0
    record = re.compile(r'(?m)^static const NdsStaticValidation (g_validation_\w+) = '
                        r'\{0x[0-9a-fA-F]+u,\s*0u,\s*(g_validation_\w+_bytes),\s*\w+,\s*\d+u\};[ \t]*\n?')
    refs = Counter(re.findall(r'\bg_validation_\w+\b', source))
    records = {match[1] for match in record.finditer(source) if match[2] in arrays and refs[match[1]] == 1}
    kept = record.sub(lambda match: '' if match[1] in records else match[0], source)
    refs = Counter(re.findall(r'\bg_validation_\w+\b', kept))
    if any(refs[name] != 1 for name in arrays):
        raise ValueError('an empty validation-byte array is still referenced after dispatch restriction')
    kept = array.sub('',kept)
    if re.search(empty_initializer,kept):
        raise ValueError('unexpected empty initializer in generated dispatch')
    return kept, len(arrays)


def incomplete_rows(dispatch, entries):
    ranges = {name:(int(start,16),int(size)) for name,start,size in re.findall(
        r'NdsStaticValidation\s+(\w+)\s*=\s*\{\s*0x([0-9a-fA-F]+)u,\s*(\d+)u,',dispatch)}
    complete = set()
    for addr,thumb,name in re.findall(r'\{0x([0-9a-fA-F]+)u,\s*([01])u,\s*\w+,\s*&(g_validation_\w+)\}',dispatch):
        pc = int(addr,16); key = (pc,'thumb' if thumb=='1' else 'arm')
        base,length = ranges.get(name,(0,0))
        if key in entries and base <= pc and pc+entries[key] <= base+length:
            complete.add(key)
    return entries.keys()-complete


def compile_overlay(args, row, raw, extra):
    from private_overlay_source import observed_prefix, fnv32, sha256, MAX_OVERLAY_BYTES
    start = row['runtime_start']; end = start+len(raw); pc = row['pc']
    mode = 'thumb' if row['thumb'] else 'arm'
    if not 8 <= len(raw) <= MAX_OVERLAY_BYTES or row['cpu'] or len(raw)!=row['size'] or sha256(raw)!=row['overlay_sha256']:
        raise ValueError('verified bounded uncompressed ARM9 overlay required')
    prefix = observed_prefix(args.package,args.run)
    offset = pc-start
    sample = raw[offset:offset+prefix['size']]
    if (prefix['pc']!=pc or prefix['thumb']!=row['thumb'] or len(sample)!=prefix['size'] or
        [fnv32(sample[:4]),fnv32(sample[:8]),fnv32(sample)]!=prefix['hashes'] or
        ('matched_copy_sha256' in prefix and sha256(sample)!=prefix['matched_copy_sha256'])):
        raise ValueError('current observed prefix differs from the selected overlay')
    modes = [mode] if args.overlay_coverage=='current' else [mode,'arm' if mode=='thumb' else 'thumb']
    from private_preparation_limits import require_bank_capacity
    require_bank_capacity(extra, len(modes))
    known = set()
    identity=('cpu','source_kind','runtime_start','size','overlay_id','file_id','source_rom_offset','overlay_sha256')
    for bank in extra:
        if all(bank.get(key)==row[key] for key in identity):
            name=bank['id']
            if (args.package/(name+'.bin')).read_bytes()!=raw:
                raise ValueError('prior overlay compiler input differs')
            known.update(dispatch_keys((args.package/(name+'_dispatch.c')).read_text()))
    if (pc,mode) in known:
        raise ValueError('observed frontier already has a row from this exact overlay')
    results=[]
    for selected in modes:
        width=2 if selected=='thumb' else 4
        entries={(addr,selected):width for addr in range(start,end-width+1,width) if (addr,selected) not in known}
        if not entries:continue
        required=(pc,mode) if selected==mode else None
        name='copy_cpu0_%d'%(len(extra)+len(results))
        binary=args.out/(name+'.bin');config=args.out/(name+'.toml');dispatch=args.out/(name+'_dispatch.c')
        binary.write_bytes(raw);initial=len(entries)
        for attempt in range(3):
            entry_pc=pc if required else min(key[0] for key in entries)
            header='[program]\nname="verified ROM overlay"\nid="%s"\ncpu="arm9"\nload_address=%d\nsize=%d\nentry_pc=%d\nauthoritative_entry_points=true\n[identity]\nsha1="%s"\n'%(name,start,len(raw),entry_pc,hashlib.sha1(raw).hexdigest())
            config.write_text(header+''.join('[[entry_point]]\naddr=%d\nmode="%s"\nname="mapped_%x_%s"\nsize=%d\n'%(addr,m,addr,m,size) for (addr,m),size in sorted(entries.items())))
            with (args.out/('translate-%s-%d.log'%(name,attempt))).open('xb') as log:
                subprocess.run([str(args.source/'recompiler/build-ivalice/nds_recompile.exe'),'--config',str(config),'--bin',str(binary),'--out',str(args.out),'--bank',name,'--validate-live-bytes','--inline-leaf-max-insns','0'],stdout=log,stderr=subprocess.STDOUT,check=True,timeout=90,env=dict(os.environ,NDSRECOMP_NO_RELOC_SCAN='1'))
            text=dispatch.read_text();bad=incomplete_rows(text,entries)
            # Keep valid generated rows from the original translation. Empty helper or other-mode
            # rows never enter the package's registered dispatch table.
            if required in bad:
                if len(entries)==1:raise ValueError('actual overlay frontier has incomplete validation in isolation')
                entries={required:width};continue
            for key in bad:del entries[key]
            if not entries:break
            final,_=restrict_dispatch(text,name,entries)
            final,pruned=prune_unused_empty_validations(final)
            dispatch.write_text(final)
            # Config and metadata describe only registered rows; the emitted functions and their
            # original dependencies stay intact. Keep the translator input for reproducibility.
            if bad:
                (args.out/(name+'.translator-input.toml.txt')).write_text(config.read_text())
                if not required:
                    header=header.replace('entry_pc=%d\n'%entry_pc,'entry_pc=%d\n'%min(k[0] for k in entries))
                config.write_text(header+''.join('[[entry_point]]\naddr=%d\nmode="%s"\nname="mapped_%x_%s"\nsize=%d\n'%(addr,m,addr,m,size) for (addr,m),size in sorted(entries.items())))
            (args.out/(name+'_identity.c')).write_text('#include "runtime_arm.h"\nunsigned %s_static(void){return NDS_STATIC_CPU;}\n'%name)
            result={key:row[key] for key in identity+('source_start','evidence')}
            result.update(id=name,entry_count=len(entries),coverage_mode=selected,initial_candidates=initial,omitted_candidates=initial-len(entries),pruned_empty_arrays=pruned)
            results.append(result);break
    if not results or results[0]['coverage_mode']!=mode:
        raise ValueError('no validated actual overlay bank')
    return results
