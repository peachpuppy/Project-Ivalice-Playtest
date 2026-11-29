"""Authored-only loader admission/oracle/naming checks. Never opens a ROM."""
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from arm9_init_reference import evaluate
from arm9_loader_state import coherent_cache_contract,infer_table,TCM_RANGES,constant_states
from arm9_symbol_names import naming_record,block_name
from prepare_arm9_loader import authored,partition,prepare,initialized_region
from arm9_memory_probe import private_paths


class LoaderTests(unittest.TestCase):
    def reference(self,image=None):
        original,base,plan=authored();image=original if image is None else image;events=[]
        r=evaluate(plan['root_rows'],[r for r in plan['rows'] if r not in plan['root_rows']],plan['entry'],plan['stop'],plan['call_targets'],
                   image,base,allowed_writes=TCM_RANGES+plan['clearing_ranges'],cp15_contract=coherent_cache_contract,audit=events.append)
        return r,events,plan,image,base

    def test_independent_copy_zero_and_nested_returns(self):
        r,events,p,image,base=self.reference();writes=dict(r['write_bytes'])
        source=base+0x400
        self.assertEqual(bytes(writes[0x01ff8000+i] for i in range(32)),image[source-base:source-base+32])
        self.assertEqual(bytes(writes[0x027e0000+i] for i in range(32)),image[source-base+32:source-base+36]+bytes(28))
        self.assertEqual(bytes(writes[0x02180000+i] for i in range(256)),bytes(256))
        self.assertEqual(r['counts']['calls'],3)
        self.assertEqual([e['depth'] for e in r['events']],[1,0,1,2,1,0,0])
        self.assertEqual(r['counts']['processor_operations'],6)
        self.assertEqual(r['registers'][13],r['initial_sp'])

    def test_oracle_requires_unique_table_and_rejects_corruption(self):
        r,_,p,image,base=self.reference();r['write_bytes']=[v for v in r['write_bytes'] if v[0]<0x02000000 or v[0]>=0x02400000]
        table=infer_table(image,base,p['helper']['rows'],r)
        self.assertEqual([(e['copy_size'],e['zero_size']) for e in table['entries']],[(32,0),(4,28)])
        image[0x400]^=1
        with self.assertRaisesRegex(ValueError,'uniquely|unique'):infer_table(image,base,p['helper']['rows'],r)

    def test_processor_contract_rejects_extra_services(self):
        for word in (0xEE078F9A,0xEE078F35,0xEE078F3E):coherent_cache_contract(word,0)
        for word in (0xEE018F10,0xEE178F10,0xEE078E9A):
            with self.assertRaisesRegex(ValueError,'unsupported'):coherent_cache_contract(word,0)

    def test_graph_covers_every_word_without_owning_unknown_path(self):
        image,base,p=authored();bodies,edges,calls=partition(p['rows'],p['entry'],p['stop'],p['call_targets'])
        self.assertEqual(sum(map(len,bodies.values())),len(p['rows']))
        self.assertEqual(len(calls),3)
        self.assertNotIn((base+0x88,base+0xc0),edges)
        corrupt=[dict(r) for r in p['rows']];corrupt[0]['raw']=0xEE070F10
        with self.assertRaisesRegex(ValueError,'unsupported'):partition(corrupt,p['entry'],p['stop'],p['call_targets'])

    def test_stable_evidence_names(self):
        r=naming_record(0x02010000,[0xE3A00000],'authored_clear_input','observed_behavior',['dummy oracle'])
        self.assertEqual(naming_record(r['address'],[0xE3A00000],r['name'],r['confidence'],r['evidence'],r),r)
        self.assertEqual(block_name(r,r['address']),'authored_clear_input_block_0000')
        self.assertEqual(r['responsibility'],'unknown')
        for words,name in [([0xE3A00001],r['name']),([0xE3A00000],'guessed_game_menu')]:
            with self.assertRaisesRegex(ValueError,'review'):naming_record(r['address'],words,name,r['confidence'],r['evidence'],r)
        with self.assertRaises(ValueError):naming_record(r['address'],[1],'bad-name','unknown',[])

    def test_regeneration_preserves_reviewed_responsibility_evidence(self):
        address=0x02010000
        words=[0xE3A00000]
        name='authored_clear_input'
        evidence=['authored instruction oracle']
        previous=naming_record(address,words,name,'observed_behavior',evidence)
        previous['aliases']=['authored_clear_argument']
        previous['responsibility']='authored_input_setup'
        previous['responsibility_evidence']=['authored caller consumes the cleared argument']

        regenerated=naming_record(address,words,name,'observed_behavior',evidence,previous)
        self.assertEqual(regenerated,previous)

    def test_ancestor_root_rejects_loader_inputs_and_outputs(self):
        repo=Path(__file__).resolve().parents[1]
        for name in ('dummy-rom','analysis.json','fresh-output','symbol-names.json'):
            with self.subTest(name=name),self.assertRaises(RuntimeError):private_paths(repo.parent,[repo/name])

    def test_partial_loaded_region_preserves_unknown_tail(self):
        data,mask=initialized_region(bytes(range(8)),0x02000000,0x02000004,12)
        self.assertEqual(data,bytes([4,5,6,7])+bytes(8))
        self.assertEqual(mask,bytes([1])*4+bytes(8))
        self.assertEqual(initialized_region(bytes(8),0x02000000,0x02000010,4),(None,None))

    def test_cfg_merges_disagreeing_values_instead_of_guessing(self):
        base=0x02000000
        # Unknown initial Z chooses two different constants before a join.
        words=[(0x0A000001,'b'),(0xE3A00001,'mov'),(0xEA000000,'b'),(0xE3A00002,'mov')]
        rows={base+4*i:{'pc':base+4*i,'raw':w,'op':op} for i,(w,op) in enumerate(words)}
        states,_=constant_states(b'',rows,list(rows),base,base+16)
        self.assertIsNone(states[base+16][0])
        rows[base+12]['raw']=0xE3A00001
        states,_=constant_states(b'',rows,list(rows),base,base+16)
        self.assertEqual(states[base+16][0],1)


if __name__=='__main__':unittest.main()
