"""Authored symbolic coverage metadata only; no original inputs or interpreter."""
from copy import deepcopy
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from continuation_symbolic_contract import fields,LIVE_CHECKS,validate


def authored():
    sources={'authored-source':'a'*64};inputs={'authored-input':'b'*64}
    point={'registers':['H.r[%d]'%i for i in range(16)],
           **{k:'H.'+k for k in ('known','cpsr','flags_known','sp','lr','depth','banks','frames')},
           'proofs':['authored-source']}
    spec={'version':1,'kind':'UNEVALUATED_SYMBOLIC_SPEC','sources':sources,
          'inputs':inputs,'equations':{k:{'text':'H.'+k,'proofs':['authored-source']} for k in fields()},
          'live_checks':sorted(LIVE_CHECKS),'live_gate':'UNSATISFIED','original_execution':False,
          'counts':{'steps':8,'data':0,'events':2},
          'events':[{'offset':0,'kind':'CALL','tag':'outer','proof':'authored-source'},
                    {'offset':7,'kind':'RETURN','tag':'stop','proof':'authored-source'}],
          'checkpoints':{k:deepcopy(point) for k in ('outer_entry','helper0_entry','helper0_return','helper1_entry','helper1_return','outer_return')}}
    return spec,deepcopy(sources),deepcopy(inputs)


class ContractChecks(unittest.TestCase):
    def reject(self,args):
        before=deepcopy(args)
        with self.assertRaises(ValueError):validate(*args)
        self.assertEqual(args,before)

    def test_complete_authored_coverage_does_not_admit_or_evaluate(self):
        args=authored();before=deepcopy(args);result=validate(*args)
        self.assertEqual(result['field_count'],len(fields()))
        for name in ('expressions_evaluated','mathematical_truth_checked','execution_admitted'):
            self.assertFalse(result[name])
        self.assertEqual(args,before)

    def test_every_field_omission_and_foreign_field_reject(self):
        for field in sorted(fields()):
            args=authored();del args[0]['equations'][field];self.reject(args)
        args=authored();args[0]['equations']['foreign']=args[0]['equations']['cpu0.id'];self.reject(args)

    def test_independent_keysets_and_hashes_reject(self):
        for table in ('sources','inputs'):
            for change in ('missing','extra','hash','type'):
                args=authored();t=args[0][table];key=next(iter(t))
                if change=='missing':t.clear()
                elif change=='extra':t['extra']='c'*64
                elif change=='hash':t[key]='c'*64
                else:t[key]=True
                self.reject(args)

    def test_live_gate_scope_and_equation_corruption_reject(self):
        for key,value in [('original_execution',True),('original_execution',0),
                          ('live_gate','PASSED'),('version',True),('live_checks',[]),
                          ('kind','EXECUTABLE_ADMISSION')]:
            args=authored();args[0][key]=value;self.reject(args)
        for key,value in [('text',''),('text',[]),('proofs',[]),
                          ('proofs',['unknown']),('proofs',[[]]),('proofs',['authored-source']*2)]:
            args=authored();args[0]['equations']['cpu0.id'][key]=value;self.reject(args)

    def test_order_cost_and_event_corruption_reject(self):
        for key,value in [('steps',True),('steps',65),('data',33),('events',9)]:
            args=authored();args[0]['counts'][key]=value;self.reject(args)
        for key,value in [('offset',0),('offset',8),('offset',True),
                          ('kind','IO'),('tag',''),('proof',[]),('proof','unknown')]:
            args=authored();args[0]['events'][1][key]=value;self.reject(args)
        args=authored();args[0]['events'].pop();self.reject(args)

    def test_full_helper_checkpoints_required(self):
        args=authored();del args[0]['checkpoints']['helper1_return'];self.reject(args)
        for key,value in [('registers',['H.r[0]']),('known',''),('frames',None),('proofs',['unknown'])]:
            args=authored();args[0]['checkpoints']['helper0_return'][key]=value;self.reject(args)


if __name__=='__main__':unittest.main()
