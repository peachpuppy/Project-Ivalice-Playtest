"""Authored byte provenance requires load/store dataflow, not equal values alone."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from copied_word_provenance import copied_word_sources


def events():
    return [{'kind':'instruction','pc':0x2001000,'raw':0xe4903004,'flags':0xdf},
            {'kind':'read','address':0x2002000,'width':4,'value':0x04030201},
            {'kind':'instruction','pc':0x2001004,'raw':0xe4813004,'flags':0xdf},
            {'kind':'write','address':0x3800000,'width':4,'value':0x04030201}]


class CopiedProvenanceTests(unittest.TestCase):
    def test_adjacent_same_register_word_maps_exact_source(self):
        m,v=copied_word_sources(events(),bytes([1,2,3,4]),0x2002000)
        self.assertEqual([m[0x3800000+i]['source'] for i in range(4)],list(range(0x2002000,0x2002004)))

    def test_equal_value_with_other_register_is_not_copy_proof(self):
        e=events();e[2]['raw']=0xe4812004
        self.assertEqual(copied_word_sources(e,bytes([1,2,3,4]),0x2002000)[0],{})

    def test_intervening_instruction_and_changed_source_reject_mapping(self):
        e=events();e.insert(2,{'kind':'instruction','pc':0x2001002,'raw':0xe3a03001,'flags':0xdf})
        self.assertEqual(copied_word_sources(e,bytes([1,2,3,4]),0x2002000)[0],{})
        self.assertEqual(copied_word_sources(events(),bytes([0,2,3,4]),0x2002000)[0],{})

    def test_later_store_invalidates_copied_bytes(self):
        e=events()+[{'kind':'write','address':0x3800000,'width':2,'value':0}]
        m,v=copied_word_sources(e,bytes([1,2,3,4]),0x2002000)
        self.assertNotIn(0x3800000,m);self.assertEqual(m[0x3800002]['source'],0x2002002)

    def test_pointer_arithmetic_preserves_data_register_provenance(self):
        e=events();e.insert(2,{'kind':'instruction','pc':0x2001002,'raw':0xe2800004,'flags':0xdf})
        self.assertEqual(len(copied_word_sources(e,bytes([1,2,3,4]),0x2002000)[0]),4)

    def test_status_read_cannot_reuse_an_old_loaded_origin(self):
        e=events();e[1]['value']=0xdf;e[-1]['value']=0xdf
        e.insert(2,{'kind':'instruction','pc':0x2001002,'raw':0xe10f3000,'flags':0xdf})
        self.assertEqual(copied_word_sources(e,bytes([0xdf,0,0,0]),0x2002000)[0],{})

    def test_overwritten_source_is_not_an_immutable_image_origin(self):
        e=[{'kind':'write','address':0x2002000,'width':4,'value':0x04030201}]+events()
        self.assertEqual(copied_word_sources(e,bytes([1,2,3,4]),0x2002000)[0],{})
