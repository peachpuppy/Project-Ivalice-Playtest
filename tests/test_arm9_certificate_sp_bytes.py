"""Real certificate entry points, fully source-matched authored fixtures only."""
import csv
import io
import json
from pathlib import Path
import struct
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from arm9_loader_state import prior_state_certificate,constant_states,helper_sp_preserved
from arm9_init_reference import evaluate
import audit_arm9_post_candidate as audit
from test_arm9_review_regressions import processor_fixture

def source(rows,image):
    out=bytearray(image)
    for pc,r in rows.items():struct.pack_into('<I',out,pc-0x02000000,r['raw'])
    return out

def run_audit(image,rows,route,stop,records=None):
    rows=list(rows.values()) if records is None else records
    fields=list(dict.fromkeys(k for r in rows for k in r));stream=io.StringIO()
    writer=csv.DictWriter(stream,fieldnames=fields,delimiter='\t');writer.writeheader();writer.writerows(rows)
    texts={'analysis':json.dumps({'entry':stop,'rows':[],'connected':{'reads':[]}}),
        'candidate':json.dumps({'rows':[],'fault':{'reads':[]}}),'route':json.dumps(route),
        'run/result.json':json.dumps({'native_verified':True,'executable_sha256':'dummy'})}
    output={}
    class MemoryPath:
        def __init__(self,name):self.name=name
        def __truediv__(self,name):return MemoryPath(self.name+'/'+name)
        def read_text(self):return texts[self.name]
        def read_bytes(self):return image
        def open(self):return io.StringIO(stream.getvalue())
        def exists(self):return False
        def mkdir(self,**kwargs):pass
        def write_text(self,value):output[self.name]=value
    args=SimpleNamespace(**{n:MemoryPath(n) for n in ('private_root','analysis','candidate','route','decoded','run','out')})
    with patch.object(audit,'private_paths'),patch.object(audit,'digest',return_value='dummy'),patch.object(audit,'native_init_executable',return_value=MemoryPath('exe')):
        audit.audit(args)
    return output

class CertificateSpBytesTests(unittest.TestCase):
    def test_block_store_preservation_requires_no_sp_or_bank_write(self):
        b=0x02000000
        def check(word,op):
            rows={b:{'pc':b,'raw':word,'op':op},b+4:{'pc':b+4,'raw':0xe12fff1e,'op':'bx'}}
            return helper_sp_preserved(rows,{'start':b,'visited':[b,b+4]})
        self.assertTrue(check(0xe8a00002,'stm'))
        self.assertFalse(check(0xe8ad0002,'stm')) # SP writeback
        self.assertFalse(check(0xe8b02000,'ldm')) # destination SP
        self.assertFalse(check(0xe8f00002,'ldm')) # bank/status transfer
        self.assertFalse(check(0xe3a0d001,'stm')) # malformed decoder operation label
    def test_sp_changing_cp15_helper_cannot_credit_old_sp(self):
        image,rows,route,_=processor_fixture();base=0x02000000;image=bytearray(image)
        for call in route['entry']['calls']:
            old=call['site'];call['site']+=4
            rows[call['site']]={'pc':call['site'],'op':'bl','raw':0xeb000000|(((call['target']-call['site']-8)//4)&0xffffff)}
        rows[base]={'pc':base,'raw':0xe59fd278,'op':'ldr'}
        route['entry']['visited']=[base+4*i for i in range(5)]
        first=route['children'][0];pc=first['visited'][-1]
        rows[pc]={'pc':pc,'raw':0xe59fd000|(base+0x284-pc-8),'op':'ldr'}
        rows[pc+4]={'pc':pc+4,'raw':0xe12fff1e,'op':'bx'};first['visited'].append(pc+4)
        second=route['children'][1];start=second['start'];second['visited']=[start,start+4,start+8]
        for i,(w,op) in enumerate([(0xe3a00001,'mov'),(0xe58d0000,'str'),(0xe12fff1e,'bx')]):
            rows[start+4*i]={'pc':start+4*i,'raw':w,'op':op}
        image=source(rows,image);struct.pack_into('<II',image,0x280,0x027e0200,base+0x2a0)
        # The actual authored path writes protected input using the NEW SP.
        executed=set(route['entry']['visited'])|{p for c in route['children'] for p in c['visited']}
        result=evaluate([rows[p] for p in executed],[],base,base+20,[c['target'] for c in route['entry']['calls']],image,base,
            cp15_contract=lambda w,v:None,allowed_writes=[(0,0x100000000)])
        self.assertIn([base+0x2a0,1],result['write_bytes'])
        with self.assertRaisesRegex(ValueError,'r13|SP|stack'):
            prior_state_certificate(bytes(image),rows,route,base+20,[[base+0x2a0,4]])
    def test_unknown_callee_does_not_preserve_sp_in_constant_flow(self):
        b=0x02000000;rows={b:{'pc':b,'raw':0xe3a0d001,'op':'mov'},b+4:{'pc':b+4,'raw':0xeb000000,'op':'bl'}}
        flow,_=constant_states(b'',rows,list(rows),b,b+8)
        self.assertIsNone(flow[b+8][13])
    def test_real_audit_rejects_stale_snapshot_words(self):
        image,rows,route,stop=processor_fixture();base=0x02000000
        for i,(w,op) in enumerate([(0xe3a00301,'mov'),(0xe3a01001,'mov'),(0xe5801000,'str')]):
            rows[stop+4*i]={'pc':stop+4*i,'raw':w,'op':op};route['entry']['visited'].append(stop+4*i)
        image=source(rows,image)
        self.assertTrue(run_audit(bytes(image),rows,route,stop+12))
        # Old TSV has a hardware address; actual source loads a protected address.
        struct.pack_into('<I',image,stop-base,0xe59f0278);struct.pack_into('<I',image,0x290,base+0x2a0)
        with self.assertRaisesRegex(ValueError,'decoded|decoder|snapshot|image'):
            run_audit(bytes(image),rows,route,stop+12)
    def test_real_audit_rejects_duplicate_mixed_and_malformed_rows(self):
        image,rows,route,stop=processor_fixture();records=list(rows.values())
        variants=[records+[dict(records[0])]]
        for key,value in [('pc',records[0]['pc']+1),('raw',0x100000000),('raw','not-an-integer'),('mode','thumb'),('pair_bytes',2),('continuation_half',1)]:
            v=[dict(r) for r in records]
            if key in ('mode','pair_bytes','continuation_half'):
                for r in v:r[key]={'mode':'arm','pair_bytes':4,'continuation_half':0}[key]
            v[0][key]=value;variants.append(v)
        for v in variants:
            with self.subTest(first=v[0]),self.assertRaisesRegex(ValueError,'decoded|decoder|snapshot|image|integer'):
                run_audit(image,rows,route,stop,v)

if __name__=='__main__':unittest.main()
