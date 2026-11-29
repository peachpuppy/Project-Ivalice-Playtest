"""Authored pending-stop/accounting cases; no original inputs or execution."""
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import sys
import unittest
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from prepare_post_sync_proposal import require_matrix,endpoint,bound_read,check_stack_accesses
import prepare_post_sync_proposal as preparation
from prepare_native_sync_cases import key
from post_sync_reference import duration_derivation

def profile_fixture(root):
    """Complete authored profile entry, with real source and input validators."""
    native=root/'native';native.mkdir()
    expected=native/'expectations-private.json';expected.write_text('{"duration":1}')
    analysis=root/'analysis.json'
    args=SimpleNamespace(private_root=root,analysis=analysis,out=root/'out',source=root/'upstream',stage='profile',profile=None)
    def report(cap):
        effect={'kind':'register_effect','cpu':1,'raw':0xe3a00000|cap,'writes':1,'reads':0,
            'flags_required':0,'flags_known_before':0,'known_after':[0],'result':{0:cap},'known_before':[],'before':{}}
        entry={'registers':[0]*16,'known_registers':[]}
        post={'producer_checkpoint':[{},entry],'duration_derivation':duration_derivation([effect],entry,cap),
            'tail':{'failure':{'reason':'PC API per-call maximum exceeded'},'requests':[],
                'pending_delay':None,'additional_delay_used':0,'events':[],
                'cpu':[{}, {'registers':[cap]+[0]*15,'known_registers':[0]}],'trace':[effect]}}
        data={'reference_snapshot':preparation.capture(preparation.REPO,preparation.ANALYSIS_ROOTS),
            'authored_support_sources':{n:preparation.digest(preparation.public_item(n)) for n in preparation.SUPPORT_NAMES},
            'inputs':{str(expected):hashlib.sha256(expected.read_bytes()).hexdigest()},'external_header_inputs':[],
            'native_experiment':str(native),'profile_status':'CURRENT_CAP_ONLY','analysis_per_call_max':1,'approved_per_call_max':1,
            'reports':[dict(case=c,first=f,quantum=q,producer_ordered_continuation=deepcopy(post))
                for c in (0,1) for f in (0,1) for q in (1,2,4)]}
        return json.dumps(data).encode('utf-8')
    initial,replacement=report(4),report(8);analysis.write_bytes(initial)
    return args,expected,initial,replacement

class PostSyncProposalTests(unittest.TestCase):
    def test_real_profile_positive_binds_same_report_cap_and_hash(self):
        with TemporaryDirectory() as d:
            args,_,initial,_=profile_fixture(Path(d));preparation.prepare(args)
            result=json.loads((args.out/'proposed-profile-private.json').read_bytes())
            self.assertEqual(result['proposed_per_call_max_ticks'],4)
            self.assertEqual(result['source_analysis_sha256'],hashlib.sha256(initial).hexdigest())
            self.assertEqual(result['inputs'][str(args.analysis.resolve())],result['source_analysis_sha256'])
    def profile_replacement(self,after_initial_read):
        with TemporaryDirectory() as d:
            args,expected,_,replacement=profile_fixture(Path(d));changed=[]
            original_bytes=Path.read_bytes;original_text=Path.read_text
            trigger=args.analysis if after_initial_read else expected
            def replace(p,value):
                if p==trigger and not changed:
                    args.analysis.write_bytes(replacement);changed.append(True)
                return value
            def read_bytes(p,*a,**kw):return replace(p,original_bytes(p,*a,**kw))
            def read_text(p,*a,**kw):return replace(p,original_text(p,*a,**kw))
            with patch.object(Path,'read_bytes',autospec=True,side_effect=read_bytes),\
                 patch.object(Path,'read_text',autospec=True,side_effect=read_text):
                with self.assertRaisesRegex(ValueError,'analysis input changed|analysis changed'):
                    preparation.prepare(args)
            self.assertEqual(changed,[True]);self.assertFalse(args.out.exists())
    def test_real_profile_replacement_between_capture_and_hash_rejects(self):
        self.profile_replacement(True)
    def test_real_profile_later_replacement_rejects_before_publication(self):
        self.profile_replacement(False)
    def test_bound_json_and_binary_use_only_the_bytes_whose_hash_matched(self):
        for binary in (False,True):
            with self.subTest(binary=binary),TemporaryDirectory() as d:
                root=Path(d);path=root/'bound.json';initial=b'{"value":4}';replacement=b'{"value":8}'
                path.write_bytes(initial);expected=hashlib.sha256(initial).hexdigest();reads=[]
                original_bytes=Path.read_bytes;original_text=Path.read_text
                def replace(p,value):
                    if p==path:
                        reads.append(True);path.write_bytes(replacement if len(reads)==1 else initial)
                    return value
                def read_bytes(p,*a,**kw):return replace(p,original_bytes(p,*a,**kw))
                def read_text(p,*a,**kw):return replace(p,original_text(p,*a,**kw))
                with patch.object(Path,'read_bytes',autospec=True,side_effect=read_bytes),\
                     patch.object(Path,'read_text',autospec=True,side_effect=read_text):
                    result=bound_read(root,path,{str(path):expected},binary)
                self.assertEqual(result,initial if binary else {'value':4})
                self.assertEqual(len(reads),1)
    def row(self):
        frames=[[1,500,31,4096]];regs=[0]*16;regs[0]=100;regs[13]=4096;regs[14]=500;regs[15]=400
        p={'active':True,'cpu':1,'request_pc':400,'continuation':402,'deadline':120,'entered_at':20,
            'input':100,'frames':frames,'depth':1,'sp':4096,'lr':500,'control':255}
        tail={'pending_delay':p,'blocked':[False,True],'requests':[{'time':20,'input':100,'frames':deepcopy(frames)}],
            'events':[[3,1,400,100,1,20]],'additional_delay_used':100,
            'cpu':[{'steps':110},{'pc':400,'registers':regs,'flags':255,'known_registers':[0,13,14,15],'pending':deepcopy(frames),'steps':31}],
            'memory_ops':[9,3]}
        return {'start_accounting':{'now':1000,'turns':900,'cpu_steps':[100,800],'memory_ops':[10,20],
            'history_events':410,'delay_used':9},'producer_ordered_continuation':{'prefix_steps':45,'time':141,
                'retired':[[0,1]]*141,'prefix_trace':[],'events':[[3,1,400,100,1,65]],'tail':tail}}
    def test_midwait_rebases_every_clock_without_completing_request(self):
        row=self.row();before=deepcopy(row);e=endpoint(row)
        self.assertEqual(e['now'],1141);self.assertEqual(e['pending']['deadline'],1165);self.assertEqual(e['pending']['entered_at'],1065)
        self.assertEqual(e['turns'],1041);self.assertEqual(e['cpu_steps'],[210,831]);self.assertEqual(e['memory_ops'],[19,23])
        self.assertEqual(e['whole_history_events'],411);self.assertEqual(e['delay_used'],109)
        self.assertEqual(e['events'],[[3,1,400,100,1,1065]]);self.assertEqual(e['blocked'],[False,True]);self.assertEqual(row,before)
    def test_elapsed_deadline_frame_and_event_forgery_reject(self):
        for kind in ('deadline','frame','input','completion','begin','journal'):
            r=self.row();t=r['producer_ordered_continuation']['tail']
            if kind=='deadline':t['pending_delay']['deadline']=119
            elif kind=='frame':t['cpu'][1]['pending'][0][1]+=4
            elif kind=='input':t['cpu'][1]['known_registers'].remove(0)
            elif kind=='completion':t['events'].append([4,1,400,402,0,120])
            elif kind=='begin':t['events'][0][3]+=1
            else:r['start_accounting']['history_events']=512
            with self.subTest(kind=kind),self.assertRaises(ValueError):endpoint(r)
    def test_matrix_must_cover_both_cases_orders_and_quanta(self):
        reports=[{'case':c,'first':f,'quantum':q} for c in (0,1) for f in (0,1) for q in (1,2,4)]
        require_matrix(reports)
        with self.assertRaises(ValueError):require_matrix(reports[:-1])
        reports[-1]=dict(reports[0])
        with self.assertRaises(ValueError):require_matrix(reports)
    def test_bound_input_cannot_be_added_by_hashing_todays_file(self):
        with TemporaryDirectory() as d:
            root=Path(d);path=root/'dummy.json';path.write_text('{}')
            with patch('prepare_post_sync_proposal.private_digest',side_effect=AssertionError('read before required identity')):
                with self.assertRaisesRegex(ValueError,'identity'):bound_read(root,path,{})
    def test_stack_accesses_use_physical_identity_and_actual_boundaries(self):
        base=0x02010000;low=0x10000000+key(0,base)
        trace=[{'kind':'instruction','cpu':0,'raw':0xe92d4010},
            {'kind':'write','cpu':0,'physical_address':low,'width':4}]
        check_stack_accesses(trace,[(base,base+32),(base,base+32)])
        trace[-1]['physical_address']=low+32
        with self.assertRaisesRegex(ValueError,'stack access'):check_stack_accesses(trace,[(base,base+32),(base,base+32)])

if __name__=='__main__':unittest.main()
