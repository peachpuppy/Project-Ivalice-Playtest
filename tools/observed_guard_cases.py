"""Bind supplemental guarded cases to the jump actually preceding a native stop."""
import hashlib
import json
import re

import arm9_inline_switch_inventory as inventory
import arm9_move_switch_roots as move
import observed_signed_switch as signed


def certify(parent,meta,row,raw,run,key,source_bank):
    root=parent.parent
    if not re.fullmatch(r'copy_cpu0_[0-9]+',source_bank):raise ValueError('explicit guarded source bank required')
    selected=[b for b in meta.get('extra_banks',[]) if b['id']==source_bank]
    if len(selected)!=1:raise ValueError('guarded source bank missing or duplicated')
    bank=selected[0];identity={k:row[k] for k in inventory.IDENTITY}
    if bank.get('cpu')!=0 or bank.get('source_kind')!='owned_rom_overlay' or any(bank.get(k)!=v for k,v in identity.items()):
        raise ValueError('guarded source bank exact identity differs')
    def file(name):return inventory.links.checked(parent/name,root)
    if file(source_bank+'.bin').read_bytes()!=raw:raise ValueError('guarded source payload differs')
    context=inventory._context(parent,source_bank,raw,row['runtime_start'],bank['entry_count'])
    report=inventory._json(inventory.links.checked(bank['evidence'],root))
    if report.get('guard_cases'):raise ValueError('use an original nonsupplemented guarded source')
    inventory._root_proof(context,bank,report,parent,root,file('image0.bin').read_bytes(),meta)
    known=set()
    for other in meta.get('extra_banks',[]):
        if other.get('cpu')!=0 or other.get('source_kind')!='owned_rom_overlay':continue
        if any(other.get(k)!=v for k,v in identity.items() if k!='overlay_table_index'):continue
        if other.get('overlay_table_index')!=identity['overlay_table_index']:
            raise ValueError('complete same-overlay registration identity required')
        name=other['id']
        if file(name+'.bin').read_bytes()!=raw:raise ValueError('same-overlay registration payload differs')
        known.update(inventory._dispatch(name,file(name+'_dispatch.c').read_text(),raw,row['runtime_start'],other['entry_count']))
    stderr=inventory.links.checked(run/'stderr.log',root).read_text()
    recent=re.findall(r'recent cpu=(\d+) pc=([0-9a-fA-F]+) mode=(ARM|Thumb)',stderr)
    if not recent or recent[-1][0]!='0' or recent[-1][2]!='ARM':raise ValueError('last executed ARM9 jump required')
    last=int(recent[-1][1],16)
    roots,sites=move.plan(bank,raw,context['source'],file(source_bank+'_dispatch.c').read_text(),known)
    matched=[s for s in sites if s['dispatch']==last and key[1]=='arm' and key[0] in s['cases']]
    if len(matched)==1 and key in roots:
        site=matched[0]
    elif not matched:
        site=signed.site(bank,raw,context['source'],file(source_bank+'_dispatch.c').read_text(),known,recent,key)
    else:
        site=None
    if site is None:raise ValueError('actual missing case must follow the certified guarded jump')
    seeds={(a,'arm') for a in site['cases']}-known
    proof=dict(proof_kind=site['proof_kind'],source_bank=source_bank,site=site,
        source_preparation_sha256=hashlib.sha256(file('preparation.json').read_bytes()).hexdigest(),
        source_files_sha256={suffix:hashlib.sha256(file(source_bank+suffix).read_bytes()).hexdigest()
                             for suffix in ('.bin','.toml','.c','_dispatch.c')},
        last_executed_jump=last,novel_case_roots=[dict(address=a,mode=m) for a,m in sorted(seeds)],
        scope='Bounded syntactic cases of an actually observed jump; not a witness that every case executes.')
    return seeds,proof
