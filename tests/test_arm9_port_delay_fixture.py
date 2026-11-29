"""Authored protocol construction/admission checks; no game inputs or execution."""
import struct
import sys
import unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from prepare_authored_port_delay import fixture,BASE
from native_arm_admission import metadata

class PortDelayFixtureTests(unittest.TestCase):
    def test_modes_ranges_and_separate_wrapper_return(self):
        image,entries,_=fixture()
        self.assertEqual(len(image),512)
        self.assertEqual(image[400:404],bytes.fromhex('03df7047'))
        self.assertEqual([e for e in entries if e[2]=='thumb'],[('delay',BASE+400,'thumb',4)])
        occupied=set()
        for _,pc,mode,size in entries:
            addresses=set(range(pc,pc+size))
            self.assertFalse(occupied&addresses)
            occupied|=addresses
            self.assertEqual(pc%(2 if mode=='thumb' else 4),0)

    def test_branch_destinations_independent_of_encoder(self):
        image,_,_=fixture()
        for offset,target in [(268,256),(288,256),(328,384),(352,340),(364,324)]:
            word=struct.unpack_from('<I',image,offset)[0]
            signed=word&0xffffff
            if signed&0x800000:signed-=0x1000000
            self.assertEqual(offset+8+4*signed,target)
            self.assertEqual((word>>24)&1,int(offset==328))

    def test_real_store_inputs_are_nonvolatile_or_defined_after_api(self):
        image,_,_=fixture()
        at=lambda p:metadata(struct.unpack_from('<I',image,p)[0])
        self.assertEqual(at(324)['reads'],1<<6) # reload positive duration
        self.assertEqual(at(332)['reads'],1<<4) # independent post-service value
        self.assertEqual(at(336)['reads'],(1<<8)|(1<<1))
        self.assertEqual(at(328)['kind'],'call')
        self.assertEqual(at(384)['kind'],'tail')
        self.assertEqual(at(368)['kind'],'return')
        self.assertEqual(at(320)['kind'],'save_block')

    def test_unknown_status_and_carry_have_independent_tripwires(self):
        image,_,_=fixture()
        adc=metadata(struct.unpack_from('<I',image,416)[0])
        mrs=metadata(struct.unpack_from('<I',image,432)[0])
        self.assertEqual(adc['flags_required'],0x20000000)
        self.assertEqual(mrs['flags_required'],0xf0000000)

if __name__=='__main__':unittest.main()
