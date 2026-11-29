"""Authored full-entry-point regressions for unknown state and exact frames."""
import csv
from copy import deepcopy
import io
import json
from pathlib import Path
import struct
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import certify_arm9_ipc_entry as cert
from arm9_loader_state import prior_state_certificate,constant_states
from arm9_init_reference import evaluate
from arm9_callback_analysis import main_ram_address
from arm9_loader_state import coherent_cache_contract
from prepare_arm9_ipc import authored
from prepare_arm9_loader import prepare
from audit_entry_checkpoint import prior_fields_equal
from test_arm9_review_regressions import processor_fixture


def fixture(words,helper=None):
    image,rows,route,_=processor_fixture();image=bytearray(image);b=0x02000000
    for off,w,op in words:rows[b+off]={'pc':b+off,'raw':w,'op':op}
    route['entry']['visited'] += [b+o for o,w,op in words]
    if helper:
        child=route['children'][1];start=child['start'];child['visited']=[start+4*i for i in range(len(helper))]
        for i,(w,op) in enumerate(helper):rows[start+4*i]={'pc':start+4*i,'raw':w,'op':op}
        if len(helper)>4:
            for i,c in enumerate(route['children'][2:]):
                old=c['start'];new=b+0x240+16*i;c.update(start=new,visited=[new]);rows[new]={'pc':new,'raw':0xe12fff1e,'op':'bx'}
                call=next(x for x in route['entry']['calls'] if x['target']==old);call['target']=new
                rows[call['site']]['raw']=0xeb000000|(((new-call['site']-8)//4)&0xffffff)
    for pc,r in rows.items():struct.pack_into('<I',image,pc-b,r['raw'])
    struct.pack_into('<I',image,0x280,0x04000208);struct.pack_into('<I',image,0x2a0,0x01c01300)
    return bytes(image),rows,route,b+max(o for o,w,op in words)+4


def certify_memory(image,rows,route,stop):
    stream=io.StringIO();writer=csv.DictWriter(stream,fieldnames=['pc','raw','op'],delimiter='\t');writer.writeheader();writer.writerows(rows.values());outputs={}
    texts={'run/result.json':json.dumps({'native_verified':True,'executable_sha256':'dummy'}),'analysis':json.dumps({'entry':stop}),
           'route':json.dumps(route),'run/loader-reference-private.json':json.dumps({'cases':[{'reads':[]}]})}
    class MemoryPath:
        def __init__(self,name):self.name=name
        def __truediv__(self,other):return MemoryPath(self.name+'/'+other)
        def read_text(self):return texts[self.name]
        def read_bytes(self):return image
        def open(self):return io.StringIO(stream.getvalue())
        def exists(self):return False
        def mkdir(self,**kw):pass
        def write_text(self,value):outputs[self.name]=value
    args=SimpleNamespace(**{n:MemoryPath(n) for n in ('private_root','run','analysis','route','decoded','out')},candidate=None)
    with patch.object(cert,'private_paths'),patch.object(cert,'digest',return_value='dummy'),patch.object(cert,'native_init_executable',return_value=MemoryPath('exe')):cert.certify(args)
    return outputs


class ProofContinuityTests(unittest.TestCase):
    def test_audit_allows_only_new_frame_snapshot_metadata(self):
        old={'events':[{'kind':6,'depth':1}],'pending_returns':[123]}
        new={'events':[{'kind':6,'depth':1,'pending_returns':[123]}],'pending_returns':[123]}
        self.assertTrue(prior_fields_equal(old,new));new['pending_returns']=[127]
        self.assertFalse(prior_fields_equal(old,new));new['pending_returns']=[123];new['events'][0]['extra_unknown']=1
        self.assertFalse(prior_fields_equal(old,new))
        completed={k:[] for k in ('initial_sp','registers','flags','events','write_bytes','counts')}
        self.assertTrue(prior_fields_equal(completed,dict(completed,pending_returns=[])))
        self.assertFalse(prior_fields_equal(completed,dict(completed,pending_returns=[123])))
        self.assertFalse(prior_fields_equal({},dict(pending_returns=[])))
    def test_unknown_helper_sp_rejects_both_real_certificate_paths(self):
        words=[(16,0xe59f0268,'ldr'),(20,0xe3a01000,'mov'),(24,0xe5801000,'str'),(28,0xeb000077,'bl')]
        helper=[(0xe3a00507,'mov'),(0xe3800c13,'orr'),(0xe08d0000,'add'),(0xe3a01001,'mov'),(0xe5801000,'str'),(0xe12fff1e,'bx')]
        image,rows,route,stop=fixture(words,helper)
        route['entry']['calls'].append({'site':0x0200001c,'target':0x02000200})
        with self.assertRaisesRegex(ValueError,'initial register dependence r13'):certify_memory(image,rows,route,stop)
        with self.assertRaisesRegex(ValueError,'initial register dependence r13'):prior_state_certificate(image,rows,route,stop,[])
        writes=[]
        evaluate([rows[0x02000000+o] for o,w,op in words],[rows[p] for p in route['children'][1]['visited']],0x02000010,stop,[0x02000200],image,0x02000000,
                 initial_sp=0x023fef08,io_write=lambda a,w,v:writes.append((a,v)) or True)
        self.assertEqual(writes,[(0x04000208,0),(0x04000208,1)])

    def test_msr_flag_write_cannot_preserve_old_zero_condition(self):
        words=[(16,0xe59f0268,'ldr'),(20,0xe3a01000,'mov'),(24,0xe5801000,'str'),
               (28,0xe1510001,'cmp'),(32,0xe329f0df,'msr'),(36,0xe3a01001,'mov'),(40,0x15801000,'str')]
        image,rows,route,stop=fixture(words)
        flow,_=constant_states(image,rows,route['entry']['visited'],route['entry']['start'],stop)
        self.assertIsNone(flow[0x02000024][16])
        with self.assertRaisesRegex(ValueError,'final IME state'):certify_memory(image,rows,route,stop)
        writes=[]
        evaluate([rows[0x02000000+o] for o,w,op in words],[],0x02000010,stop,[],image,0x02000000,
                 analysis_banked_modes=True,io_write=lambda a,w,v:writes.append(v) or True)
        self.assertEqual(writes,[0,1])

    def test_footprint_proof_explores_unknown_helper_flags(self):
        words=[(16,0xe59f0268,'ldr'),(20,0xe3a01000,'mov'),(24,0xe5801000,'str')]
        helper=[(0xe3a00402,'mov'),(0xe3800fb8,'orr'),(0xe3a01001,'mov'),(0x05801000,'str'),(0xe12fff1e,'bx')]
        image,rows,route,stop=fixture(words,helper)
        with self.assertRaisesRegex(ValueError,'earlier main RAM alias'):prior_state_certificate(bytes(image),rows,route,stop,[])

    def test_none_cannot_reintroduce_a_default_stack(self):
        pc=0x02010000
        with self.assertRaisesRegex(ValueError,'initial register dependence r13'):
            evaluate([{'pc':pc,'raw':0xe1a0000d}],[],pc,pc+4,[],b'',pc,initial_sp=None,initial_regs={13:None})

    def test_preparation_checks_exact_ordered_boundary_frames(self):
        image,base,plan=authored();ext=plan['extensions'];boundary=base+0x680
        ext['ipc']['previous_stop']=boundary;previous=[]
        for i,flags in enumerate((0xdf,0xf00000df)):
            previous.append(evaluate(plan['root_rows'],[r for r in plan['rows'] if r not in plan['root_rows']],plan['entry'],boundary,plan['call_targets'],image,base,
                initial_psr=flags,initial_regs={r:(0x13570000^((0,0xa5)[i]<<16))+r for r in range(13)},
                allowed_writes=plan['allowed_write_ranges'],cp15_contract=coherent_cache_contract,address_mapper=main_ram_address,
                tail_targets=ext['tails'],computed_targets=ext['computed'],masked_psr=True,allow_suspended=True))
        self.assertEqual(len(previous[0]['pending_returns']),2)
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);header=root/'abi.h';header.write_text('extern ArmCpuState g_cpu;\n')
            ext['ipc']['prior_cases']=deepcopy(previous);prepare(root/'valid',header,image,base,plan)
            for label,change in [('addresses',lambda v:[p^4 for p in v]),('order',lambda v:list(reversed(v)))]:
                bad=deepcopy(previous)
                for c in bad:c['pending_returns']=change(c['pending_returns'])
                ext['ipc']['prior_cases']=bad
                with self.assertRaisesRegex(ValueError,'continuity mismatch'):prepare(root/label,header,image,base,plan)
