"""Plan-only inline-switch inventories, separated by exact ARM9 input identity."""
from arm9_inline_switch_patterns import CALLBACK_PATTERNS, REPLAYED_PATTERNS
import argparse
import hashlib
import json
from pathlib import Path
import re

from arm_inline_switch_roots import collect
import prepare_private_resident_links as links
import private_overlay_source as overlay

IDENTITY=('overlay_table_index','overlay_id','file_id','overlay_sha256','runtime_start','size','source_rom_offset')


def _json(path):
    with path.open('rb') as file:data=file.read(4*1024*1024+1)
    if len(data)>4*1024*1024:raise ValueError('bounded JSON evidence required')
    return json.loads(data)


def _entries(config):
    entries=set()
    for section in config.split('[[entry_point]]')[1:]:
        address=re.findall(r'(?m)^addr=([0-9]+)$',section)
        mode=re.findall(r'(?m)^mode="(arm|thumb)"$',section)
        if len(address)!=1 or len(mode)!=1:raise ValueError('explicit typed entry rows required')
        key=int(address[0]),mode[0]
        if key in entries:raise ValueError('duplicate compiler root')
        entries.add(key)
    if not entries:raise ValueError('nonempty compiler root list required')
    return entries


def _dispatch(name,text,raw,load,count=None):
    """Validate actual root/guard bytes, not only non-null validation pointers."""
    keys=links.region.ext.dispatch_keys(text)
    rows=re.findall(r'\{0x([0-9a-fA-F]+)u,\s*([01])u,\s*\w+,\s*&(g_validation_\w+)\}',text)
    lengths=re.findall(r'const unsigned g_dispatch_'+re.escape(name)+r'_len = ([0-9]+)u;',text)
    if not keys or len(rows)!=len(keys) or lengths!=[str(len(keys))] or count is not None and (type(count) is not int or count!=len(keys)):
        raise ValueError('dispatch row count/identity differs')
    arrays={n:v for n,v in re.findall(r'static const uint8_t (\w+)\[\] = \{(.*?)\};',text,re.S)}
    records={n:(int(a,16),int(s),pointer.strip()) for n,a,s,pointer in re.findall(
        r'NdsStaticValidation\s+(g_validation_\w+)\s*=\s*\{0x([0-9a-fA-F]+)u,\s*([0-9]+)u,\s*([^,}]+),',text)}
    verified=set()
    for a,t,n in rows:
        address=int(a,16);width=2 if t=='1' else 4
        if n not in verified:
            base,size,pointer=records.get(n,(0,0,''))
            literal=arrays.get(pointer,'')
            if (not size or not load<=base<=load+len(raw)-size or
                    re.sub(r'0x[0-9a-fA-F]{2}u|[\s,]','',literal)):
                raise ValueError('validation range/array unsupported')
            value=bytes(int(v,16) for v in re.findall(r'0x([0-9a-fA-F]{2})u',literal))
            if len(value)!=size or value!=raw[base-load:base-load+size]:
                raise ValueError('validation bytes differ from original input')
            verified.add(n)
        base,size,_=records[n]
        if address%width or not base<=address<=base+size-width:raise ValueError('root row outside exact validation')
    return keys


def _file(package,name):
    return links.checked(package/name,package)


def _context(package,name,raw,load,count=None,*,inventory=True):
    # Public preparers name the initial config cpu0.toml, but its bank id/C
    # symbols remain authored_cpu0. Extra-bank configs use their bank name.
    config_file='cpu0.toml' if name=='authored_cpu0' else name+'.toml'
    config=_file(package,config_file).read_text().replace('\r\n','\n')
    head=config.partition('[[entry_point]]')[0].splitlines()
    for field in (f'id="{name}"','cpu="arm9"',f'load_address={load}',f'size={len(raw)}',f'sha1="{hashlib.sha1(raw).hexdigest()}"'):
        if [line for line in head if line.startswith(field.split('=')[0]+'=')]!=[field]:
            raise ValueError('compiler input identity differs: '+name)
    roots=_entries(config)
    # Resident extension copies the original program header while replacing
    # its explicit entry list. entry_pc therefore need not be among these rows.
    # Rooted overlays have their separate producer-specific check below.
    for section in config.split('[[entry_point]]')[1:]:
        spans=re.findall(r'(?m)^size=([0-9]+)$',section)
        address=int(re.findall(r'(?m)^addr=([0-9]+)$',section)[0])
        mode=re.findall(r'(?m)^mode="(arm|thumb)"$',section)[0]
        if len(spans)>1 or spans and not links.WIDTH[mode]<=int(spans[0])<=load+len(raw)-address:
            raise ValueError('declared typed root span leaves original input')
    for address,mode in roots:
        width=links.WIDTH[mode]
        if address%width or not load<=address<=load+len(raw)-width:raise ValueError('root outside original input')
    known=_dispatch(name,_file(package,name+'_dispatch.c').read_text(),raw,load,count)
    return dict(name=name,raw=raw,load=load,config=config,roots=roots,known=known,
                source=_file(package,name+'.c').read_text() if inventory else '',inventory=inventory)


def _root_proof(context,bank,report,package,root,image,meta,ancestors=(),proof_cache=None):
    identity={k:bank[k] for k in IDENTITY};kind=bank['root_evidence_kind']
    if 'authoritative_entry_points' in context['config'] or re.search(r'(?m)^size=',context['config'].partition('[[entry_point]]')[2]):
        raise ValueError('root-only CFG compiler input required')
    if kind=='reviewed_r2_callback_cfg_entry':
        import prepare_private_r2_callback_roots as r2prep
        if report.get('schema')!='ivalice-reviewed-r2-callback-roots-v1' or report.get('identity')!=identity or report.get('bank')!=bank['id']:
            raise ValueError('reviewed R2 callback report identity differs')
        parent=links.checked(report['parent'],root)
        if parent.parent!=root or parent==package or parent in ancestors or len(ancestors)>=16:
            raise ValueError('reviewed R2 callback parent cycle/bounds')
        before=_file(parent,'preparation.json').read_bytes()
        if hashlib.sha256(before).hexdigest()!=report.get('parent_preparation_sha256') or _file(parent,'image0.bin').read_bytes()!=image:
            raise ValueError('reviewed R2 callback immutable parent differs')
        request_path=links.checked(report['request_path'],root);request_bytes=request_path.read_bytes()
        request=json.loads(request_bytes)
        review_bytes=links.checked(request['independent_review'],root).read_bytes()
        if (hashlib.sha256(request_bytes).hexdigest()!=report.get('request_sha256') or request!=report.get('request')
                or hashlib.sha256(review_bytes).hexdigest()!=report.get('review_sha256')):
            raise ValueError('reviewed R2 request/review bytes differ')
        r2prep.bind_review(request,review_bytes,image,meta['images'][0]['load'])
        prior=r2prep.reproduce(parent,request,root)
        if prior!=report.get('plan') or r2prep.batch.digest(prior)!=report.get('plan_sha256'):
            raise ValueError('reviewed R2 caller plan differs')
        seeds={(r['address'],r['mode']) for r in prior['typed_seeds']}
        expected={(r['address'],r['mode']) for r in report.get('typed_seeds',[])}
        known=set()
        for name in prior['registration_banks']:
            known.update(_dispatch(name,_file(parent,name+'_dispatch.c').read_text(),context['raw'],context['load']))
        cases,_=collect(context['source'],context['known']|known,context['raw'],context['load'])
        if (not seeds or not seeds<=context['known'] or not seeds<=expected or context['known']&known
                or not expected<=seeds|{(a,'arm') for a in cases}
                or report.get('added_dispatch_entries')!=len(context['known'])):
            raise ValueError('reviewed R2 positive net/typed closure differs')
    elif kind=='static_loader_direct_entry':
        if report.get('schema') not in ('ivalice-static-overlay-loader-roots-v1','ivalice-static-overlay-loader-roots-v2') or report.get('resident_sha256')!=hashlib.sha256(image).hexdigest():
            raise ValueError('static loader root report binding differs')
        expected={(r['address'],r['mode']) for r in report.get('roots',[]) if all(r.get(k)==v for k,v in identity.items())}
    elif kind in ('inline_switch_case_cfg_entry','static_field_callback_cfg_entry'):
        if report.get('schema')!='ivalice-inline-switch-batch-v1':raise ValueError('inline batch schema differs')
        parent=links.checked(report['parent'],root)
        if parent.parent!=root or parent==package or _file(parent,'image0.bin').read_bytes()!=image:
            raise ValueError('inline batch exact parent/resident differs')
        before=_file(parent,'preparation.json').read_bytes();prior_meta=json.loads(before)
        if (hashlib.sha256(before).hexdigest()!=report.get('parent_preparation_sha256')
                or prior_meta.get('ROM_sha256')!=meta.get('ROM_sha256')):
            raise ValueError('inline batch immutable parent binding differs')
        pattern=report.get('case_pattern','adjacent')
        if (kind=='static_field_callback_cfg_entry') != (pattern in CALLBACK_PATTERNS):
            raise ValueError('callback producer kind differs')
        if pattern in REPLAYED_PATTERNS:
            import prepare_private_inline_switch_batch as batch
            anchor=report.get('callback_anchor_bank')
            token=str(parent),hashlib.sha256(before).hexdigest(),pattern,anchor
            planned=proof_cache.get(token) if proof_cache is not None else None
            if planned is None:
                planned=batch.plan(parent,prior_meta,root,case_pattern=pattern,callback_anchor_bank=anchor,
                                   _ancestors=ancestors+(package,),_proof_cache=proof_cache)
                if proof_cache is not None:proof_cache[token]=planned
            _,proven,fingerprint=planned
        elif pattern=='adjacent':
            token=str(parent),hashlib.sha256(before).hexdigest()
            prior=proof_cache.get(token) if proof_cache is not None else None
            if prior is None:
                prior=inspect(parent,prior_meta,private_root=root,_ancestors=ancestors+(package,),_proof_cache=proof_cache)
                if proof_cache is not None:proof_cache[token]=prior
            proven=[g for g in prior['groups'] if g['identity']['source_kind']=='owned_rom_overlay'
                    and g['novelty_known'] and g['novel_case_count']]
            fingerprint=hashlib.sha256(json.dumps(proven,sort_keys=True,separators=(',',':')).encode()).hexdigest()
        else:raise ValueError('inline batch case pattern differs')
        selected=[g for g in report.get('groups',[]) if g.get('id')==bank['id'] and g.get('identity')==identity]
        proofs=[g for g in proven if all(g['identity'].get(k)==v for k,v in identity.items())]
        if len(selected)!=1 or len(proofs)!=1 or report.get('plan_sha256')!=fingerprint or selected[0].get('case_seed_proof')!=proofs[0]:
            raise ValueError('inline batch recomputed case proof differs')
        generated=selected[0];proof=proofs[0]
        expected={(r['address'],r['mode']) for r in generated.get('typed_seeds',[])}
        seeds={(r['address'],r['mode']) for r in proof['novel_case_roots']}
        known=set()
        for name in proof['registration_banks']:
            known.update(_dispatch(name,_file(parent,name+'_dispatch.c').read_text(),context['raw'],context['load']))
        cases,_=collect(context['source'],context['known']|known,context['raw'],context['load'])
        if (not seeds or not seeds<=context['known'] or not seeds<=expected or context['known']&known
                or not expected<=seeds|{(a,'arm') for a in cases}
                or generated.get('added_dispatch_entries')!=len(context['known'])):
            raise ValueError('inline batch positive net/typed closure proof differs')
    else:
        if report.get('schema')!='ivalice-observed-overlay-root-v1' or report.get('identity')!=identity:
            raise ValueError('observed CFG summary identity differs')
        expected={(r['address'],r['mode']) for r in report.get('typed_seeds',[])}
        actual_root=(report.get('root',{}).get('address'),report.get('root',{}).get('mode'))
        if actual_root not in expected or actual_root not in context['known'] or report.get('added_dispatch_entries')!=len(context['known']):
            raise ValueError('observed root missing from newly emitted exact dispatch')
        parent=links.checked(report['parent'],root);run=links.checked(report['origin_run'],root)
        origin=run.parent
        if parent.parent!=root or _file(parent,'image0.bin').read_bytes()!=image:
            raise ValueError('observed parent/resident image differs')
        evidence=links.checked(report['evidence'],root)
        if origin!=parent or 'observation_lineage' in report:
            from private_overlay_lineage import bind_lineage
            import prepare_private_overlay_frontier as frontier
            if (package in (origin,parent) or not isinstance(report.get('observation_lineage'),dict)
                    or 'guard_cases' in report or report['observation_lineage']!=bind_lineage(parent,origin,run,evidence,root)):
                raise ValueError('observed predecessor provenance or guard proof differs')
            observed_row,original=overlay.load_overlay(origin,run,evidence)
            if original!=context['raw'] or any(observed_row[k]!=v for k,v in identity.items()):
                raise ValueError('observed predecessor full payload or identity differs')
            prior_keys=frontier.exact_overlay_keys(parent,_json(_file(parent,'preparation.json')),observed_row,original)
            if actual_root in prior_keys or prior_keys & context['known'] or len(prior_keys)!=report.get('prior_exact_overlay_keys'):
                raise ValueError('observed seed or emitted rows already registered, or registration union changed')
        observation=_json(evidence)
        process=_json(links.checked(run/'process.json',root))
        links.checked(run/'stderr.log',root)
        for retained in (run/'native-copy.json',origin/'preparation.json',origin/'cpu0.toml'):
            if retained.exists():links.checked(retained,root)
        prefix=overlay.observed_prefix(origin,run)
        if (process.get('status')!='RETURNED' or process.get('exit')!=86
                or observation.get('observation_kind')!='live_frontier_prefix' or observation.get('origin_run')!=str(run)
                or observation.get('frontier_prefix')!=prefix or actual_root!=(prefix['pc'],'thumb' if prefix['thumb'] else 'arm')
                or not all(observation.get(k)==v for k,v in identity.items())):
            raise ValueError('observed frontier/run/prefix identity differs')
        offset=prefix['pc']-context['load'];size=prefix['size'];window=context['raw'][offset:offset+size]
        if (not 8<=size<=256 or offset<0 or len(window)!=size or
                prefix['hashes']!=[overlay.fnv32(window[:4]),overlay.fnv32(window[:8]),overlay.fnv32(window)]):
            raise ValueError('observed prefix differs from exact overlay bytes')
        if report.get('guard_cases'):
            import observed_guard_cases
            prior_meta=_json(_file(parent,'preparation.json'))
            row=dict(identity)
            extra_seeds,proof=observed_guard_cases.certify(parent,prior_meta,row,context['raw'],run,actual_root,
                                                        report['guard_cases']['source_bank'])
            if proof!=report['guard_cases'] or not extra_seeds<=expected or not extra_seeds<=context['known']:
                raise ValueError('supplemental observed guard proof differs')
    if expected!=context['roots']:raise ValueError('typed compiler seeds differ from root report')
    head=context['config'].partition('[[entry_point]]')[0].splitlines()
    if [line for line in head if line.startswith('entry_pc=')]!=[f'entry_pc={min(a for a,_ in expected)}']:
        raise ValueError('CFG entry differs from preparer typed-seed ordering')


def inspect(package,meta,*,private_root=None,max_cases=256,_ancestors=(),_proof_cache=None,legacy_rom=None):
    """Read-only; optional legacy registration binding reads the original ROM."""
    if type(max_cases) is not int or not 1<=max_cases<=256:raise ValueError('finite inline case bound required')
    root=links.checked(private_root or links.region.DEFAULT_ROOT);package=links.checked(package,root)
    if package in _ancestors or len(_ancestors)>=16:raise ValueError('inline batch proof parent cycle/depth')
    if _proof_cache is None:_proof_cache={}
    if package.parent!=root:raise ValueError('direct prepared package required')
    legacy_registration=None
    if legacy_rom is not None:
        import legacy_overlay_registration as compatibility
        meta,legacy_registration=compatibility.registration_view(package,meta,legacy_rom,root)
    image=_file(package,'image0.bin').read_bytes();row=meta['images'][0];load=row['load']
    if type(row.get('cpu',0)) is not int or row.get('cpu',0)!=0 or len(image)!=row['bytes'] or load%4 or not 0x02000000<=load<load+len(image)<=0x02400000:
        raise ValueError('original ARM9 resident image0 required')
    sha=hashlib.sha256(image).hexdigest();resident=dict(cpu=0,source_kind='resident_image0',runtime_start=load,size=len(image),source_sha256=sha)
    contexts=[];skipped=[];incomplete=[];legacy=[]
    def defer(name,identity,error):
        reason=str(error)
        skipped.append(dict(bank=name,reason=reason))
        incomplete.append(dict(bank=name,identity=identity,reason=reason))
    try:contexts.append(dict(_context(package,'authored_cpu0',image,load),identity=resident))
    except (OSError,ValueError,KeyError) as error:defer('authored_cpu0',resident,error)
    for bank in meta.get('extra_banks',[]):
        if type(bank.get('cpu')) is not int or bank.get('cpu')!=0:continue
        name=bank['id'];kind=bank.get('source_kind')
        if kind not in ('resident_initial_image','owned_rom_overlay'):
            skipped.append(dict(bank=name,reason='not_original_resident_or_rooted_overlay'));continue
        if kind=='owned_rom_overlay' and any(k not in bank for k in IDENTITY):
            reason='legacy_overlay_without_complete_table_identity'
            skipped.append(dict(bank=name,reason=reason));legacy.append(dict(bank=name,metadata=bank,reason=reason));continue
        identity=resident if kind=='resident_initial_image' else dict(cpu=0,source_kind=kind,**{k:bank[k] for k in IDENTITY})
        try:
            if not re.fullmatch(r'copy_cpu0_[0-9]+',name):raise ValueError('explicit CPU0 bank identifier required')
            if kind=='resident_initial_image':
                start,size=bank['runtime_start'],bank['size'];offset=start-load
                if (bank.get('source_image')!=0 or bank.get('source_sha256')!=sha or bank.get('source_start')!=start
                        or start%4 or size<=0 or not 0<=offset<=len(image)-size):
                    raise ValueError('unrelocated resident slice identity differs')
                raw=_file(package,name+'.bin').read_bytes()
                if raw!=image[offset:offset+size]:raise ValueError('resident slice bytes differ at original offset')
                contexts.append(dict(_context(package,name,raw,start,bank['entry_count']),identity=resident))
            else:
                positive=bank.get('root_evidence_kind') in ('static_loader_direct_entry','observed_frontier_cfg_entry','inline_switch_case_cfg_entry','reviewed_r2_callback_cfg_entry','static_field_callback_cfg_entry')
                if any(type(bank[k]) is not int or bank[k]<0 for k in IDENTITY if k!='overlay_sha256'):
                    raise ValueError('explicit numeric overlay identity required')
                raw=_file(package,name+'.bin').read_bytes();start=bank['runtime_start']
                if (not 8<=len(raw)<=overlay.MAX_OVERLAY_BYTES or len(raw)!=bank['size'] or hashlib.sha256(raw).hexdigest()!=bank['overlay_sha256']
                        or bank.get('source_start')!=bank['source_rom_offset'] or start%4):
                    raise ValueError('overlay input identity differs')
                if not (0x02000000<=start<start+len(raw)<=0x02400000 or
                        0x01000000<=start<start+len(raw)<=0x02000000 and (start&32767)+len(raw)<=32768):
                    raise ValueError('overlay initialized span is unsupported')
                context=_context(package,name,raw,start,bank['entry_count'],inventory=positive)
                if positive:
                    report=_json(links.checked(bank['evidence'],root))
                    _root_proof(context,bank,report,package,root,image,meta,_ancestors,_proof_cache)
                else:
                    context['roots']=set()
                    skipped.append(dict(bank=name,reason='registration_only_no_positive_cfg_root'))
                contexts.append(dict(context,identity=identity))
        except (OSError,ValueError,KeyError) as error:defer(name,identity,error)
    grouped={}
    for context in contexts:
        token=json.dumps(context['identity'],sort_keys=True)
        group=grouped.setdefault(token,dict(identity=context['identity'],contexts=[],known=set(),cases=set(),sites={},incomplete=[]))
        group['contexts'].append(context);group['known'].update(context['known'])
    for item in incomplete:
        token=json.dumps(item['identity'],sort_keys=True)
        group=grouped.setdefault(token,dict(identity=item['identity'],contexts=[],known=set(),cases=set(),sites={},incomplete=[]))
        group['incomplete'].append(dict(bank=item['bank'],reason=item['reason']))
    for item in legacy:
        # Do not merge a legacy version by address; only flag coverage uncertainty
        # for identities agreeing with every retained overlay coordinate/hash.
        fields=[k for k in IDENTITY if k in item['metadata']]
        for group in grouped.values():
            if (group['identity']['source_kind']=='owned_rom_overlay' and fields
                    and all(group['identity'].get(k)==item['metadata'][k] for k in fields)):
                group['incomplete'].append(dict(bank=item['bank'],reason=item['reason']))
    output=[]
    for group in grouped.values():
        if not any(c['inventory'] for c in group['contexts']) and not group['incomplete']:continue
        for context in group['contexts']:
            if not context['inventory']:continue
            if not context['roots']<=group['known']:
                group['incomplete'].append(dict(bank=context['name'],reason='typed root lacks same-version complete original dispatch'));continue
            cases,sites=collect(context['source'],group['known'],context['raw'],context['load'],max_cases=max_cases)
            group['cases'].update(cases)
            for site in sites:
                key=site['compare'],site['dispatch']
                record=group['sites'].setdefault(key,dict(site,sources=[]))
                record['sources'].append(dict(bank=context['name'],function=site['function'],input_load=context['load'],input_bytes=len(context['raw']),
                    original_image_offset=context['load']-load if group['identity']['source_kind']=='resident_image0' else None))
        novel=sorted(a for a in group['cases'] if (a,'arm') not in group['known'])
        selected=next((c for c in group['contexts'] if c['inventory']),None)
        input_file='image0.bin' if group['identity']['source_kind']=='resident_image0' else selected['name']+'.bin' if selected else None
        certain=not group['incomplete']
        output.append(dict(identity=group['identity'],translation_input=dict(file=input_file,load=group['identity']['runtime_start'],size=group['identity']['size']),banks=[c['name'] for c in group['contexts'] if c['inventory']],
            registration_banks=[c['name'] for c in group['contexts']],
            registered_keys=len(group['known']),switch_sites=list(group['sites'].values()),case_entry_count=len(group['cases']),
            inventory_complete=certain,novelty_known=certain,incomplete_banks=group['incomplete'],
            novel_case_count=len(novel) if certain else None,
            novel_case_roots=[dict(address=a,mode='arm') for a in novel] if certain else None,
            unregistered_in_verified_rows=[dict(address=a,mode='arm') for a in novel]))
    result=dict(schema='ivalice-inline-switch-plan-v1',plan_only=True,groups=output,skipped=skipped,
                identities=len(output),novel_case_entries=sum(g['novel_case_count'] for g in output) if all(g['novelty_known'] for g in output) and not legacy else None,
                known_novel_case_entries=sum(g['novel_case_count'] for g in output if g['novelty_known']),
                novelty_complete=all(g['novelty_known'] for g in output) and not legacy)
    if legacy_registration is not None:
        compatibility.validate_unchanged(package,legacy_registration)
        result['legacy_registration']=legacy_registration
    return result


def main(argv=None):
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package',required=True,type=Path)
    parser.add_argument('--private-root',type=Path)
    parser.add_argument('--max-cases',type=int,default=256)
    parser.add_argument('--legacy-rom',type=Path,help='verify legacy registration identity against this pinned original ROM')
    args=parser.parse_args(argv)
    root=links.checked(args.private_root or links.region.DEFAULT_ROOT);package=links.checked(args.package,root)
    if package.parent!=root:raise ValueError('direct prepared package required')
    print(json.dumps(inspect(package,_json(_file(package,'preparation.json')),private_root=root,
                             max_cases=args.max_cases,legacy_rom=args.legacy_rom),indent=2))


if __name__=='__main__':main()
