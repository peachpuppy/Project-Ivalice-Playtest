"""Authored regressions for independent review of 0da87d9. No private inputs."""
from pathlib import Path
import struct
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from arm9_loader_state import constant_states,prior_state_certificate
from prepare_arm9_loader import partition


def processor_fixture(cp=15,op1=0,bad_read=False):
    base=0x02000000;first=base+0x100;others=[base+0x200,base+0x210,base+0x220]
    image=bytearray(0x300);rows={};body=[]
    for i,(value,word) in enumerate([(0x50000,0xEE010F10),(0x027E000A,0xEE090F11),(0x20,0xEE090F31)]):
        pc=first+8*i;literal=base+0x180+4*i
        word=(word&~0xf00)|(cp<<8)|(op1<<21)
        body.extend([(pc,0xE59F0000|(literal-pc-8),'ldr'),(pc+4,word,'mcr')])
        struct.pack_into('<I',image,literal-base,value)
    if bad_read:body.append((first+24,0xEE111E10,'mrc'))
    body.append((first+4*len(body),0xE12FFF1E,'bx'))
    for pc,w,op in body:rows[pc]={'pc':pc,'raw':w,'op':op}
    calls=[]
    for i,target in enumerate([first]+others):
        pc=base+4*i;rows[pc]={'pc':pc,'raw':0xEB000000|(((target-pc-8)//4)&0xffffff),'op':'bl'}
        calls.append({'site':pc,'target':target})
    for target in others:rows[target]={'pc':target,'raw':0xE12FFF1E,'op':'bx'}
    route={'entry':{'start':base,'visited':[base+4*i for i in range(4)],'calls':calls},
           'children':[{'start':first,'visited':[p for p,w,op in body]}]+[{'start':t,'visited':[t]} for t in others]}
    for pc,r in rows.items():struct.pack_into('<I',image,pc-base,r['raw'])
    return bytes(image),rows,route,base+16


class IndependentReviewRegressions(unittest.TestCase):
    def test_rrx_preserves_unknown_carry(self):
        base=0x02000000
        rows={base:{'pc':base,'raw':0xE3A00002,'op':'mov'},base+4:{'pc':base+4,'raw':0xE1A01060,'op':'mov'}}
        states,_=constant_states(b'',rows,list(rows),base,base+8)
        self.assertIsNone(states[base+8][1])
        rows[base+4]={'pc':base+4,'raw':0xE1500000,'op':'cmp'}
        rows[base+8]={'pc':base+8,'raw':0xE1A01060,'op':'mov'}
        states,_=constant_states(b'',rows,list(rows),base,base+12)
        self.assertEqual(states[base+12][1],0x80000001)

    def test_certificate_rejects_wrong_coprocessor_and_opcode(self):
        image,rows,route,stop=processor_fixture()
        self.assertFalse(prior_state_certificate(image,rows,route,stop,[])['critical_input_overlap'])
        for kwargs in ({'cp':14},{'op1':1},{'bad_read':True}):
            with self.subTest(kwargs=kwargs),self.assertRaisesRegex(ValueError,'unsupported CP15'):
                image,rows,route,stop=processor_fixture(**kwargs)
                prior_state_certificate(image,rows,route,stop,[])

    def test_direct_branch_admits_only_declared_checkpoint(self):
        pc=0x02010000
        _,edges,_=partition([{'pc':pc,'raw':0xEAFFFFFF}],pc,pc+4,[])
        self.assertEqual(edges,[(pc,pc+4)])
        _,edges,_=partition([{'pc':pc,'raw':0xEA00003E}],pc,pc+4,[])
        self.assertEqual(edges,[])


if __name__=='__main__':unittest.main()
