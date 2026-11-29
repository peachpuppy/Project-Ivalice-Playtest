"""Authored metadata only; no decoder, translator or original inputs."""
from copy import deepcopy
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from continuation_path_inventory import inventory


class PathInventoryChecks(unittest.TestCase):
    def inputs(self):
        def node(next, call=None, tail=False, ret=False, data=0):
            return {'successors': next, 'call': call, 'tail': tail, 'return': ret, 'data': data}
        return [{0:node([1], tail=True, data=1), 1:node([2, 3]),
                 2:node([4], call='status'), 3:node([4], call='unsupported'),
                 4:node([5], call='callback'), 5:node([], ret=True, data=2)},
                0, {1:2}, [4], {'status':{'steps':3, 'data':0}}]

    def test_exact_authored_counts_and_no_admission(self):
        args=self.inputs(); before=deepcopy(args); r=inventory(*args)
        self.assertEqual((r['steps'],r['data'],r['events']), (9,3,5))
        self.assertEqual(r['path'],[0,1,2,4,5])
        self.assertEqual(r['root_offsets'],[1,2,3,7,8])
        self.assertFalse(r['predicates_evaluated']); self.assertFalse(r['execution_admitted'])
        self.assertEqual(args,before)

    def test_missing_edge_call_and_unused_proofs_reject_at_entry(self):
        controls=[]
        a=self.inputs();a[2]={};controls.append(a)
        a=self.inputs();a[2]={1:3};controls.append(a)
        a=self.inputs();a[3]=[];controls.append(a)
        a=self.inputs();a[3]=[4,4];controls.append(a)
        a=self.inputs();a[3]=[2,4];controls.append(a)
        a=self.inputs();a[4]['extra']={'steps':1,'data':0};controls.append(a)
        a=self.inputs();a[0][5]['successors']=[0];controls.append(a)
        a=self.inputs();a[0][5]['successors']=[99];controls.append(a)
        a=self.inputs();a[0][5]['return']=False;controls.append(a)
        a=self.inputs();a[0][0]['successors']=[[]];controls.append(a)
        a=self.inputs();a[0][0]['successors']=[True];controls.append(a)
        for args in controls:
            with self.assertRaises(ValueError):inventory(*args)

    def test_types_ceilings_unknown_fields_and_conflicts_reject(self):
        for field,value in [('data',True),('data',7),('tail',1),('return',None),('call',0),('extra',0)]:
            a=self.inputs();a[0][0][field]=value
            with self.assertRaises(ValueError):inventory(*a)
        for field,value in [('steps',True),('steps',0),('steps',65),('steps',64),('data',33),('data',32)]:
            a=self.inputs();a[4]['status'][field]=value
            with self.assertRaises(ValueError):inventory(*a)
        a=self.inputs();a[0][2]['tail']=True
        with self.assertRaises(ValueError):inventory(*a)
        a=self.inputs();a[2]={True:2}
        with self.assertRaises(ValueError):inventory(*a)

    def boundary_inputs(self):
        def node(successors, call=None, ret=False, data=0):
            return {'successors':successors, 'call':call, 'tail':False,
                    'return':ret, 'data':data}
        return [{0:node([1],call='a',data=2), 1:node([2],call='b'),
                 2:node([3],call='c'), 3:node([],ret=True)},
                0, {}, [], {'a':{'steps':20,'data':10},
                            'b':{'steps':20,'data':10},
                            'c':{'steps':19,'data':10}}]

    def test_acyclic_return_successor_and_helper_after_return_reject(self):
        def node(successors, call=None):
            return {'successors':successors, 'call':call, 'tail':False,
                    'return':call is None, 'data':0}
        controls=[
            [{0:node([1]),1:node([])},0,{},[],{}],
            [{0:node([1]),1:node([2],call='h'),2:node([])},
             0,{},[],{'h':{'steps':1,'data':0}}],
        ]
        for args in controls:
            with self.subTest(nodes=len(args[0])):
                before=deepcopy(args)
                with self.assertRaisesRegex(ValueError,'selected return'):
                    inventory(*args)
                self.assertEqual(args,before)

    def test_explicitly_normalized_untaken_return_falls_through(self):
        # Caller-provided selected semantics: an independently justified untaken
        # conditional return is an ordinary retirement here, not a selected return.
        args=[{0:{'successors':[1],'call':None,'tail':False,'return':False,'data':0},
               1:{'successors':[],'call':None,'tail':False,'return':True,'data':0}},
              0,{},[],{}]
        before=deepcopy(args);result=inventory(*args)
        self.assertEqual((result['steps'],result['data'],result['events']),(3,0,2))
        self.assertEqual(result['path'],[0,1]);self.assertEqual(args,before)

    def test_exact_all_three_ceilings_and_helper_offsets(self):
        args=self.boundary_inputs();before=deepcopy(args);result=inventory(*args)
        self.assertEqual((result['steps'],result['data'],result['events']),(64,32,8))
        self.assertEqual(result['root_offsets'],[1,22,43,63])
        self.assertEqual(args,before)

    def test_one_over_each_ceiling_rejects_without_mutation(self):
        controls=[]
        a=self.boundary_inputs();a[4]['c']['steps']=20;controls.append(a)
        a=self.boundary_inputs();a[4]['c']['data']=11;controls.append(a)
        a=self.boundary_inputs()
        # Add one tail event, holding instruction/data costs at their exact caps.
        a[4]['c']['steps']=18
        a[0][3]={'successors':[4],'call':None,'tail':True,'return':False,'data':0}
        a[0][4]={'successors':[],'call':None,'tail':False,'return':True,'data':0}
        controls.append(a)
        for args in controls:
            before=deepcopy(args)
            with self.assertRaises(ValueError):inventory(*args)
            self.assertEqual(args,before)


if __name__ == '__main__':unittest.main()
