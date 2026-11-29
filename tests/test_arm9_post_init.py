"""Authored-only post-loader semantics, checkpoint and memory regressions."""
from pathlib import Path
import struct
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from arm9_init_reference import evaluate
from arm9_callback_analysis import main_ram_address,live_bytes
from arm9_loader_state import coherent_cache_contract
from prepare_arm9_post_init import authored,publication_checkpoint
from prepare_arm9_loader import partition


def reference(image=None,allow=True):
    original,base,p=authored();image=original if image is None else image;ext=p['extensions']
    r=evaluate(p['root_rows'],[r for r in p['rows'] if r not in p['root_rows']],p['entry'],p['stop'],p['call_targets'],image,base,
        initial_regs={i:0x13570000+i for i in range(13)},allowed_writes=p['allowed_write_ranges'],
        address_mapper=main_ram_address,tail_targets=ext['tails'],computed_targets=ext['computed'],
        masked_psr=True,allow_suspended=allow,state_checkpoints=[ext['publish_pc']],cp15_contract=coherent_cache_contract)
    return r,p,image,base


class PostInitializationTests(unittest.TestCase):
    def test_publication_precedes_following_stack_stores(self):
        p=0x02010000
        candidate={'rows':[{'pc':p,'raw':0x3afffffc},{'pc':p+4,'raw':0xe5801000}],
                   'audit':[{'kind':'cp15'},{'kind':'instruction','pc':p},{'kind':'instruction','pc':p+4}]}
        self.assertEqual(publication_checkpoint(candidate),p+4)
        candidate['audit'][-1]['pc']=p-8
        with self.assertRaisesRegex(ValueError,'has not exited'):publication_checkpoint(candidate)

    def test_callbacks_and_suspended_stack_match_independent_values(self):
        r,p,image,base=reference();mem=dict(r['write_bytes'])
        self.assertEqual(bytes(mem[0x023ff100+i] for i in range(4)),bytes.fromhex('90002211'))
        self.assertEqual(r['registers'][2:6],[0x90,0x120,0x90,0x1122])
        self.assertEqual(r['registers'][13],0x023feff0)
        self.assertEqual([int.from_bytes(bytes(mem[0x023feff0+i+j] for j in range(4)),'little') for i in (0,4,8,12)],
                         [0,base+0x608,0,p['stop']])
        self.assertEqual(r['pending_returns'],[base+0x608])
        self.assertEqual(r['counts']['calls'],8)
        self.assertEqual(r['counts']['tail_transfers'],1)
        self.assertEqual(r['counts']['computed_transfers'],1)
        self.assertEqual(r['counts']['status_reads'],1)
        self.assertEqual(r['counts']['status_writes'],1)
        self.assertEqual(sum(e['kind']==6 for e in r['events']),1)

    def test_suspended_checkpoint_is_explicit(self):
        with self.assertRaisesRegex(ValueError,'pending returns'):reference(allow=False)

    def test_thumb_callback_is_rejected(self):
        image,base,p=authored();struct.pack_into('<I',image,0x700,base+0x581)
        with self.assertRaisesRegex(ValueError,'Thumb call'):reference(image)

    def test_mirror_mapping_keeps_tcm_priority_and_bounds(self):
        self.assertEqual(main_ram_address(0x027ff100,4),0x023ff100)
        self.assertEqual(main_ram_address(0x027e0010,4),0x027e0010)
        with self.assertRaisesRegex(ValueError,'mirror boundary'):main_ram_address(0x027fffff,4)

    def test_immediate_low_bits_are_not_multiply_encodings(self):
        pc=0x02010000;rows=[{'pc':pc,'raw':0xE3A00090},{'pc':pc+4,'raw':0xE2801090}]
        r=evaluate(rows,[],pc,pc+8,[],b'',pc)
        self.assertEqual(r['registers'][:2],[0x90,0x120])

    def test_runtime_bytes_use_copied_state_instead_of_source_guess(self):
        self.assertEqual(live_bytes(b'abcd',{0x01ff8000:90,0x01ff8001:91},0x01ff8000,2),b'Z[')
        with self.assertRaisesRegex(ValueError,'not initialized'):live_bytes(b'',{},0x01ff8000,4)

    def test_partition_preserves_registered_transfer_and_rejects_services(self):
        image,base,p=authored();bodies,edges,calls=partition(p['rows'],p['entry'],p['stop'],p['call_targets'],p['extensions'])
        self.assertIn((base+0x66c,p['stop']),edges)
        self.assertEqual(sum(t==base+0x580 or t==base+0x5a0 for site,t,ret in calls),2)
        row={'pc':base,'raw':0xE1C0F0B0} # PC halfword operand is unsupported
        with self.assertRaisesRegex(ValueError,'halfword'):partition([row],base,base+4,[],p['extensions'])


if __name__=='__main__':unittest.main()
