"""Authored admission and runner controls; never imports private inputs."""
from copy import deepcopy
from pathlib import Path
import sys
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from prepare_native_protocol import validate_reports,projection,seals,verify_protocol_record,REPO
from run_native_protocol import successful
import prepare_native_protocol as preparation
from audit_native_protocol import version_path
from tempfile import TemporaryDirectory

class NativeProtocolTests(unittest.TestCase):
    def reports(self):
        return [{'case':c,'first':f,'quantum':q,'complete':True,'protocol_returns':[True,True],
            'output_count':[7,7],'requests':[{'input':4} for _ in range(8)],'retired':[[0,4096]]*2000,
            'time':2300,'events':[[6,0,4096,8192,3,0]]*300,'ipc':{'events':350,'event_limit':512},
            'cpu':[{'flags':0xdf},{'flags':0xdf}]} for c in (0,1) for f in (0,1) for q in (1,2,4)]
    def test_exact_matrix_and_finite_approved_bounds(self):
        validate_reports(self.reports(),[110,110],8,32)
    def test_missing_and_duplicate_case_fail(self):
        r=self.reports()
        with self.assertRaises(ValueError):validate_reports(r[:-1],[110,110],8,32)
        r[-1]=deepcopy(r[0])
        with self.assertRaises(ValueError):validate_reports(r,[110,110],8,32)
    def test_resource_and_service_overflow_fail(self):
        for key,value in (('time',4097),('output_count',[7,8]),('protocol_returns',[True,False]),('requests',[{'input':4}]*9),('ipc',{'events':513,'event_limit':512})):
            r=self.reports();r[0][key]=value
            with self.assertRaises(ValueError):validate_reports(r,[110,110],8,32)
        with self.assertRaises(ValueError):validate_reports(self.reports(),[111,110],8,32)
        with self.assertRaises(ValueError):validate_reports(self.reports(),[110,110],3,32)
        with self.assertRaises(ValueError):validate_reports(self.reports(),[110,110],8,31)
    def test_unknown_backing_is_not_a_supplied_state(self):
        p={'registers':list(range(16)),'known_registers':[0,13,15],'flags_known':0,'flags':0xdf,'pending':[[0,4096,31,8192]],'pc':15}
        q=deepcopy(p);q['registers'][4]=123;q['flags']^=0xf0000000
        self.assertEqual(projection(p),projection(q))
        q['registers'][13]+=4;self.assertNotEqual(projection(p),projection(q))
    def test_call_return_tail_and_wrapper_continuations_are_sealed(self):
        r={'retired':[[0,4096],[1,8192]],'events':[[0,0,4096,5000,4100,0],[1,0,5004,4100,1,1],[2,1,8192,9001,0,2],[3,1,9000,4,1,3]]}
        self.assertEqual(seals(r),[(0,4096),(0,4100),(0,5000),(1,8192),(1,9000),(1,9002)])
    def test_legacy_or_arbitrary_provenance_root_rejects(self):
        for provenance in (None,{'schema':1,'roots':['tools/prepare_native_delay.py']},{'schema':1,'roots':['tools/run_native_protocol.py']}):
            with self.assertRaises(ValueError):verify_protocol_record(REPO,{'reference_provenance':provenance})
    def test_repository_input_rejects_before_any_hash_read(self):
        record={'reference_provenance':{'schema':1,'roots':['tools/prepare_native_protocol.py']},
            'reference_sources':{},'inputs':{str(REPO/'README.md'):'dummy'}}
        with patch.object(preparation,'stable'),patch.object(preparation,'digest',side_effect=AssertionError('unsafe read')):
            with self.assertRaises((ValueError,RuntimeError)):
                preparation.verify_protocol_record(REPO,record,private_root=REPO.parent)
    def test_missing_private_root_cannot_hash_declared_inputs(self):
        record={'reference_provenance':{'schema':1,'roots':['tools/prepare_native_protocol.py']},
            'reference_sources':{},'inputs':{str(REPO/'README.md'):'dummy'}}
        with patch.object(preparation,'stable'),patch.object(preparation,'digest',side_effect=AssertionError('unsafe read')):
            with self.assertRaises((ValueError,RuntimeError)):preparation.verify_protocol_record(REPO,record)
    def test_runner_requires_full_new_results_and_checked_setup(self):
        text='NATIVE_PROTOCOL_CASE_PASS x\n'*12+'NATIVE_DELAY_CASE_PASS x\n'*2+'NATIVE_PROTOCOL_PASS conditional_schedules=12\n'
        self.assertTrue(successful(text,0,False,True))
        for output,code,timeout,stable in ((text,2,False,True),(text,0,True,True),(text,0,False,False),(text.replace('NATIVE_DELAY_CASE_PASS','SETUP'),0,False,True),(text+'NATIVE_PROTOCOL_CASE_PASS x',0,False,True)):
            self.assertFalse(successful(output,code,timeout,stable))
    def test_retained_audit_does_not_hash_out_of_scope_evidence(self):
        with TemporaryDirectory() as d:
            root=Path(d);archive=root/'archive'
            with patch('audit_native_protocol.digest',side_effect=AssertionError('unsafe read')):
                with self.assertRaises(RuntimeError):version_path(root.parent/'unrelated.txt','sha',root,root/'upstream',archive,set())
    def test_retained_audit_accepts_only_exact_named_source_archives(self):
        with TemporaryDirectory() as d:
            root=Path(d);archive=root/'archive';name='tools/prepare_native_protocol.py'
            with patch('audit_native_protocol.digest',side_effect=['different','sealed']):
                self.assertEqual(version_path(REPO/name,'sealed',root,root/'upstream',archive,set()),archive/name)
            with patch('audit_native_protocol.digest',return_value='different'):
                with self.assertRaises(ValueError):version_path(REPO/name,'sealed',root,root/'upstream',archive,set())
                with self.assertRaises(ValueError):version_path(REPO/'runtime/ivalice_native_context.c','sealed',root,root/'upstream',archive,set())
    def test_retained_audit_external_header_allowlist_is_scoped(self):
        with TemporaryDirectory() as d:
            root=Path(d);bad=root.parent/'unrelated.h'
            with patch('audit_native_protocol.digest',side_effect=AssertionError('unsafe read')):
                with self.assertRaises(ValueError):version_path(bad,'sha',root,root/'upstream',root/'archive',{bad.resolve()})

if __name__=='__main__':unittest.main()
