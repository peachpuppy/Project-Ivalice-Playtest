"""Authored source/marker checks; no private files or translator execution."""
import importlib.util
from pathlib import Path
import sys
import unittest

REPO=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(REPO/'tools'))
import prepare_authored_exmem_stage as stage
import prepare_exmem_proposal as proposal
import run_exmem_proposal_tests as proposal_groups
spec=importlib.util.spec_from_file_location('stage_output_check',Path(__file__).with_name('check_exmem_stage.py'))
checker=importlib.util.module_from_spec(spec);spec.loader.exec_module(checker)

class StageChecks(unittest.TestCase):
    def markers(self):
        return ['EXMEM_STAGE_CASE case=%d first=%d quantum=%d fixture=%d retired=149 cpu0=128 cpu1=21 io=4 pending=1'%(c,f,q,x)
                for c in range(2) for f in range(2) for q in (1,2,4) for x in range(4)]+[
                    checker.BUDGET,'EXMEM_STAGE_PASS cases=48 controls=95 assertions=100000 original_execution=0']
    def test_exact_keys_and_rejections(self):
        lines=self.markers();self.assertEqual(len(checker.validate('\n'.join(lines))),48)
        bad=[lines[:-2]+lines[-1:],lines+lines[-1:],lines[:1]+lines,
             [lines[0]]+lines[2:]+[lines[-1]],['noise']+lines]
        duplicate=lines[:];duplicate[47]=duplicate[0];bad.append(duplicate)
        for old,new in [('io=4','io=3'),('quantum=1','quantum=3'),('original_execution=0','original_execution=1'),
                        ('controls=95','controls=0'),('cpu1=21','cpu1=22'),('pending=1','pending=0'),
                        ('connected=4','connected=3'),('prefix=8','prefix=7'),('rejections=14','rejections=13')]:
            bad.append([s.replace(old,new) for s in lines])
        for b in bad:
            with self.subTest(value=b[-1]):
                with self.assertRaises(ValueError):checker.validate('\n'.join(b))
    def test_authored_shape_and_stop(self):
        image,entries,blocks=stage.fixture()
        self.assertEqual(len(image),1024)
        self.assertEqual(image[736:768],b''.join(w.to_bytes(4,'little') for w in stage.PREFIX))
        self.assertEqual([i for i,w in enumerate(stage.PREFIX) if w in (0xe1d210b0,0xe1c210b0)],[0,4,5,7])
        self.assertEqual(image[768:772],(0xeb000000).to_bytes(4,'little'))
        self.assertFalse(any(pc<=stage.BASE+768<pc+size for _,pc,_,size in entries))
        self.assertEqual([len(words) for _,_,words in blocks],[1,1,20,128])
        self.assertEqual(stage.capture(REPO,stage.ROOTS),stage.SNAPSHOT)
    def test_current_inventory_includes_integration(self):
        snapshot=proposal.source_snapshot()
        self.assertIn('tools/prepare_authored_exmem_stage.py',snapshot['python']['sources'])
        for n in ('runtime/ivalice_native_exmem_stage.c','runtime/ivalice_native_exmem_stage.h',
                  'runtime/ivalice_native_exmem_case.h','tests/native_exmem_stage_test.c',
                  'tests/check_exmem_stage.py','tests/test_exmem_stage.py','tests/run_exmem_proposal_tests.py'):
            self.assertIn(n,snapshot['support'])
        first,second=proposal_groups.groups()
        self.assertEqual((len(first),len(second)),(10,9))
        self.assertEqual(len({t.id() for t in first+second}),19)

if __name__=='__main__':unittest.main()
