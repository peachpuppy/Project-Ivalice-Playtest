"""Memory-backed and authored-file regressions; no original data or execution."""
from copy import deepcopy
import json
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import sys
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_native_protocol as preparation
import run_native_protocol as runner
import audit_native_protocol as retained
import prepare_native_delay as shared_preparation
from probe_arm9_translation import digest

def write(path,value):
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_text(json.dumps(value) if isinstance(value,dict) else value)
    return digest(path)

def fixture(root):
    out=root/'experiment';recheck=root/'recheck';source=root/'upstream';checkpoint=root/'checkpoint';bootstrap=root/'bootstrap';banks=out/'banks'
    pub={n:digest(preparation.REPO/n) for n in preparation.PUBLIC_NATIVE}
    oldpub=dict(pub);oldrefs={};inventory={}
    for n in retained.ADMISSION_ONLY:
        h=write(out/'sealed-public-sources'/n,'# authored historical admission version\n')
        oldrefs[n]=h;inventory[n]=h
        if n in oldpub:oldpub[n]=h
    write(out/'sealed-public-sources/source-preservation-private.json',inventory)
    inputs={}
    for n in ('native_arm9_init.c','native_arm9_init_dispatch.c','probe_config.h','abi_globals.inc'):
        p=bootstrap/n;inputs[str(p)]=write(p,'/* authored bootstrap placeholder */\n')
    for n in ('native_sync_cases.c','bootstrap_namespace.h'):
        p=checkpoint/n;inputs[str(p)]=write(p,'/* authored case placeholder */\n')
    header=source/'recompiler/armv4t/runtime_arm.h';headers={str(header):write(header,'/* authored external ABI placeholder */\n')}
    provenance={'schema':1,'roots':['tools/prepare_native_protocol.py']}
    old={'public_sources':oldpub,'reference_sources':oldrefs,'reference_provenance':provenance,'inputs':deepcopy(inputs),'bounds':{},'setup_reports':[],'protocol_reports':[],'checkpoint':str(checkpoint)}
    current=dict(old,public_sources=pub,reference_sources={n:digest(preparation.REPO/n) for n in oldrefs})
    write(recheck/'expectations-private.json',current)
    files={'expectations-private.json':write(out/'expectations-private.json',old)}
    for n in ('native_delay_cases.c','native_protocol_cases.c','bootstrap_namespace.h'):
        files[n]=write(out/n,'/* authored case placeholder */\n')
    specs=[{'name':'sample_cpu%d'%c,'cpu':c} for c in (0,1)];bankfiles={}
    for spec in specs:
        for suffix in ('.c','_dispatch.c','_identity.c','.bin','.toml'):
            n=spec['name']+suffix;bankfiles[n]=write(banks/n,'authored bank placeholder\n')
    plan={'banks':specs,'files':bankfiles,'expectations_sha256':files['expectations-private.json']}
    files['banks-plan-private.json']=write(out/'banks-plan-private.json',plan)
    manifest={'schema':1,'bootstrap':str(bootstrap),'banks':str(banks),'bank_specs':specs,'checkpoint':str(checkpoint),
        'legacy_cases':str(checkpoint/'native_sync_cases.c'),'public_sources':oldpub,'reference_sources':oldrefs,
        'reference_provenance':provenance,'inputs':inputs,'upstream_headers':headers,'files':files,'bank_files':bankfiles,'bounds':{}}
    path=out/'native-protocol-experiment-private.json';mh=write(path,manifest)
    checked={str((preparation.REPO/n).resolve()):h for table in (oldpub,oldrefs) for n,h in table.items()}
    checked.update({str(out/n):h for n,h in files.items()});checked.update({str(banks/n):h for n,h in bankfiles.items()})
    checked.update(inputs);checked.update(headers);checked[str(path)]=mh
    exe=out/'cmake-build/Release/native_protocol_test.exe';eh=write(exe,'authored executable identity only; never run\n');checked[str(exe)]=eh
    inc=out/'cmake-build/authored-cpu-authored/abi_globals.inc';checked[str(inc)]=write(inc,'/* authored generated ABI */\n')
    seal={'checked':checked,'manifest_sha256':mh,'original_execution':True}
    result=dict(deepcopy(seal),native_verified=True,executable_sha256=eh,exit_code=0,timed_out=False,inputs_unchanged=True)
    write(out/'execution-seal-private.json',seal);write(out/'execution-result-private.json',result)
    write(out/'native-execution-private.log','NATIVE_PROTOCOL_CASE_PASS x\n'*12+'NATIVE_DELAY_CASE_PASS x\n'*2+'NATIVE_PROTOCOL_PASS conditional_schedules=12\n')
    return SimpleNamespace(private_root=root,experiment=out,recheck=recheck,out=root/'audit-output',source=source),seal,result,manifest,exe

class ProtocolReviewTests(unittest.TestCase):
    def run_audit(self,args):
        # Isolate retained-artifact verification from semantic reference replay.
        with patch.object(retained,'verify_protocol_record'),patch('builtins.print'):retained.audit(args)
    def test_real_audit_accepts_complete_authored_identity_graph(self):
        with TemporaryDirectory() as d:
            args,*_=fixture(Path(d));self.run_audit(args)
            self.assertTrue(json.loads((args.out/'retained-audit-private.json').read_text())['retained_native_verified'])
    def test_conflicting_result_executable_hash_rejects(self):
        with TemporaryDirectory() as d:
            args,seal,result,manifest,exe=fixture(Path(d));result['executable_sha256']='0'*64
            write(args.experiment/'execution-result-private.json',result)
            with self.assertRaises(ValueError):self.run_audit(args)
    def test_deleted_executable_entries_cannot_hide_replacement(self):
        with TemporaryDirectory() as d:
            args,seal,result,manifest,exe=fixture(Path(d))
            del seal['checked'][str(exe)];del result['checked'][str(exe)];write(exe,'changed authored executable\n')
            write(args.experiment/'execution-seal-private.json',seal);write(args.experiment/'execution-result-private.json',result)
            with self.assertRaises(ValueError):self.run_audit(args)
    def test_each_declared_case_bank_input_and_manifest_entry_is_mandatory(self):
        for category in ('case','bank','input','manifest','abi'):
            with self.subTest(category=category),TemporaryDirectory() as d:
                args,seal,result,m,exe=fixture(Path(d))
                p={'case':args.experiment/'native_protocol_cases.c','bank':Path(m['banks'])/'sample_cpu0.c',
                    'input':Path(m['legacy_cases']),'manifest':args.experiment/'native-protocol-experiment-private.json',
                    'abi':args.experiment/'cmake-build/authored-cpu-authored/abi_globals.inc'}[category]
                del seal['checked'][str(p)];del result['checked'][str(p)]
                write(args.experiment/'execution-seal-private.json',seal);write(args.experiment/'execution-result-private.json',result)
                with self.assertRaises(ValueError):self.run_audit(args)
    def test_second_retained_executable_rejects(self):
        with TemporaryDirectory() as d:
            args,*_=fixture(Path(d));write(args.experiment/'cmake-build/native_protocol_test','second authored binary')
            with self.assertRaises(ValueError):self.run_audit(args)
    def fake_resolver(self,bad,target):
        original=Path.resolve
        return lambda p,*a,**kw: target if str(p)==str(bad) else original(p,*a,**kw)
    def test_preparer_rejects_individual_derived_image_before_hash(self):
        with TemporaryDirectory() as d:
            root=Path(d);args=SimpleNamespace(private_root=root,saved_root=root/'saved',checkpoint=root/'checkpoint',proposal=root/'proposal.json',out=root/'out')
            bad=args.saved_root/'linked-image.bin'
            with patch.object(preparation,'stable'),patch.object(preparation,'NAMES',{'meta':'linked-image.bin'}),\
                 patch.object(Path,'resolve',autospec=True,side_effect=self.fake_resolver(bad,preparation.REPO/'README.md')),\
                 patch.object(Path,'read_text',return_value='{"inputs":{}}'),\
                 patch.object(preparation,'digest',side_effect=AssertionError('private data hashed before child scope validation')):
                with self.assertRaises((ValueError,RuntimeError)):preparation.expectations(args)
    def test_preparer_rejects_historical_expectations_child_before_read(self):
        with TemporaryDirectory() as d:
            root=Path(d);args=SimpleNamespace(private_root=root,saved_root=root/'saved',checkpoint=root/'checkpoint',proposal=root/'proposal.json',out=root/'out')
            bad=args.saved_root/'native-delay-20261102-01/expectations-private.json'
            def read(p,*a,**kw):
                if p==bad:raise AssertionError('historical child read before validation')
                return '{"inputs":{}}'
            with patch.object(preparation,'stable'),patch.object(Path,'resolve',autospec=True,side_effect=self.fake_resolver(bad,preparation.REPO/'README.md')),\
                 patch.object(Path,'read_text',autospec=True,side_effect=read):
                with self.assertRaises((ValueError,RuntimeError)):preparation.expectations(args)
    def test_each_historical_seal_and_result_child_rejects_before_read(self):
        for location in ('native-delay-20261102-01','checkpoint'):
            for suffix in ('seal','result'):
                with self.subTest(location=location,suffix=suffix),TemporaryDirectory() as d:
                    root=Path(d);args=SimpleNamespace(private_root=root,saved_root=root/'saved',checkpoint=root/'checkpoint',proposal=root/'proposal.json',out=root/'out')
                    directory=args.checkpoint if location=='checkpoint' else args.saved_root/location
                    bad=directory/('execution-%s-private.json'%suffix)
                    def read(p,*a,**kw):
                        if p==bad:raise AssertionError('historical child read before validation')
                        return json.dumps({'inputs':{},'native_verified':True,'checked':{}})
                    with patch.object(preparation,'stable'),patch.object(preparation,'NAMES',{'meta':'meta.json'}),\
                         patch.object(Path,'resolve',autospec=True,side_effect=self.fake_resolver(bad,preparation.REPO/'README.md')),\
                         patch.object(Path,'read_text',autospec=True,side_effect=read),patch.object(shared_preparation,'digest',return_value='0'*64):
                        with self.assertRaises((ValueError,RuntimeError)):preparation.expectations(args)
    def test_shared_bank_and_case_metadata_children_validate_at_actual_entry(self):
        for stage,name in ((preparation.prepare_banks,'expectations-private.json'),(preparation.prepare_cases,'banks-plan-private.json')):
            with self.subTest(name=name),TemporaryDirectory() as d:
                root=Path(d);args=SimpleNamespace(private_root=root,out=root/'out',saved_root=root/'saved',checkpoint=root/'checkpoint')
                bad=args.out/name
                def read(p,*a,**kw):
                    if p==bad:raise AssertionError('generated metadata read before validation')
                    return '{}'
                with patch.object(Path,'resolve',autospec=True,side_effect=self.fake_resolver(bad,preparation.REPO/'README.md')),patch.object(Path,'read_text',autospec=True,side_effect=read):
                    with self.assertRaises((ValueError,RuntimeError)):stage(args,reference_verifier=lambda *a:None)
    def test_reference_checkpoint_children_validate_before_constructor_reads(self):
        with TemporaryDirectory() as d:
            root=Path(d);args=SimpleNamespace(protocol_private_root=root,checkpoint=root/'checkpoint');bad=args.checkpoint/'case0-final-state.bin'
            with patch.object(Path,'resolve',autospec=True,side_effect=self.fake_resolver(bad,preparation.REPO/'README.md')),patch.object(Path,'read_bytes',side_effect=AssertionError('unvalidated reference read')):
                with self.assertRaises((ValueError,RuntimeError)):preparation.SourceBoundReference(args,0)
    def test_runner_manifest_child_rejects_before_json_read(self):
        with TemporaryDirectory() as d:
            root=Path(d);args=SimpleNamespace(private_root=root,experiment=root/'experiment');bad=args.experiment/'native-protocol-experiment-private.json'
            with patch.object(Path,'resolve',autospec=True,side_effect=self.fake_resolver(bad,preparation.REPO/'README.md')),patch.object(Path,'read_text',side_effect=AssertionError('unvalidated manifest read')):
                with self.assertRaises((ValueError,RuntimeError)):runner.verify(args)
    def test_retained_private_symlink_cannot_be_reclassified_as_public(self):
        with TemporaryDirectory() as d:
            root=Path(d);bad=root/'linked-evidence.bin'
            with patch.object(Path,'resolve',autospec=True,side_effect=self.fake_resolver(bad,preparation.REPO/'README.md')),patch.object(retained,'digest',side_effect=AssertionError('private escape read as public')):
                with self.assertRaises((ValueError,RuntimeError)):retained.version_path(bad,'0'*64,root,root/'source',root/'archive',set())
    def test_executable_and_generated_include_children_validate_before_use(self):
        with TemporaryDirectory() as d:
            root=Path(d);out=root/'out';bad=out/'cmake-build/Release/native_protocol_test.exe'
            with patch.object(Path,'resolve',autospec=True,side_effect=self.fake_resolver(bad,preparation.REPO/'README.md')),patch.object(Path,'is_file',side_effect=AssertionError('unvalidated executable child')):
                with self.assertRaises((ValueError,RuntimeError)):runner.retained_executable(out,root)
            folder=out/'cmake-build/authored-cpu-sample';bad=folder/'abi_globals.inc'
            with patch.object(Path,'iterdir',return_value=iter([folder])),patch.object(Path,'resolve',autospec=True,side_effect=self.fake_resolver(bad,preparation.REPO/'README.md')),patch.object(Path,'is_file',side_effect=AssertionError('unvalidated ABI child')):
                with self.assertRaises((ValueError,RuntimeError)):runner.bridge_include(out,root)
    def test_missing_manifest_compiled_artifact_declaration_rejects(self):
        for category in ('bank','case','bootstrap','legacy','header'):
            with self.subTest(category=category),TemporaryDirectory() as d:
                args,seal,result,m,exe=fixture(Path(d))
                if category=='bank':del m['bank_files']['sample_cpu0.c']
                elif category=='case':del m['files']['native_protocol_cases.c']
                elif category=='bootstrap':del m['inputs'][str(Path(m['bootstrap'])/'native_arm9_init.c')]
                elif category=='legacy':del m['inputs'][m['legacy_cases']]
                else:del m['upstream_headers'][str(args.source/'recompiler/armv4t/runtime_arm.h')]
                with self.assertRaises(ValueError):runner.artifact_requirements(args.experiment,m,args.private_root,args.source)
    def test_coherently_rehashed_plan_still_requires_correct_relationships(self):
        with TemporaryDirectory() as d:
            args,seal,result,m,exe=fixture(Path(d));p=args.experiment/'banks-plan-private.json';plan=json.loads(p.read_text());plan['banks'][0]['cpu']=1
            ph=write(p,plan);m['files'][p.name]=ph;mh=write(args.experiment/'native-protocol-experiment-private.json',m)
            for record in (seal,result):
                record['checked'][str(p)]=ph;record['checked'][str(args.experiment/'native-protocol-experiment-private.json')]=mh;record['manifest_sha256']=mh
            write(args.experiment/'execution-seal-private.json',seal);write(args.experiment/'execution-result-private.json',result)
            with self.assertRaisesRegex(ValueError,'relationship'):self.run_audit(args)

if __name__=='__main__':unittest.main()
