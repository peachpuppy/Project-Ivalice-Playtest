"""Authored fixed-shape controls; no original/private source or native execution."""
from copy import deepcopy
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from caller_exchange_profile import branch,derive,SCOPE


def fixture():
    pc=[0x1000,0x1004,0x1008,0x100c,0x2000,0x2004]
    words=[0xe1a05000,0xe1a00009,0xe1a01008,0xeb0003fb,0xe1010090,0xe12fff1e]
    return [dict(pc=p,raw=w) for p,w in zip(pc,words)],dict(pc=0x1010,raw=0xe1a06000),0x6000


class Profile(unittest.TestCase):
    def test_fixed_shape_and_operation_counts(self):
        p=derive(*fixture());self.assertEqual(p['next'],[0x1004,0x1008,0x100c,0x2000,0x2004,0x1010])
        self.assertEqual(sum(p['data_per_step']),2);self.assertEqual(sum(p['events_per_step']),2)
        self.assertEqual(p['metadata'][4]['memory_width'],4)
        self.assertEqual(p['metadata'][4]['reads'],3);self.assertEqual(p['metadata'][4]['writes'],1)
        self.assertEqual(p['consumed_known_mask'],0xa301);self.assertEqual(p['written_known_mask'],0xc023)
        self.assertEqual(SCOPE['local'],[64,32,8])

    def test_wrong_source_encodings_reject(self):
        for index,value in ((0,0xe1b05000),(1,0xe1a00008),(2,0xe1a01009),(3,0xea0003fb),
                            (4,0xe1410090),(4,0xe1001090),(4,0xe1011090),(4,0xe1010091),
                            (4,0x01010090),(5,0xe12fff1c)):
            args=deepcopy(fixture());args[0][index]['raw']=value
            with self.subTest(index=index,value=value),self.assertRaises(ValueError):derive(*args)

    def test_topology_boundaries_and_types(self):
        for fault in range(6):
            args=list(deepcopy(fixture()))
            if fault==0:args[0][5]['pc']+=4
            if fault==1:args[0][4]['pc']=args[0][0]['pc']
            if fault==2:args[1]['pc']+=4
            if fault==3:args[1]['raw']=True
            if fault==4:args[2]|=1
            if fault==5:args[0][0]['pc']=False
            with self.subTest(fault=fault),self.assertRaises(ValueError):derive(*args)
        self.assertEqual(branch(0x2000000,8),0xeb800000)
        with self.assertRaises(ValueError):branch(0x2000004,8)


if __name__=='__main__':unittest.main()
