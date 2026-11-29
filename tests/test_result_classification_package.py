"""Authored profile, disabled-entry metadata and no-launch controls."""
from pathlib import Path
import contextlib
import hashlib
import io
import json
import subprocess
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest import mock

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import result_classification_profile as profile
import prepare_native_result_classification as preparation
import check_native_result_classification as driver
import run_native_result_classification as run_driver
import result_classification_attempt as attempt_control
sys.path.insert(0,str(ROOT/'tests'))
from test_caller_exchange_driver import approved as authored_approved, transcript as producer_transcript


def source_record():
    return {'entry':0x1000,'words':[0xe1b06000,0x1a00000d],
            'stop':[{'pc':0x1008,'word':0xe3500000,'dispatched':False},
                    {'pc':0x1040,'word':0xe3500000,'dispatched':False}]}


def authored_control():
    nonce='0'*64;raw=('IVALICE_CLASSIFICATION_ATTEMPT_V1 '+nonce+'\n').encode('ascii')
    return {'schema':1,'path':attempt_control.CONTROL_NAME,'nonce':nonce,
            'initial_prefix_sha256':hashlib.sha256(raw).hexdigest()}


def classification_transcript(model):
    import re
    lines=[]
    for line in producer_transcript(model).decode().splitlines():
        lines.append(line)
        if not line.startswith('NATIVE_CALLER_EXCHANGE_CASE_PASS '):continue
        values=list(map(int,re.findall(r'=([0-9]+)',line)))
        c,f,q,fixture,_,_,_,history,now,deadline,steps0,steps1,_=values
        lines.append('NATIVE_RESULT_CLASSIFICATION_ENTRY_PASS case=%d first=%d quantum=%d fixture=%d old=219 history=%d now=%d deadline=%d pending=1'%(c,f,q,fixture,history,now,deadline))
        lines.append('NATIVE_RESULT_CLASSIFICATION_CASE_PASS case=%d first=%d quantum=%d fixture=%d retired=2 data=0 events=0 history=%d now=%d deadline=%d cpu0_steps=%d cpu1_steps=%d witness=full pending=1'%(c,f,q,fixture,history,now+2,deadline,steps0+2,steps1))
    return ('\n'.join(lines+[run_driver.FINAL])+'\n').encode()


class PackageTests(unittest.TestCase):
    def test_fixed_profile_and_independent_paths(self):
        p=profile.derive(source_record())
        self.assertEqual(p['destination'],6)
        self.assertEqual(p['metadata'][0]['flags_required'],0)
        self.assertEqual(p['metadata'][1]['flags_required'],0x40000000)
        self.assertEqual(p['path_vectors'][:2],[[0,0x2b8d664c],[0x12345678,0xc20f4d84]])
        for fault in range(7):
            bad=source_record()
            if fault==0:bad['words'][0]^=1<<20
            if fault==1:bad['words'][0]|=1<<7
            if fault==2:bad['words'][1]|=1<<24
            if fault==3:bad['words'][1]^=1<<28
            if fault==4:bad['stop'][1]['pc']=bad['stop'][0]['pc']
            if fault==5:bad['stop'][0]['dispatched']=True
            if fault==6:bad['entry']=True
            with self.assertRaises(ValueError):profile.derive(bad)

    def test_metadata_admission_never_claims_live_gate(self):
        record=driver.admission({'synthetic':'f'*64},'a'*64,Path('authored-only.exe'),control=authored_control())
        self.assertEqual(record['run_gate'],'disabled')
        self.assertEqual(record['live_gate'],'UNSATISFIED')
        self.assertFalse(record['original_execution'] or record['original_run_authorized'])
        self.assertEqual(record['scope']['schedules'],48)
        self.assertEqual(record['scope']['process_seconds'],40)
        self.assertEqual(record['scope']['additional_steps'],2)

    def test_no_run_argument_cannot_reach_verifier(self):
        with mock.patch.object(sys,'argv',['metadata','--private-root','synthetic','--source','synthetic',
                                         '--experiment','synthetic','--run']), \
                mock.patch.object(preparation,'verify',side_effect=AssertionError('must not verify/launch')), \
                contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit):driver.main()

    def test_complete_producer_prefix_preserved(self):
        old=(ROOT/'tests/native_caller_exchange_harness.c').read_text()
        new=(ROOT/'tests/native_result_classification_harness.c').read_text()
        old_body=old.split('static IvnResult continue_actual(',1)[1].split('    ++caller_exchange_completed;',1)[0]
        new_body=new.split('static IvnResult continue_actual(',1)[1].split('    const IvnArmBridge producer_bridge=*b;',1)[0]
        self.assertEqual(new_body,old_body)
        self.assertIn('IvnArmBridge classification_bridge=producer_bridge;',new)
        self.assertIn('memcmp(b,&producer_bridge,sizeof(producer_bridge))',new)

    def test_dependency_groups_and_unknown_options(self):
        raw='^C:/AUTHORED/A.C\nC:/AUTHORED/runtime_arm.h\n^C:/AUTHORED/B.C\nC:/AUTHORED/runtime_arm.h\n'.encode('utf-16')
        self.assertEqual(set(preparation.dependency_groups(raw)),{'c:/authored/a.c','c:/authored/b.c'})
        for text in ['header-without-source\n','^a.c\n\n','^a.c\n^a.c\n','^a.c|b.c\n']:
            with self.assertRaises(ValueError):preparation.dependency_groups(text.encode('utf-16'))

    def test_two_outcome_complete_log_and_counter_rejects(self):
        model=authored_approved();raw=classification_transcript(model)
        rows=run_driver.exact_outcomes(raw,model)
        self.assertEqual(len(rows['classification']),48)
        for changed in [raw.replace(b'retired=2 data=0 events=0',b'retired=3 data=0 events=0',1),
                        raw.replace(b'witness=full pending=1',b'witness=none pending=1',1),
                        raw.replace(b'NATIVE_RESULT_CLASSIFICATION_ENTRY_PASS',b'INCOMPLETE',1),
                        raw[:-1],raw+b'extra\n']:
            self.assertFalse(run_driver.assessment(changed,0,False,True,model)[0])
        self.assertFalse(run_driver.assessment(raw,0,True,True,model)[0])
        self.assertFalse(run_driver.assessment(raw,86,False,True,model)[0])

    def test_guarded_xml_is_distinct_from_disabled(self):
        from test_native_record_clear import authored_compiler_project
        raw=authored_compiler_project(['C:/authored/only.c'],'e'*64).replace(b'IVNC_',b'IVNR_')
        preparation.validate_guarded_entry(raw,'e'*64)
        with self.assertRaises(ValueError):preparation.validate_disabled_entry(raw,'e'*64)
        with self.assertRaises(ValueError):preparation.validate_guarded_entry(raw,'a'*64)

    def test_every_project_reference_is_owned_before_dedup_or_read(self):
        directory=ROOT/'build/authored-project-reference-control'
        roles={'bridge','bank'};valid=directory/'bridge.vcxproj'
        expected_sources={'bridge':{'authored-bridge.c'},'bank':{'authored-bank.c'}}
        original_union=set().union(*expected_sources.values())
        # Pure authored path metadata: never resolve/probe a foreign directory
        # and never acquire a project. Even an already-seen role must validate.
        with mock.patch.object(Path,'resolve',autospec=True,side_effect=lambda path:path) as resolve, \
             mock.patch.object(Path,'read_bytes',side_effect=AssertionError('no acquisition')):
            seen={preparation.validated_project_reference(valid,directory,roles)[0]}
            self.assertIn(preparation.validated_project_reference(valid,directory,roles)[0],seen)
            for foreign in (directory.parent/'foreign/bridge.vcxproj',directory/'bridge.txt',
                            directory/'../foreign/bridge.vcxproj',directory/'unknown.vcxproj'):
                resolve.reset_mock()
                with self.assertRaises(ValueError):preparation.validated_project_reference(foreign,directory,roles)
                self.assertEqual(resolve.call_count,0)
                self.assertEqual(set().union(*expected_sources.values()),original_union)
        def redirected(path):
            return directory.parent/'foreign/bridge.vcxproj' if path==valid else path
        with mock.patch.object(Path,'resolve',autospec=True,side_effect=redirected), \
             mock.patch.object(Path,'read_bytes',side_effect=AssertionError('no acquisition')):
            with self.assertRaises(ValueError):preparation.validated_project_reference(valid,directory,roles)

    def launch_fixture(self,directory):
        root=Path(directory).resolve();out=root/'candidate';control=attempt_control.initialize_new_candidate(out)
        image=out/'authored-dummy.exe';image.write_bytes(b'authored dummy; never launched')
        manifest=out/preparation.MANIFEST
        manifest.write_text(json.dumps({'attempt_control':control}),encoding='utf-8')
        checked={str(image):hashlib.sha256(image.read_bytes()).hexdigest()};token=hashlib.sha256(manifest.read_bytes()).hexdigest()
        admission=out/'admission-frozen-private.json'
        admission.write_text(json.dumps(driver.admission(checked,token,image,'guarded',control)),encoding='utf-8')
        args=SimpleNamespace(private_root=root,experiment=out,source=root/'unused',entry_gate='guarded',
            run=False,reviewed_admission_sha256=hashlib.sha256(admission.read_bytes()).hexdigest())
        return args,(image,checked,token,authored_approved())

    def test_default_and_wrong_review_do_not_launch(self):
        with TemporaryDirectory() as directory:
            args,binding=self.launch_fixture(directory)
            with mock.patch.object(preparation,'verify',return_value=binding), \
                 mock.patch.object(run_driver.subprocess,'run',side_effect=AssertionError('no process')) as process, \
                 mock.patch('builtins.print'):
                run_driver.execute(args)
                args.run=True;args.reviewed_admission_sha256='b'*64
                with self.assertRaises(ValueError):run_driver.execute(args)
                args.entry_gate='disabled'
                with self.assertRaises(ValueError):run_driver.execute(args)
                self.assertEqual(process.call_count,0)
                self.assertFalse((args.experiment/'execution-seal-private.json').exists())

    def test_one_sealed_mock_launch_and_saved_outcome(self):
        with TemporaryDirectory() as directory:
            args,binding=self.launch_fixture(directory)
            def launch(command,**kwargs):
                self.assertTrue((args.experiment/'execution-seal-private.json').is_file())
                self.assertEqual(sync.call_count,1)
                self.assertEqual(command,[str(binding[0]),run_driver.ENTRY_ARGUMENT,binding[2]])
                self.assertEqual(kwargs['timeout'],40)
                kwargs['stdout'].write(classification_transcript(binding[3]))
                return SimpleNamespace(returncode=0)
            with mock.patch.object(preparation,'verify',return_value=binding), \
                 mock.patch.object(run_driver.subprocess,'run',side_effect=launch) as process, \
                 mock.patch.object(attempt_control.os,'fsync',wraps=attempt_control.os.fsync) as sync, \
                 mock.patch('builtins.print'):
                args.run=True;run_driver.execute(args)
                with self.assertRaises(ValueError):run_driver.execute(args)
                args.run=False;run_driver.execute(args)
                self.assertEqual(process.call_count,1)
                path=args.experiment/'execution-result-private.json';record=json.loads(path.read_bytes())
                record['unexpected']=True;path.write_text(json.dumps(record))
                with self.assertRaises(ValueError):run_driver.execute(args)
                self.assertEqual(process.call_count,1)

    def test_timeout_and_creation_failure_consume_attempt(self):
        for failure in (OSError('authored creation failure'),subprocess.TimeoutExpired('authored',40)):
            with self.subTest(failure=type(failure).__name__),TemporaryDirectory() as directory:
                args,binding=self.launch_fixture(directory)
                with mock.patch.object(preparation,'verify',return_value=binding), \
                     mock.patch.object(run_driver.subprocess,'run',side_effect=failure) as process, \
                     mock.patch('builtins.print'):
                    args.run=True
                    with self.assertRaises(SystemExit):run_driver.execute(args)
                    with self.assertRaises(ValueError):run_driver.execute(args)
                    args.run=False;run_driver.execute(args)
                    record=json.loads((args.experiment/'execution-result-private.json').read_bytes())
                    self.assertFalse(record['native_verified'])
                    self.assertIs(record['timed_out'],isinstance(failure,subprocess.TimeoutExpired))
                    self.assertEqual(process.call_count,1)

    def test_preentry_drift_and_partial_seal_refuse(self):
        with TemporaryDirectory() as directory:
            args,binding=self.launch_fixture(directory)
            with mock.patch.object(preparation,'verify',return_value=binding), \
                 mock.patch.object(run_driver.subprocess,'run',side_effect=AssertionError('no process')) as process, \
                 mock.patch('builtins.print'):
                binding[0].write_bytes(b'changed authored dummy');args.run=True
                with self.assertRaises(ValueError):run_driver.execute(args)
                self.assertFalse((args.experiment/'execution-seal-private.json').exists())
                (args.experiment/'execution-seal-private.json').write_text('{}')
                with self.assertRaises(ValueError):run_driver.execute(args)
                args.run=False
                with self.assertRaises(ValueError):run_driver.execute(args)
                self.assertEqual(process.call_count,0)

    def test_control_initializes_only_in_new_directory_and_never_repairs(self):
        with TemporaryDirectory() as directory:
            out=Path(directory).resolve()/'candidate';binding=attempt_control.initialize_new_candidate(out)
            self.assertEqual(attempt_control.inspect(out,binding),('UNUSED',None))
            marker=out/attempt_control.CONTROL_NAME;initial=marker.read_bytes()
            with self.assertRaises(FileExistsError):attempt_control.initialize_new_candidate(out)
            self.assertEqual(marker.read_bytes(),initial)
            marker.unlink()
            with self.assertRaises(FileNotFoundError):attempt_control.inspect(out,binding)
            with self.assertRaises(FileExistsError):attempt_control.initialize_new_candidate(out)
            self.assertFalse(marker.exists())
            marker.write_bytes(initial[:-1])
            with self.assertRaises(ValueError):attempt_control.inspect(out,binding)
            self.assertEqual(marker.read_bytes(),initial[:-1])

    def test_consumption_sync_order_short_writes_and_failures(self):
        binding=authored_control();initial=attempt_control.prefix(binding)
        record=attempt_control.consumption(binding,'a'*64,'b'*64,'c'*64)
        for fault in (None,'lock','write','flush','sync'):
            events=[]
            class Stream(io.BytesIO):
                def fileno(self):return 123
                def write(self,raw):
                    events.append('write')
                    if fault=='write' and events.count('write')==2:raise OSError('authored write failure')
                    return super().write(raw[:3])  # Exercise real write_all progress.
                def flush(self):
                    events.append('flush')
                    if fault=='flush':raise OSError('authored flush failure')
            stream=Stream(initial);stream.seek(0,2)
            def locking(_,release=False):
                events.append('unlock' if release else 'lock')
                if fault=='lock' and not release:raise OSError('authored lock failure')
            def syncing(_):
                events.append('sync')
                if fault=='sync':raise OSError('authored sync failure')
            with self.subTest(fault=fault), \
                 mock.patch.object(attempt_control,'existing_control',return_value=contextlib.nullcontext(stream)), \
                 mock.patch.object(attempt_control,'lock',side_effect=locking), \
                 mock.patch.object(attempt_control.os,'fsync',side_effect=syncing):
                if fault is None:
                    with attempt_control.consume_existing('authored',binding,record):events.append('launch-allowed')
                    self.assertLess(events.index('flush'),events.index('sync'))
                    self.assertLess(events.index('sync'),events.index('launch-allowed'))
                    self.assertLess(events.index('launch-allowed'),events.index('unlock'))
                    self.assertEqual(stream.getvalue(),initial+attempt_control.record_bytes(record))
                else:
                    with self.assertRaises(OSError):
                        with attempt_control.consume_existing('authored',binding,record):events.append('launch-allowed')
                    self.assertNotIn('launch-allowed',events)
                    self.assertTrue(stream.getvalue().startswith(initial))
                    if fault!='lock':self.assertNotEqual(stream.getvalue(),initial)
            # BytesIO.close may flush outside the tested boundary; avoid raising
            # from the synthetic failure during object cleanup.
            fault=None;stream.close()
        for count in (0,None,-1,999):
            fake=SimpleNamespace(write=lambda raw:count)
            with self.assertRaises(OSError):attempt_control.write_all(fake,b'bounded')

    def test_control_lock_begins_at_zero_and_does_not_wait(self):
        stream=io.BytesIO(b'authored');stream.seek(4)
        if attempt_control.os.name=='nt':
            import msvcrt
            with mock.patch.object(msvcrt,'locking') as locking:
                # BytesIO has no descriptor: a tiny authored adapter records the
                # real platform lock parameters without opening a system handle.
                handle=SimpleNamespace(seek=stream.seek,fileno=lambda:123)
                attempt_control.lock(handle)
                self.assertEqual(stream.tell(),0)
                locking.assert_called_once_with(123,msvcrt.LK_NBLCK,attempt_control.MAX_CONTROL)
        else:
            import fcntl
            with mock.patch.object(fcntl,'flock') as locking:
                attempt_control.lock(SimpleNamespace(seek=stream.seek,fileno=lambda:123))
                self.assertEqual(stream.tell(),0)
                locking.assert_called_once_with(123,fcntl.LOCK_EX|fcntl.LOCK_NB)

    def test_sync_failure_denies_mock_process_and_consumes_attempt(self):
        with TemporaryDirectory() as directory:
            args,binding=self.launch_fixture(directory)
            with mock.patch.object(preparation,'verify',return_value=binding), \
                 mock.patch.object(run_driver.subprocess,'run',side_effect=AssertionError('no process')) as process, \
                 mock.patch.object(attempt_control.os,'fsync',side_effect=OSError('authored persistence failure')), \
                 mock.patch('builtins.print'):
                args.run=True
                with self.assertRaises(SystemExit):run_driver.execute(args)
                with self.assertRaises(ValueError):run_driver.execute(args)
                process.assert_not_called()
            result=json.loads((args.experiment/'execution-result-private.json').read_bytes())
            self.assertFalse(result['process_started'] or result['native_verified'] or result['control_synced'])
            control=json.loads((args.experiment/preparation.MANIFEST).read_bytes())['attempt_control']
            self.assertEqual(attempt_control.inspect(args.experiment,control)[0],'CONSUMED')


if __name__=='__main__':unittest.main()
