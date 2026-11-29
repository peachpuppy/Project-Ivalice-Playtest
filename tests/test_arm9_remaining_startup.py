"""Existing authored ARM/Thumb protocol, independent offline multiround checks."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from prepare_authored_port_delay import fixture,BASE
from prepare_native_delay import SourceBoundReference
from prepare_native_sync_cases import key,TOTAL
from ipc_reference import IpcReference
from startup_protocol_reference import investigate
from prepare_startup_protocol_proposal import require_matrix,resource_limits,admitted_kind

def authored_engine(duration=4):
    image,_,_=fixture();e=object.__new__(SourceBoundReference)
    e.arm9=bytes(BASE-0x02000000)+image;e.arm7=image;e.meta={'image_base':BASE,'image_size':len(image)}
    e.mapping={};e.trace=[];e.sealed=set();e.opaque=[{},{}];e.mask=bytearray(TOTAL);e.last_unavailable=None;e.cpu=[]
    e.memory={0x10000000+key(0,BASE+i):v for i,v in enumerate(image)}
    for a in e.memory:e.mask[a-0x10000000]=1
    e.stack_windows=[]
    for c in (0,1):
        regs=list(range(16));regs[4]=1;regs[6]=duration;regs[7]=(BASE+400)|1;regs[8]=0x04000180
        regs[13]=BASE+0x280+0x200*c;regs[14]=BASE+(452 if c else 448);regs[15]=BASE+(320 if c else 256)
        known=[r for r in range(16) if c!=1 or r!=5]
        e.cpu.append({'registers':regs,'known_registers':known,'flags':0xdf,'flags_known':0xf0000000,
          'pending':[[c,regs[14],31,regs[13]]],'pc':regs[15],'steps':0,'stopped':None})
        low=0x10000000+key(c,regs[13]-128);e.stack_windows.append((low,128))
        for a in range(low,low+128):e.memory[a]=0xa5;e.mask[a-0x10000000]=1
    state={'known':0x49504331,'queue':[[17]+[0]*15,[19]+[0]*15],'count':[1,1],'head':[0,0],
      'last_received':[0,0],'control':[0,0],'sync':[0,0],'interrupt_flags':[0x100,0x200],
      'interrupt_enable':[0,0],'master_enable':[0,0],'events':0,'event_limit':4096}
    e.model=IpcReference(state);return e

class RemainingStartupTests(unittest.TestCase):
    def test_real_authored_instructions_complete_both_root_frames(self):
        for first in (0,1):
            for q in (1,2,4):
                r=investigate(authored_engine(),first,q,BASE+400,4096,1024,8)
                self.assertTrue(r['complete'],r['failure']);self.assertEqual(r['protocol_returns'],[True,True])
                self.assertEqual(len(r['requests']),3);self.assertEqual(r['output_count'],[3,3])
                self.assertEqual([p['registers'][4] for p in r['cpu']],[4,4])
                self.assertEqual([p['pending'] for p in r['cpu']],[[],[]]);self.assertNotIn(5,r['cpu'][1]['known_registers'])
    def test_event_and_service_bounds_fail_without_invented_progress(self):
        r=investigate(authored_engine(),0,1,BASE+400,4096,4,8)
        self.assertFalse(r['complete']);self.assertIn('event',r['failure']['reason'])
        r=investigate(authored_engine(),0,1,BASE+400,4096,1024,1)
        self.assertFalse(r['complete']);self.assertIn('request',r['failure']['reason'])
    def test_source_byte_or_unknown_duration_reject(self):
        e=authored_engine();a=0x10000000+key(1,BASE+400);e.memory[a]^=1
        r=investigate(e,1,1,BASE+400,4096,1024,8)
        self.assertFalse(r['complete']);self.assertIn('modified',r['failure']['reason'])
        e=authored_engine();e.cpu[1]['known_registers'].remove(6)
        r=investigate(e,1,1,BASE+400,4096,1024,8)
        self.assertFalse(r['complete']);self.assertIn('unknown',r['failure']['reason'])

class ProtocolProposalTests(unittest.TestCase):
    def reports(self):
        return [{'case':c,'first':f,'quantum':q,'complete':True,'protocol_returns':[True,True],
          'requests':[{} for _ in range(8)],'retired':[None]*2000,'time':2300}
          for c in (0,1) for f in (0,1) for q in (1,2,4)]
    def test_bounded_journal_and_complete_declared_matrix(self):
        reports=self.reports();require_matrix(reports)
        self.assertEqual(resource_limits(reports,430,350),(512,512))
    def test_missing_duplicate_or_incomplete_returns_reject(self):
        reports=self.reports()
        with self.assertRaises(ValueError):require_matrix(reports[:-1])
        reports[-1]=dict(reports[0])
        with self.assertRaises(ValueError):require_matrix(reports)
        reports=self.reports();reports[0]['protocol_returns']=[True,False]
        with self.assertRaises(ValueError):require_matrix(reports)
    def test_request_time_and_event_budget_exhaustion_reject(self):
        reports=self.reports();reports[0]['requests'].pop()
        with self.assertRaises(ValueError):resource_limits(reports,430,350)
        reports=self.reports();reports[0]['time']=4097
        with self.assertRaises(ValueError):resource_limits(reports,430,350)
        with self.assertRaises(ValueError):resource_limits(self.reports(),8193,350)
    def test_supported_status_and_exact_thumb_contract_only(self):
        self.assertEqual(admitted_kind(0xe10f4000),'mrs')
        self.assertEqual(admitted_kind(0xe121f004),'msr')
        with self.assertRaises(ValueError):admitted_kind(0xe129f004)
        self.assertEqual(admitted_kind(0xdf03,True),'port-service')
        with self.assertRaises(ValueError):admitted_kind(0xdf04,True)

if __name__=='__main__':unittest.main()
