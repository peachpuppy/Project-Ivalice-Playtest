"""Metadata-only verification/admission freeze. No --run or process launcher."""
import argparse
from pathlib import Path
import json
import os
import prepare_native_result_classification as preparation


def admission(checked, manifest_hash, executable, gate='disabled',control=None):
    preparation.attempt_control.prefix(control)
    return {'schema':1,'profile':preparation.PROFILE,'scope':preparation.SCOPE,
        'checked':checked,'manifest_sha256':manifest_hash,'executable':str(executable),
        'run_gate':gate,'run_permission':'OFF','original_execution':False,'live_gate':'UNSATISFIED',
        'attempt':'NOT_STARTED','original_run_authorized':False,'attempt_control':control}


def bound_control(out,manifest_hash):
    raw=(out/preparation.MANIFEST).read_bytes()
    if preparation.sha(raw)!=manifest_hash:raise ValueError('manifest changed before control binding')
    control=preparation.strict_json(raw)['attempt_control']
    preparation.attempt_control.prefix(control)
    return control


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('private-root','source','experiment'):parser.add_argument('--'+name,type=Path,required=True)
    parser.add_argument('--freeze-admission',action='store_true')
    parser.add_argument('--entry-gate',choices=('disabled','guarded'),default='disabled')
    args=parser.parse_args()
    out=preparation.inherited.prepared.private_path(args.private_root,args.experiment)
    if any(os.path.lexists(out/n) for n in ('execution-seal-private.json','execution-result-private.json','native-execution-private.log')):
        raise ValueError('attempt evidence is immutable; this tool cannot resume/retry a process')
    exe,checked,manifest_hash,_=preparation.verify(args)
    control=bound_control(out,manifest_hash)
    if preparation.attempt_control.inspect(out,control)[0]!='UNUSED':raise ValueError('consumed control cannot freeze new authority')
    expected=admission(checked,manifest_hash,exe,args.entry_gate,control);path=out/'admission-frozen-private.json'
    if args.freeze_admission:
        preparation.write_json(path,expected)
    elif path.exists() and not preparation.same(preparation.strict_json(path.read_bytes()),expected):
        raise ValueError('frozen NOTRUN admission differs')
    print(json.dumps({'metadata_verified':True,'admission_frozen':path.exists(),
        'admission_sha256':preparation.sha(path.read_bytes()) if path.exists() else None,
        'identities':len(checked),'entry_gate':args.entry_gate,'run_permission':'OFF','original_execution':False,'live_gate':'UNSATISFIED'}))


if __name__=='__main__':main()
