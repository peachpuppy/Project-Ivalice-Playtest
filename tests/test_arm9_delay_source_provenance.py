"""Real preparation/verification entry points, authored files and memory changes."""
from contextlib import redirect_stdout,nullcontext
import hashlib
import importlib
import io
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_native_delay as preparer
import run_native_delay as runner
import reference_source_guard as guard

REPO=Path(__file__).resolve().parents[1]
OLD_REFERENCES=['tools/native_delay_reference.py','tools/inspect_following_sync.py',
 'tools/arm9_init_reference.py','tools/arm7_admission_rules.py','tools/sync_delay_contract.py','tools/native_arm_admission.py']

def write(path,value):
    path.parent.mkdir(parents=True,exist_ok=True)
    if isinstance(value,bytes):path.write_bytes(value)
    else:path.write_text(json.dumps(value))

def verifier_fixture(root,references=None,provenance=None):
    out=root/'experiment';checkpoint=root/'checkpoint';banks=out/'banks'
    write(checkpoint/'execution-result-private.json',{'native_verified':True,'executable_sha256':hashlib.sha256(b'old authored dummy').hexdigest()})
    write(checkpoint/'cmake-build/Release/native_sync_test.exe',b'old authored dummy')
    write(out/'cmake-build/Release/native_delay_test.exe',b'fresh authored dummy, never executed')
    (out/'cmake-build/CMakeCache.txt').write_text('IVALICE_PRIVATE_SYNC_DIR:PATH=\nIVALICE_PRIVATE_DELAY_DIR:PATH='+out.as_posix()+'\n')
    refs=references if references is not None else {n:preparer.digest(REPO/n) for n in OLD_REFERENCES}
    record={'reference_sources':refs}
    if provenance is not None:record['reference_provenance']=provenance
    write(out/'expectations-private.json',record)
    manifest=dict(record,public_sources={},files={'expectations-private.json':preparer.digest(out/'expectations-private.json')},
        inputs={},bank_files={},banks=str(banks),checkpoint=str(checkpoint))
    banks.mkdir();write(out/'native-delay-experiment-private.json',manifest)
    return SimpleNamespace(experiment=out,private_root=root,run=False)

def preparation_fixture(root):
    saved=root/'saved';checkpoint=root/'checkpoint';arm7=b'authored ARM7 dummy';arm9=b'authored ARM9 dummy'
    values={k:{} for k in preparer.NAMES}
    values.update(arm7=arm7,arm9=arm9,
        meta={'image_sha256':hashlib.sha256(arm7).hexdigest(),'image_base':0,'image_size':len(arm7)},
        prov={'source_image_sha256':hashlib.sha256(arm7).hexdigest(),'second_audit':[]},
        peer={'reports':[{},{}]},order={'reports':[{'case':c,'order':'baseline-before-peer'} for c in (0,1)]},
        accepted={'cases':[{},{}]},proposal={'inputs':{},'public_sources':{n:preparer.digest(REPO/n) for n in
          ['runtime/ivalice_native_context.c','runtime/ivalice_native_context.h','runtime/ivalice_native_arm_bridge.c',
           'runtime/ivalice_native_arm_bridge.h','runtime/ivalice_native_schedule.c']},
           'profile':{'pc':0x1000,'site_sha256':'a'*64,'max_ticks':4},
           'proposed_schedules':{'logical_turn_and_time_limit':100}})
    for name,path in preparer.NAMES.items():write(saved/path,values[name])
    write(saved/'following-sync-analysis-20261102-05/bank-evidence-private.json',{})
    write(checkpoint/'execution-seal-private.json',{'checked':{}})
    write(checkpoint/'execution-result-private.json',{'native_verified':True,'checked':{}})
    return SimpleNamespace(private_root=root,saved_root=saved,checkpoint=checkpoint,out=root/'fresh-output')

class DelaySourceEntryRegressions(unittest.TestCase):
    def test_both_omitted_semantic_versions_reject_in_actual_verifier(self):
        for name in ('tools/arm9_pair_reference.py','tools/ipc_reference.py'):
            with self.subTest(source=name),tempfile.TemporaryDirectory() as d:
                args=verifier_fixture(Path(d));original=runner.scoped_digest
                def changed(path,sha,*rest):
                    if Path(path)==REPO/name:raise ValueError('authored changed semantic source')
                    return original(path,sha,*rest)
                with patch.object(runner,'scoped_digest',side_effect=changed),patch.object(runner.subprocess,'run',side_effect=AssertionError('never execute')):
                    with self.assertRaises(ValueError):runner.verify(args)

    def test_preparation_time_source_change_cannot_be_credited_afterward(self):
        with tempfile.TemporaryDirectory() as d:
            args=preparation_fixture(Path(d));changed=[False];target=REPO/'tools/arm9_init_reference.py';original=preparer.digest
            def digest(path):return '0'*64 if changed[0] and Path(path)==target else original(path)
            def evaluate(*unused):changed[0]=True;return {}
            try:guard=importlib.import_module('reference_source_guard')
            except ImportError:guard=None
            if guard:
                read=guard.read_source
                def source(path):return read(path)+(b'\n# authored concurrent change\n' if changed[0] and Path(path)==target else b'')
                context=patch.object(guard,'read_source',side_effect=source)
            else:context=nullcontext()
            with context,patch.object(preparer,'digest',side_effect=digest),patch.object(preparer,'copied_word_sources',return_value=({},{})),\
                 patch.object(preparer,'SourceBoundReference',return_value=SimpleNamespace(trace=[])),patch.object(preparer,'run',side_effect=evaluate),redirect_stdout(io.StringIO()):
                with self.assertRaises(ValueError):preparer.expectations(args)
            self.assertFalse(args.out.exists(),'failed reference must not publish frozen expectations')

    def test_complete_actual_verifier_binds_both_semantic_files(self):
        with tempfile.TemporaryDirectory() as d:
            snapshot=guard.capture(REPO);args=verifier_fixture(Path(d),snapshot['sources'],guard.provenance(snapshot))
            with patch.object(runner.subprocess,'run',side_effect=AssertionError('never execute')):
                _,checked,_=runner.verify(args)
            for n in ('tools/arm9_pair_reference.py','tools/ipc_reference.py','tools/arm9_copy_reference.py'):
                self.assertEqual(checked[str((REPO/n).resolve())],snapshot['sources'][n])

    def test_each_changed_semantic_file_rejects_with_complete_inventory(self):
        for name in ('tools/arm9_pair_reference.py','tools/ipc_reference.py'):
            with self.subTest(source=name),tempfile.TemporaryDirectory() as d:
                snapshot=guard.capture(REPO);args=verifier_fixture(Path(d),snapshot['sources'],guard.provenance(snapshot));read=guard.read_source
                def source(path):return read(path)+(b'\n# authored version change\n' if Path(path)==REPO/name else b'')
                with patch.object(guard,'read_source',side_effect=source),patch.object(runner.subprocess,'run',side_effect=AssertionError('never execute')):
                    with self.assertRaisesRegex(ValueError,'changed'):runner.verify(args)

    def test_changed_loaded_source_rejects_before_evaluation(self):
        with tempfile.TemporaryDirectory() as d:
            args=preparation_fixture(Path(d));read=guard.read_source
            def source(path):return read(path)+(b'\n# authored change before entry\n' if Path(path)==REPO/'tools/ipc_reference.py' else b'')
            with patch.object(guard,'read_source',side_effect=source),patch.object(preparer,'run') as evaluate:
                with self.assertRaisesRegex(ValueError,'changed'):preparer.expectations(args)
                evaluate.assert_not_called()
            self.assertFalse(args.out.exists())

    def test_both_missing_files_change_during_preparation_reject(self):
        for name in ('tools/arm9_pair_reference.py','tools/ipc_reference.py'):
            with self.subTest(source=name),tempfile.TemporaryDirectory() as d:
                args=preparation_fixture(Path(d));changed=[False];read=guard.read_source
                def source(path):return read(path)+(b'\n# authored change during calculation\n' if changed[0] and Path(path)==REPO/name else b'')
                def evaluate(*unused):changed[0]=True;return {}
                with patch.object(guard,'read_source',side_effect=source),patch.object(preparer,'copied_word_sources',return_value=({},{})),\
                     patch.object(preparer,'SourceBoundReference',return_value=SimpleNamespace(trace=[])),patch.object(preparer,'run',side_effect=evaluate),redirect_stdout(io.StringIO()):
                    with self.assertRaisesRegex(ValueError,'changed'):preparer.expectations(args)
                self.assertFalse(args.out.exists())

    def test_positive_preparation_records_exact_before_and_after_closure(self):
        with tempfile.TemporaryDirectory() as d:
            args=preparation_fixture(Path(d));before=guard.capture(REPO)
            with patch.object(preparer,'copied_word_sources',return_value=({},{})),patch.object(preparer,'SourceBoundReference',return_value=SimpleNamespace(trace=[])),\
                 patch.object(preparer,'run',return_value={}),redirect_stdout(io.StringIO()):
                preparer.expectations(args)
            frozen=json.loads((args.out/'expectations-private.json').read_text())
            self.assertEqual(frozen['reference_sources'],before['sources'])
            self.assertEqual(guard.verify_record(REPO,frozen),before)
            self.assertIn(str(args.saved_root/preparer.NAMES['bankfacts']),frozen['inputs'])

    def test_bank_and_case_stages_reject_legacy_inventory_before_generation(self):
        for stage in (preparer.prepare_banks,preparer.prepare_cases):
            with self.subTest(stage=stage.__name__),tempfile.TemporaryDirectory() as d:
                root=Path(d);args=SimpleNamespace(out=root/'out',saved_root=root/'saved',checkpoint=root/'checkpoint',private_root=root)
                write(args.out/'expectations-private.json',{'reference_sources':{}});write(args.out/'banks-plan-private.json',{})
                with patch.object(preparer.subprocess,'run',side_effect=AssertionError('no generation')):
                    with self.assertRaisesRegex(ValueError,'incomplete'):stage(args)
                self.assertFalse((args.out/'banks').exists());self.assertFalse((args.out/'native_delay_cases.c').exists())

    def test_manifest_cannot_relabel_legacy_expectation_source_identity(self):
        with tempfile.TemporaryDirectory() as d:
            snapshot=guard.capture(REPO);args=verifier_fixture(Path(d),snapshot['sources'],guard.provenance(snapshot))
            path=args.experiment/'expectations-private.json';old=json.loads(path.read_text());old['reference_sources'].pop('tools/ipc_reference.py');write(path,old)
            manifest_path=args.experiment/'native-delay-experiment-private.json';manifest=json.loads(manifest_path.read_text());manifest['files']['expectations-private.json']=preparer.digest(path);write(manifest_path,manifest)
            with self.assertRaisesRegex(ValueError,'disagree'):runner.verify(args)

    def test_expectation_scope_is_checked_before_read_or_digest(self):
        with tempfile.TemporaryDirectory() as d:
            snapshot=guard.capture(REPO);args=verifier_fixture(Path(d),snapshot['sources'],guard.provenance(snapshot))
            target=args.experiment/'expectations-private.json';scope=runner.private_paths;digest=runner.digest
            def check(root,paths):
                if target.resolve() in [Path(p).resolve() for p in paths]:raise ValueError('authored scope refusal')
                return scope(root,paths)
            def read(path):
                if Path(path)==target:raise AssertionError('expectation read before scope check')
                return digest(path)
            with patch.object(runner,'private_paths',side_effect=check),patch.object(runner,'digest',side_effect=read):
                with self.assertRaisesRegex(ValueError,'scope refusal'):runner.verify(args)

class ReferenceClosureTests(unittest.TestCase):
    def fixture(self,root):
        files={'prepare_native_delay.py':'from arm9_init_reference import evaluate\nimport ipc_reference\n',
          'arm9_init_reference.py':'from arm9_pair_reference import operand\n',
          'arm9_pair_reference.py':'def operand(): return 7\n','ipc_reference.py':'VALUE=11\n'}
        for name,text in files.items():write(root/'tools'/name,text.encode())
    def test_transitive_graph_and_changed_dependency_reject(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d);self.fixture(root);snapshot=guard.capture(root)
            self.assertEqual(len(snapshot['sources']),4)
            write(root/'tools/arm9_pair_reference.py',b'def operand(): return 9\n')
            with self.assertRaisesRegex(ValueError,'changed'):guard.verify_snapshot(root,snapshot)
    def test_added_import_and_dynamic_or_relative_load_fail_closed(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d);self.fixture(root);snapshot=guard.capture(root)
            write(root/'tools/new_helper.py',b'VALUE=13\n');write(root/'tools/ipc_reference.py',b'import new_helper\n')
            with self.assertRaisesRegex(ValueError,'changed'):guard.verify_snapshot(root,snapshot)
            for code in (b'__import__("helper")\n',b'import importlib\n',b'from .helper import value\n'):
                write(root/'tools/ipc_reference.py',code)
                with self.assertRaises(ValueError):guard.capture(root)
            write(root/'tools/package/__init__.py',b'from . import child\n');write(root/'tools/package/child.py',b'VALUE=3\n')
            write(root/'tools/ipc_reference.py',b'import package.child\n')
            with self.assertRaisesRegex(ValueError,'package'):guard.capture(root)

if __name__=='__main__':unittest.main()
