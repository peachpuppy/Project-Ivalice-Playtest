"""Compare retained and corrected private certificates; never runs game code."""
import argparse
import json
from pathlib import Path
from arm9_memory_probe import private_paths
from native_probe_paths import native_init_executable
from probe_arm9_translation import digest

def audit(args):
    root=args.saved_root;out=args.out;repo=Path(__file__).resolve().parents[1]
    names={'old_loader':'entry-loader-proof-review-20261102-02/audit-private.json',
        'loader':'following-review-loader-20261102-03/audit-private.json',
        'old_ime':'entry-proof-review-20261102-03/ime-certificate-private.json',
        'ime':'following-review-ime-20261102-03/ime-certificate-private.json',
        'ipc':'following-review-ipc-20261102-03/audit-private.json',
        'route_plan':'arm9-loader-analysis-20261102-02/loader-state-private.json',
        'binding':'native-sync-verification-20261102-03/retained-binding-audit-private.json'}
    paths={k:root/v for k,v in names.items()};private_paths(args.private_root,list(paths.values())+[out])
    if out.exists():raise ValueError('fresh impact report required')
    read=lambda k:json.loads(paths[k].read_text());old=read('old_loader');new=read('loader')
    for role in ('accepted','candidate'):
        if any(new['certificates'][role].get(k)!=v for k,v in old['certificates'][role].items()):
            raise ValueError('existing footprint facts changed')
    old_ime=read('old_ime');new_ime=read('ime')
    for name in ('ime','proof','dominating_writers','helper_effects','final_ime_values'):
        if old_ime[name]!=new_ime[name]:raise ValueError('existing IME facts changed')
    if not read('binding')['retained_execution_bound']:raise ValueError('retained binary not bound to successful result')
    sp=[];entry=read('route_plan')['entry']
    for name in ('loader','ipc','ime'):
        d=read(name)
        if not d['decoder_image_identity_verified']:raise ValueError('decoder identity unverified')
        if digest(repo/'tools/arm9_certificate_inputs.py')!=d['decoder_guard_sha256']:raise ValueError('decoder guard source changed')
        expected=d.get('prefix_source_sha256',d.get('certificate_source_sha256'))
        if digest(repo/'tools/arm9_loader_state.py')!=expected:raise ValueError('SP proof source changed')
        proof=d.get('prefix_proof',d.get('certificates',{}).get('accepted'))
        current=[c for c in proof['call_sp_evidence'] if c['site']<entry]
        if len(current)!=4 or any(not c['sp_preserved'] for c in current):raise ValueError('actual prefix SP preservation incomplete')
        sp.append({'certificate':name,'source_proved_preserving_calls':len(current)})
    binaries={}
    for folder in ('arm9-loader-native-20261102-02','arm9-post-native-20261102-02','ipc-arm9-native-20261102-02'):
        path=root/folder;record=json.loads((path/'result.json').read_text());exe=native_init_executable(path)
        private_paths(args.private_root,[path,exe])
        if not record['native_verified'] or digest(exe)!=record['executable_sha256']:raise ValueError('accepted original artifact changed')
        binaries[folder]=digest(exe)
    out.mkdir(parents=True)
    record={'no_material_effect_found_in_saved_certificates':True,'existing_loader_footprints_identical':True,
        'existing_IME_facts_identical':True,'prefix_SP_source_evidence':sp,'accepted_binary_hashes':binaries,
        'conditional_sync_retained_execution_bound':True,'original_execution_repeated':False,
        'inputs':{k:digest(p) for k,p in paths.items()},'tool_sha256':digest(Path(__file__)),
        'review_scope':'two committed-baseline certificate defects and current retained-binary verification defect; not a new private native validation'}
    (out/'audit-private.json').write_text(json.dumps(record,indent=2)+'\n')
    print(json.dumps({k:record[k] for k in ('no_material_effect_found_in_saved_certificates','existing_loader_footprints_identical','existing_IME_facts_identical','conditional_sync_retained_execution_bound','original_execution_repeated')},indent=2))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','saved-root','out'):p.add_argument('--'+name,type=Path,required=True)
    audit(p.parse_args())
