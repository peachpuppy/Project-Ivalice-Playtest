"""Exercise the real verifier using dummy, never-executed artifact bytes."""
from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import run_native_sync as runner
from probe_arm9_translation import digest

def fixture(root):
    out=root/'experiment';banks=root/'banks';bootstrap=root/'producer'
    for p in (out,banks,bootstrap):p.mkdir()
    for k,name in runner.NAMES.items():
        p=root/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text('{}')
    (root/runner.NAMES['peer']).write_text(json.dumps({'sources':{}}))
    repo=Path(__file__).resolve().parents[1]
    (root/runner.NAMES['order']).write_text(json.dumps({'tool_sha256':digest(repo/'tools/audit_native_sync_order.py')}))
    (banks/'native-sync-plan-private.json').write_text(json.dumps({'banks':[]}))
    retained=root/'entry-native-evidence-review-20261102-04/ipc';retained.mkdir(parents=True)
    for name in ('abi_globals.inc','init_cases.inc','ipc_expected.inc','loader_expected.inc','probe_config.h'):
        for folder in (retained,bootstrap):(folder/name).write_text('authored fixture only')
    for folder in (retained,bootstrap):(folder/'loader-reference-private.json').write_text(json.dumps({'cases':[]}))
    producer=bootstrap/'cmake-build/Release/native_init_test.exe';producer.parent.mkdir(parents=True);producer.write_bytes(b'authored producer placeholder, never executed')
    (bootstrap/'result.json').write_text(json.dumps({'native_verified':True,'interpreter_linked':False,'executable_sha256':digest(producer)}))
    exe=out/'cmake-build/Release/native_sync_test.exe';exe.parent.mkdir(parents=True);exe.write_bytes(b'authored consumer placeholder, never executed')
    source=out/'native_sync_cases.c';source.write_text('authored uncompiled input')
    manifest={'banks':str(banks),'bootstrap':str(bootstrap),'public_sources':{},
        'files':{source.name:digest(source)},'bank_files':{'native-sync-plan-private.json':digest(banks/'native-sync-plan-private.json')},
        'inputs':{k:digest(root/v) for k,v in runner.NAMES.items()}}
    m=out/'native-sync-experiment-private.json';m.write_text(json.dumps(manifest))
    seal={'checked':{str(exe):digest(exe),str(source):digest(source)},'experiment_manifest_sha256':digest(m)}
    (out/'execution-seal-private.json').write_text(json.dumps(seal))
    (out/'execution-result-private.json').write_text(json.dumps(dict(seal,native_verified=True,executable_sha256=digest(exe))))
    return SimpleNamespace(experiment=out,private_root=root,saved_root=root,run=False,verification_report=None),exe,source,m

class RetainedBindingTests(unittest.TestCase):
    def invoke(self,args):
        with patch.object(runner.subprocess,'run',side_effect=AssertionError('must never execute')),redirect_stdout(io.StringIO()):runner.run(args)
    def test_unchanged_dummy_history_can_be_verified_without_execution(self):
        with tempfile.TemporaryDirectory() as t:
            args,*_=fixture(Path(t));self.invoke(args)
    def test_changed_binary_rejected_by_real_verification_entry(self):
        with tempfile.TemporaryDirectory() as t:
            args,exe,*_=fixture(Path(t));exe.write_bytes(b'never executed replacement')
            with self.assertRaisesRegex(ValueError,'execution|retained|sealed'):self.invoke(args)
    def test_changed_compilation_inputs_cannot_be_resealed_over_old_success(self):
        with tempfile.TemporaryDirectory() as t:
            args,exe,source,m=fixture(Path(t));source.write_text('different authored compilation input')
            data=json.loads(m.read_text());data['files'][source.name]=digest(source);m.write_text(json.dumps(data))
            with self.assertRaisesRegex(ValueError,'execution|retained|sealed'):self.invoke(args)
    def test_result_and_execution_seal_must_agree(self):
        with tempfile.TemporaryDirectory() as t:
            args,exe,*_=fixture(Path(t));p=args.experiment/'execution-result-private.json';data=json.loads(p.read_text());data['executable_sha256']='0'*64;p.write_text(json.dumps(data))
            with self.assertRaisesRegex(ValueError,'execution|retained|sealed'):self.invoke(args)
    def test_missing_execution_seal_rejects(self):
        with tempfile.TemporaryDirectory() as t:
            args,*_=fixture(Path(t));(args.experiment/'execution-seal-private.json').unlink()
            with self.assertRaisesRegex(ValueError,'seal missing'):self.invoke(args)
    def test_missing_result_cannot_reseal_an_orphaned_attempt(self):
        with tempfile.TemporaryDirectory() as t:
            args,*_=fixture(Path(t));(args.experiment/'execution-result-private.json').unlink()
            with self.assertRaisesRegex(ValueError,'result missing'):self.invoke(args)
    def test_ambiguous_native_artifacts_reject(self):
        with tempfile.TemporaryDirectory() as t:
            args,*_=fixture(Path(t));(args.experiment/'cmake-build/native_sync_test').write_bytes(b'other unexecuted placeholder')
            with self.assertRaisesRegex(ValueError,'one compiled'):self.invoke(args)
    def test_empty_checked_identities_cannot_prove_a_success(self):
        with tempfile.TemporaryDirectory() as t:
            args,*_=fixture(Path(t))
            for name in ('execution-result-private.json','execution-seal-private.json'):
                p=args.experiment/name;d=json.loads(p.read_text());d['checked']={};p.write_text(json.dumps(d))
            with self.assertRaisesRegex(ValueError,'seal disagree'):self.invoke(args)

if __name__=='__main__':unittest.main()
