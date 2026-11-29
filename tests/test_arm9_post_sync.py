"""Authored restoration/permissions controls; no private evidence or native code."""
from copy import deepcopy
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from post_sync_reference import apply_effects,restore,seal_trace,seek_producer,PostSyncReference,prefix_events,duration_derivation,BASE as PHYSICAL
from native_arm_admission import metadata
from startup_protocol_reference import investigate
from prepare_native_sync_cases import key
from test_arm9_remaining_startup import authored_engine,BASE

class PostSyncReferenceTests(unittest.TestCase):
    def test_unknown_saved_value_stays_opaque_when_restored(self):
        e=authored_engine();a=PHYSICAL+key(1,e.cpu[1]['registers'][13]-4)
        apply_effects(e,[{'kind':'opaque_stack_write','cpu':1,'physical_address':a,'width':4}])
        self.assertEqual(list(e.mask[a-PHYSICAL:a-PHYSICAL+4]),[2]*4)
        self.assertTrue(all(a+j not in e.memory and a+j in e.opaque[1] for j in range(4)))
        apply_effects(e,[{'kind':'write','cpu':1,'physical_address':a,'width':4,'value':0x12345678}])
        self.assertEqual(list(e.mask[a-PHYSICAL:a-PHYSICAL+4]),[1]*4)
        self.assertTrue(all(a+j not in e.opaque[1] for j in range(4)))
    def test_executed_words_and_call_return_continuations_seal(self):
        e=authored_engine();pc=BASE+256
        seal_trace(e,[{'kind':'instruction','cpu':0,'pc':pc,'mode':'arm'},
            {'kind':'boundary','cpu':0,'event':{'kind':1,'target':BASE+32,'registers':[0]*14+[pc+4,0]}}])
        for target in (pc,BASE+32,pc+4):
            self.assertTrue(all(PHYSICAL+key(0,target+j) in e.sealed for j in range(4)))
        with self.assertRaisesRegex(ValueError,'sealed'):
            apply_effects(e,[{'kind':'write','cpu':0,'physical_address':PHYSICAL+key(0,pc+4),'width':4,'value':0}])
    def test_restoration_keeps_unavailable_registers_and_flags_unavailable(self):
        e=authored_engine();states=deepcopy(e.cpu);states[1]['known_registers'].remove(0);states[1]['flags_known']=0
        r={'complete':True,'protocol_returns':[True,True],'cpu':states,'trace':[]}
        restore(e,{'trace':[]},r,BASE+400)
        self.assertNotIn(0,e.cpu[1]['known_registers']);self.assertEqual(e.cpu[1]['flags_known'],0)
        self.assertEqual([p['steps'] for p in e.cpu],[0,0]);self.assertEqual(e.cpu[1]['pending'],states[1]['pending'])
    def test_invalid_entry_or_unknown_image_bytes_reject(self):
        for change in ('mode','sp','image'):
            with self.subTest(change=change):
                e=authored_engine();states=deepcopy(e.cpu)
                if change=='mode':states[0]['flags']=(states[0]['flags']&~31)|19
                elif change=='sp':states[0]['known_registers'].remove(13)
                else:
                    a=PHYSICAL+key(0,states[0]['pc']);e.memory.pop(a);e.mask[a-PHYSICAL]=0
                with self.assertRaises(ValueError):restore(e,{'trace':[]},{'complete':True,'protocol_returns':[True,True],'cpu':states,'trace':[]},BASE+400)
    def test_width_and_physical_extent_reject(self):
        e=authored_engine()
        for address,width in ((PHYSICAL-1,4),(PHYSICAL,3)):
            with self.assertRaises(ValueError):apply_effects(e,[{'kind':'write','cpu':0,'physical_address':address,'width':width,'value':0}])
    def producer(self):
        e=authored_engine();pc=BASE+224;words=[0xe3a0102a,0xe1c010b0,0xe12fff1e];image=bytearray(e.arm9)
        for i,w in enumerate(words):
            for j,v in enumerate(w.to_bytes(4,'little')):
                image[pc-0x02000000+4*i+j]=v;a=PHYSICAL+key(0,pc+4*i+j);e.memory[a]=v;e.mask[a-PHYSICAL]=1
        e.arm9=bytes(image);e.cpu[0]['pc']=e.cpu[0]['registers'][15]=pc;e.cpu[0]['registers'][0]=BASE+0x700
        return e,PHYSICAL+key(0,BASE+0x700)
    def test_held_peer_producer_is_real_authored_store_not_supplied_value(self):
        e,a=self.producer();peer=deepcopy(e.cpu[1]);r=seek_producer(e,0,a,2,8)
        self.assertTrue(r['produced']);self.assertEqual(r['value'],42);self.assertEqual(len(r['retired']),2)
        self.assertEqual(e.cpu[1],peer);self.assertFalse(r['real_chronology_proved'])
        self.assertEqual([x['value'] for x in e.trace if x['kind']=='write'],[42])
    def test_producer_limits_unknown_inputs_and_preknown_target_reject(self):
        e,a=self.producer();r=seek_producer(e,0,a,2,1)
        self.assertFalse(r['produced']);self.assertIn('bound',r['reason']);self.assertEqual(e.mask[a-PHYSICAL],0)
        e,a=self.producer();e.cpu[0]['known_registers'].remove(0);r=seek_producer(e,0,a,2,8)
        self.assertFalse(r['produced']);self.assertIn('unknown',r['reason'])
        e,a=self.producer();e.mask[a-PHYSICAL:a-PHYSICAL+2]=b'\1\1';e.memory[a]=e.memory[a+1]=0
        with self.assertRaises(ValueError):seek_producer(e,0,a,2,8)
    def exchange(self,raw=0xe1021090):
        base=authored_engine();e=object.__new__(PostSyncReference);e.__dict__.update(base.__dict__)
        pc=BASE+112;image=bytearray(e.arm9)
        for j,v in enumerate(raw.to_bytes(4,'little')):
            image[pc-0x02000000+j]=v;a=PHYSICAL+key(0,pc+j);e.memory[a]=v;e.mask[a-PHYSICAL]=1
        e.arm9=bytes(image);e.cpu[0]['pc']=e.cpu[0]['registers'][15]=pc;e.cpu[0]['registers'][0]=0x11223344;e.cpu[0]['registers'][2]=BASE+0x700
        e.cpu[0]['flags_known']=0
        a=PHYSICAL+key(0,BASE+0x700)
        for j,v in enumerate((0xa1b2c3d4).to_bytes(4,'little')):e.memory[a+j]=v;e.mask[a+j-PHYSICAL]=1
        return e,a
    def test_independent_exchange_word_byte_and_same_register_expectations(self):
        for raw,rd,expected,width in ((0xe1021090,1,0xa1b2c3d4,4),(0xe1421090,1,0xd4,1),(0xe1020090,0,0xa1b2c3d4,4)):
            e,a=self.exchange(raw);peer=deepcopy(e.cpu[1]);flags=(e.cpu[0]['flags'],e.cpu[0]['flags_known'])
            self.assertEqual(e.step(0),'progress');self.assertEqual(e.cpu[0]['registers'][rd],expected)
            self.assertEqual([e.memory[a+j] for j in range(4)],[0x44,0x33,0x22,0x11] if width==4 else [0x44,0xc3,0xb2,0xa1])
            self.assertEqual(e.cpu[1],peer);self.assertEqual((e.cpu[0]['flags'],e.cpu[0]['flags_known']),flags)
    def test_exchange_rejections_are_not_successful_instructions(self):
        for kind in ('unknown','opaque','unaligned','code','source'):
            e,a=self.exchange();p=e.cpu[0]
            if kind=='unknown':e.memory.pop(a);e.mask[a-PHYSICAL]=0
            elif kind=='opaque':e.memory.pop(a);e.mask[a-PHYSICAL]=2;e.opaque[0][a]='unresolved'
            elif kind=='unaligned':p['registers'][2]+=1
            elif kind=='code':e.sealed.add(a)
            else:p['known_registers'].remove(0)
            before=(deepcopy(p['registers']),deepcopy(e.memory),list(p['pending']))
            self.assertNotEqual(e.step(0),'progress');self.assertEqual(p['steps'],0)
            self.assertEqual((p['registers'],e.memory,p['pending']),before)
    def test_exchange_exact_encoding_and_supported_register_subset(self):
        self.assertEqual(metadata(0xe1021090)['kind'],'exchange');self.assertEqual(metadata(0xe1421090)['memory_width'],1)
        for raw in (0xe10f1090,0xe102f090,0xe102109d,0xe1011090,0xf1021090):
            with self.assertRaises(ValueError):metadata(raw)
    def test_declared_stops_require_exact_existing_frames_not_current_helper(self):
        e=authored_engine();roots=[deepcopy(p['pending'][-1]) for p in e.cpu];depths=[1,1]
        r=investigate(e,0,1,BASE+400,4096,1024,8,stop_frames=roots,stop_depths=depths)
        self.assertTrue(r['complete']);self.assertEqual(r['root_frames'],roots)
        e=authored_engine();roots[0][1]+=4
        with self.assertRaises(ValueError):investigate(e,0,1,BASE+400,4096,1024,8,stop_frames=roots,stop_depths=depths)
        with self.assertRaises(ValueError):investigate(e,0,1,BASE+400,stop_frames=roots)
    def test_prefix_boundary_uses_observed_instruction_pc(self):
        e={'kind':'boundary','cpu':0,'event':{'kind':1,'target':BASE+32,'registers':[0]*14+[BASE+4,0]}}
        self.assertEqual(prefix_events([{'kind':'instruction','cpu':0,'pc':BASE},e]),[[0,0,BASE,BASE+32,BASE+4,0]])
        with self.assertRaises(ValueError):prefix_events([e])
    def at_service(self,duration=4):
        e=authored_engine();p=e.cpu[1];p['pc']=p['registers'][15]=BASE+400;p['registers'][0]=duration;p['flags']|=32
        return e
    def test_cap_plus_one_and_aggregate_reject_before_request_mutation(self):
        for cap,budget,events,reason in ((3,4,32,'per-call'),(4,3,32,'cumulative'),(4,4,1,'event capacity')):
            e=self.at_service();before=deepcopy(e.cpu);device=deepcopy(e.model.s)
            r=investigate(e,1,1,BASE+400,64,events,1,per_call_max=cap,delay_budget=budget)
            self.assertIn(reason,r['failure']['reason']);self.assertEqual(e.cpu,before);self.assertEqual(e.model.s,device)
            self.assertEqual(r['requests'],[]);self.assertEqual(r['events'],[]);self.assertEqual(r['retired'],[])
            self.assertEqual(r['additional_delay_used'],0);self.assertIsNone(r['pending_delay']);self.assertEqual(e.trace,[])
    def test_exact_cap_request_and_midwait_stop_keep_full_pending_state(self):
        e=self.at_service(20);e.cpu[0]['known_registers'].remove(8);before=deepcopy(e.cpu[1])
        r=investigate(e,1,1,BASE+400,64,32,1,per_call_max=20,delay_budget=20)
        self.assertEqual(len(r['requests']),1);self.assertEqual(r['time'],1);self.assertEqual(r['additional_delay_used'],20)
        self.assertEqual(r['blocked'],[False,True]);self.assertEqual(r['pending_delay']['deadline'],20)
        self.assertEqual(r['pending_delay']['continuation'],BASE+402);self.assertEqual(r['pending_delay']['frames'],before['pending'])
        self.assertEqual(e.cpu[1]['registers'],before['registers']);self.assertEqual(e.cpu[1]['flags_known'],before['flags_known'])
        self.assertEqual(e.cpu[1]['steps'],1);self.assertEqual([x[0] for x in r['events']],[3])
    def test_invalid_explicit_cap_cannot_disable_admission(self):
        for cap in (0,-1,True,0x80000000):
            with self.assertRaises(ValueError):investigate(self.at_service(),1,1,BASE+400,per_call_max=cap)
    def test_duration_dynamic_definitions_match_known_immediate_and_shift(self):
        base=authored_engine();e=object.__new__(PostSyncReference);e.__dict__.update(base.__dict__);pc=BASE+112;image=bytearray(e.arm7)
        for i,w in enumerate((0xe3a00010,0xe1a00120)):
            for j,v in enumerate(w.to_bytes(4,'little')):
                image[112+4*i+j]=v;a=PHYSICAL+key(1,pc+4*i+j);e.memory[a]=v;e.mask[a-PHYSICAL]=1
        e.arm7=bytes(image);e.cpu[1]['pc']=e.cpu[1]['registers'][15]=pc;entry=deepcopy(e.cpu[1])
        self.assertEqual(e.step(1),'progress');self.assertEqual(e.step(1),'progress')
        proof=duration_derivation(e.trace,entry,4);self.assertEqual(len(proof['nodes']),2)
        with self.assertRaises(ValueError):duration_derivation(e.trace,entry,5)
        bad=deepcopy(e.trace)
        for x in bad:
            if x['kind']=='register_effect' and x['pc']==pc:x['result'][0]=17
        with self.assertRaisesRegex(ValueError,'def-use'):duration_derivation(bad,entry,4)

if __name__=='__main__':unittest.main()
