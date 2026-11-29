"""Authored protocol oracle tests; no private inputs or native fallback."""
from copy import deepcopy
from pathlib import Path
from types import SimpleNamespace
import sys
import unittest
import json
import tempfile
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from native_delay_reference import run
import run_native_delay

class AuthoredEngine:
    def __init__(self,duration=4):
        self.cpu=[];self.trace=[];self.model=SimpleNamespace(s={'outputs':[0,0]});self.bad_carry=False
        for c in (0,1):
            regs=[0]*16;regs[0]=duration;regs[13]=0x800;regs[14]=0x2000;regs[15]=0x1000 if c else 0x100
            self.cpu.append({'registers':regs,'known_registers':list(range(16)),'flags':0xff if c else 0xdf,
                'flags_known':0xf0000000,'pending':[[1,0x2000,31,0x800]] if c else [],'pc':regs[15],'steps':0,'stopped':None})
    def word(self,c,pc,n):
        if n==2:return 0xdf03 if pc==0x1000 else 0x4770
        return 0xe2b11000 if c and self.bad_carry else 0xe1a04004
    def step(self,c):
        p=self.cpu[c];pc=p['pc'];self.trace.append({'kind':'instruction','cpu':c,'pc':pc,'raw':self.word(c,pc,4),'mode':'arm'})
        if c or pc in (0x100,0x108):
            value=1 if c or pc==0x100 else 2;self.model.s['outputs'][c]=value
            self.trace.append({'kind':'io_write','cpu':c,'address':0x04000180,'width':2,'value':value<<8})
            pc+=4
        elif self.model.s['outputs'][1]:pc=0x108
        p['pc']=p['registers'][15]=pc;p['steps']+=1;return 'progress'

class NativeDelayReferenceTests(unittest.TestCase):
    def test_both_orders_fair_quanta_and_independent_order(self):
        for first in (0,1):
            for q in (1,2,4):
                r=run(AuthoredEngine(),first,q,0x1000,100)
                self.assertEqual(r['requests'],1);self.assertEqual(r['instruction_count'][1],3)
                self.assertEqual(r['time'],sum(r['instruction_count']))
                kinds=[e[0] for e in r['events']]
                self.assertLess(kinds.index(3),kinds.index(4));self.assertLess(kinds.index(4),kinds.index(1))
                peer=next(i for i,e in enumerate(r['events']) if e[0]==6 and e[1]==1)
                self.assertLess(kinds.index(1),peer)
                self.assertEqual(r['cpu'][1]['flags_known'],0)
                self.assertEqual(r['cpu'][1]['pending'],[])
                self.assertNotIn(0,r['cpu'][1]['known_registers'])
    def test_unavailable_service_input_rejects(self):
        e=AuthoredEngine();e.cpu[1]['known_registers'].remove(0)
        with self.assertRaises(ValueError):run(e,1,1,0x1000,100)
    def test_unknown_carry_after_completion_rejects(self):
        e=AuthoredEngine();e.bad_carry=True
        with self.assertRaisesRegex(ValueError,'unknown'):run(e,1,1,0x1000,100)
    def test_wrong_frame_sp_and_bounds_reject(self):
        e=AuthoredEngine();e.cpu[1]['pending'][0][3]+=4
        with self.assertRaisesRegex(ValueError,'frame'):run(e,1,1,0x1000,100)
        with self.assertRaisesRegex(ValueError,'bound'):run(AuthoredEngine(200),1,1,0x1000,100)

class NativeDelayRetainedTests(unittest.TestCase):
    def fixture(self,directory):
        out=Path(directory);exe=out/'dummy.exe';exe.write_bytes(b'authored dummy, never executed')
        checked={str(exe):run_native_delay.digest(exe)}
        record={'checked':checked,'manifest_sha256':'a'*64,'native_verified':True,'executable_sha256':checked[str(exe)]}
        (out/'execution-result-private.json').write_text(json.dumps(record));(out/'execution-seal-private.json').write_text(json.dumps(record))
        return SimpleNamespace(experiment=out,run=False),exe,checked
    def test_real_entry_accepts_retained_identity_without_execution(self):
        with tempfile.TemporaryDirectory() as d:
            args,exe,checked=self.fixture(d)
            with patch.object(run_native_delay,'verify',return_value=(exe,checked,'a'*64)),patch.object(run_native_delay.subprocess,'run',side_effect=AssertionError('must not execute')):
                run_native_delay.run(args)
    def test_replaced_binary_does_not_become_new_success(self):
        with tempfile.TemporaryDirectory() as d:
            args,exe,old=self.fixture(d);exe.write_bytes(b'changed authored dummy');checked={str(exe):run_native_delay.digest(exe)}
            with patch.object(run_native_delay,'verify',return_value=(exe,checked,'a'*64)),patch.object(run_native_delay.subprocess,'run',side_effect=AssertionError('must not execute')):
                with self.assertRaisesRegex(ValueError,'identity'):run_native_delay.run(args)
    def test_changed_input_or_missing_seal_reject(self):
        with tempfile.TemporaryDirectory() as d:
            args,exe,old=self.fixture(d)
            with patch.object(run_native_delay,'verify',return_value=(exe,dict(old,authored='changed'),'a'*64)):
                with self.assertRaises(ValueError):run_native_delay.run(args)
            (Path(d)/'execution-seal-private.json').unlink()
            with patch.object(run_native_delay,'verify',return_value=(exe,old,'a'*64)):
                with self.assertRaisesRegex(ValueError,'incomplete'):run_native_delay.run(args)
    def test_execute_cannot_overwrite_old_attempt(self):
        with tempfile.TemporaryDirectory() as d:
            args,exe,old=self.fixture(d);args.run=True
            with patch.object(run_native_delay,'verify',return_value=(exe,old,'a'*64)),patch.object(run_native_delay.subprocess,'run',side_effect=AssertionError('must not execute')):
                with self.assertRaisesRegex(ValueError,'attempt already'):run_native_delay.run(args)

if __name__=='__main__':unittest.main()
