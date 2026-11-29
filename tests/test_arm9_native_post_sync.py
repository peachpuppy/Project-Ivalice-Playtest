"""Authored admission/termination checks, no original data or native execution."""
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_native_post_sync as preparation
from run_native_post_sync import successful,abi_matches
from test_arm9_remaining_startup import authored_engine,BASE

def authored_entry(root):
    old=root/'native-protocol-20261102-01/expectations-private.json';old.parent.mkdir()
    analysis=root/'post-sync-proposed-cap-20261102-02/post-sync-private.json';analysis.parent.mkdir()
    reports=[];rows=[];expected=[]
    for c in (0,1):
        for f in (0,1):
            for q in (1,2,4):
                identity={'case':c,'first':f,'quantum':q};retired=[[0,0]]*141
                expected.append(dict(identity,trace=[],cpu=[{},{}]))
                reports.append(dict(identity,producer_ordered_continuation={'retired':retired,'events':[],
                    'prefix_steps':45,'prefix_trace':[],'tail':{'trace':[]}}))
                rows.append(dict(identity,retired=retired,endpoint={'events':[],'cpu':[{},{}]},
                    start_accounting={'now':0},stop_instruction={'pc':0},limits={'additional_steps_per_cpu':4096,
                    'additional_turns':4096,'additional_logical_ticks':4096,'additional_requests':1,'additional_delay_budget':4,
                    'world_batch':256,'journal_lifetime':512,'ipc_lifetime':512,'process_timeout_seconds':40}))
    old.write_text(json.dumps({'reports':expected,'checkpoint':str(root/'checkpoint')}))
    snapshot=preparation.capture(preparation.REPO,('tools/inspect_post_sync.py',))
    analysis.write_text(json.dumps({'reports':reports,'reference_snapshot':snapshot,'external_header_inputs':[]}))
    p={'status':'PREPARE_ONLY_REQUIRES_REVIEW_AND_OWNER_APPROVAL','original_generation_build_execution':False,
        'new_original_bank_identities':None,'reference_snapshot':preparation.capture(preparation.REPO,preparation.PROPOSAL_ROOTS),
        'authored_support_sources':{n:preparation.digest(preparation.public_item(n)) for n in preparation.SUPPORT_NAMES},
        'inputs':{str(n):hashlib.sha256(n.read_bytes()).hexdigest() for n in (old,analysis)},
        'schedules':rows,'analysis_reference_snapshot':snapshot,'profile':{'proposed_per_call_max_ticks':4}}
    proposal=root/'proposal.json';proposal.write_text(json.dumps(p))
    args=SimpleNamespace(private_root=root,saved_root=root,checkpoint=root/'checkpoint',out=root/'out',
        source=root/'upstream',proposal=proposal,readiness_archive=root/'archive')
    return args,p

class NativePostSyncAdmissionTests(unittest.TestCase):
    def test_abi_accepts_crlf_without_accepting_changed_declarations(self):
        expected='extern unsigned counter[2];\nextern unsigned pc;\n'
        self.assertTrue(abi_matches(expected.encode(),expected))
        self.assertTrue(abi_matches(expected.replace('\n','\r\n').encode(),expected))
        self.assertFalse(abi_matches(expected.replace('counter[2]','counter[1]').encode(),expected))
        self.assertFalse(abi_matches(expected.replace('unsigned pc','unsigned *pc').encode(),expected))
    def test_private_case_emitter_keeps_boolean_fields_valid_c_and_original_modes(self):
        engine=authored_engine();states=deepcopy(engine.cpu);sp=states[1]['registers'][13]
        pc=BASE+16;value=4;trace=[{'kind':'instruction','cpu':1,'pc':pc,'raw':0xe1d100b0,'mode':'arm'},
            {'kind':'read','cpu':1,'pc':pc,'physical_address':0x10000700,'width':2,'value':value},
            {'kind':'register_effect','cpu':1,'pc':pc,'writes':1,'result':{'0':value}}]
        pending={'active':True,'depth':1,'sp':sp,'lr':states[1]['registers'][14],'control':255,
            'frames':states[1]['pending'],'deadline':1100,'entered_at':1000}
        row={'case':0,'first':0,'quantum':1,'start_accounting':{'now':1000,'turns':20,'cpu_steps':[7,8],
                'memory_ops':[1,2],'delay_used':9,'history_events':410},
            'endpoint':{'cpu':states,'events':[],'pending':pending},'producer_cpu':states,'start':states,
            'producer_retired':[],'retired':[[1,pc]],'additional_time':1,'additional_memory_ops':[0,1],
            'ipc':engine.model.s,'consumer_reads':[trace[1]],'producer_target':{},'stop_instruction':{'pc':BASE+20}}
        analysis={'case':0,'first':0,'quantum':1,'producer_ordered_continuation':{'prefix_trace':[],
            'tail':{'trace':trace,'events':[]},'events':[]}}
        data={'post_sync_proposal':{'schedules':[row],'profile':{'proposed_per_call_max_ticks':100}},
            'post_sync_analysis':{'reports':[analysis]}}
        source=preparation.emit_post_cases(data)
        self.assertNotIn('Trueu',source);self.assertNotIn('Falseu',source)
        self.assertIn('const IvnPostSyncCase ivn_post_sync_cases[]=',source)
        self.assertIn('post_retired_0[]={{1u,%du}}'%pc,source)
    def test_real_expectations_entry_captures_complete_authored_inputs(self):
        with TemporaryDirectory() as d:
            args,p=authored_entry(Path(d));preparation.expectations(args)
            data=json.loads((args.out/'expectations-private.json').read_bytes())
            preparation.verify_record(preparation.REPO,data,args.private_root)
            self.assertEqual(len(data['reports']),12);self.assertEqual(data['bounds']['requests'],1)
            self.assertEqual(data['approved_proposal_sha256'],hashlib.sha256(args.proposal.read_bytes()).hexdigest())
    def test_real_entry_rejects_incomplete_sources_matrix_and_relaxed_limits(self):
        for mutation in ('reference','support','matrix','limit','checkpoint'):
            with self.subTest(mutation=mutation),TemporaryDirectory() as d:
                args,p=authored_entry(Path(d))
                if mutation=='reference':p['reference_snapshot']['sources'].pop(next(iter(p['reference_snapshot']['sources'])))
                elif mutation=='support':p['authored_support_sources'].pop(next(iter(p['authored_support_sources'])))
                elif mutation=='matrix':p['schedules'].pop()
                elif mutation=='limit':p['schedules'][0]['limits']['additional_requests']=2
                else:args.checkpoint=args.private_root/'wrong-checkpoint'
                args.proposal.write_text(json.dumps(p))
                with self.assertRaises(ValueError):preparation.expectations(args)
                self.assertFalse((args.out/'expectations-private.json').exists())
    def test_real_entry_rejects_input_replacement_without_mocked_validators(self):
        with TemporaryDirectory() as d:
            args,p=authored_entry(Path(d));args.proposal.write_bytes(args.proposal.read_bytes()+b' ')
            original=Path.read_bytes;changed=[]
            def read(path,*a,**kw):
                value=original(path,*a,**kw)
                if path==args.proposal and not changed:
                    args.proposal.write_bytes(value+b' ');changed.append(True)
                return value
            with patch.object(Path,'read_bytes',autospec=True,side_effect=read):
                with self.assertRaisesRegex(ValueError,'approved private evidence changed|historical private identity changed|bound private input changed'):
                    preparation.expectations(args)
            self.assertTrue(changed);self.assertFalse((args.out/'expectations-private.json').exists())
    def test_runner_requires_every_stage_and_exact_success_matrix(self):
        from test_arm9_post_sync_result_review import complete_log
        complete=complete_log()
        self.assertTrue(successful(complete,0,False,True))
        for output,code,timeout,stable in ((complete,2,False,True),(complete,0,True,True),(complete,0,False,False),
                (complete.replace('NATIVE_POST_SYNC_CASE_PASS case=0 first=0 quantum=1 steps=141 history=426 pending=1\n','',1),0,False,True),
                (complete.replace('NATIVE_DELAY_CASE_PASS case=0 first=0 quantum=1 continued_steps=300\n',''),0,False,True)):
            self.assertFalse(successful(output,code,timeout,stable))

if __name__=='__main__':unittest.main()
