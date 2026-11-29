"""Additional owned/authored protocol controls; no original image acquisition.

Production sources frozen in preparation freeze02 remain unchanged. These tests
exercise real control I/O/locking on authored temporary files, mocked process
boundaries, and real metadata ownership logic with authored trusted authority.
"""
import contextlib
import hashlib
import io
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest import mock

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools'))
sys.path.insert(0,str(ROOT/'tests'))
import prepare_native_result_classification as preparation
import check_native_result_classification as metadata
import run_native_result_classification as driver
import result_classification_attempt as control
import test_result_classification_package as authored


class AdditionalProtocolControls(unittest.TestCase):
    def test_real_owned_contender_validates_only_after_lock(self):
        with TemporaryDirectory() as directory:
            out=Path(directory).resolve()/'candidate';binding=control.initialize_new_candidate(out)
            record=control.consumption(binding,'a'*64,'b'*64,'c'*64)
            actual_open=control.existing_control;actual_lock=control.lock
            held=set();events=[];serial=[]
            class Trace:
                def __init__(self,stream):self.stream=stream;self.index=len(serial);serial.append(self)
                def seek(self,*args):return self.stream.seek(*args)
                def fileno(self):return self.stream.fileno()
                def read(inner,*args):
                    self.assertIn(inner,held,'authoritative read before obtaining lock')
                    events.append(('read',inner.index));return inner.stream.read(*args)
                def write(self,*args):return self.stream.write(*args)
                def flush(self):return self.stream.flush()
            @contextlib.contextmanager
            def opened(path,writable=True):
                with actual_open(path,writable=writable) as stream:yield Trace(stream)
            def locked(stream,release=False):
                actual_lock(stream,release=release)
                if release:held.remove(stream);events.append(('unlock',stream.index))
                else:held.add(stream);events.append(('locked',stream.index))
            with mock.patch.object(control,'existing_control',side_effect=opened), \
                 mock.patch.object(control,'lock',side_effect=locked):
                with control.consume_existing(out,binding,record):
                    with self.assertRaises((OSError,ValueError)):
                        with control.consume_existing(out,binding,record):self.fail('contender obtained launch boundary')
                with self.assertRaises(ValueError):
                    with control.consume_existing(out,binding,record):self.fail('consumed control obtained launch boundary')
            self.assertFalse(held)
            for event,index in events:
                if event=='read':self.assertLess(events.index(('locked',index)),events.index(('read',index)))
            self.assertEqual(control.inspect(out,binding),('CONSUMED',record))

    def test_readmission_and_metadata_recovery_cannot_reset_authority(self):
        with TemporaryDirectory() as directory:
            args,binding=authored.PackageTests().launch_fixture(directory)
            out=args.experiment;manifest=json.loads((out/preparation.MANIFEST).read_bytes())
            marker=out/control.CONTROL_NAME;ready=marker.read_bytes()
            with mock.patch.object(preparation,'verify',return_value=binding), \
                 mock.patch.object(control,'initialize_new_candidate',side_effect=AssertionError('metadata must not initialize')), \
                 mock.patch.object(driver.subprocess,'run',side_effect=AssertionError('no process')) as process, \
                 mock.patch('builtins.print'):
                driver.execute(args)
                for raw in (None,ready[:-1],ready+b'\n',ready+b'{'):
                    if raw is None:marker.unlink()
                    else:marker.write_bytes(raw)
                    with self.assertRaises((FileNotFoundError,ValueError)):driver.execute(args)
                    self.assertEqual(marker.read_bytes() if marker.exists() else None,raw)
                marker.write_bytes(ready)  # Authored test setup only, not production recovery.
                old_admission=args.reviewed_admission_sha256
                record=control.consumption(manifest['attempt_control'],binding[2],binding[1][str(binding[0])],old_admission)
                with control.consume_existing(out,manifest['attempt_control'],record):pass
                consumed=marker.read_bytes()
                admission_path=out/'admission-frozen-private.json'
                admission=json.loads(admission_path.read_bytes())
                admission_path.write_text(json.dumps(admission,indent=4)+'\n',encoding='utf-8')
                args.reviewed_admission_sha256=hashlib.sha256(admission_path.read_bytes()).hexdigest()
                self.assertNotEqual(args.reviewed_admission_sha256,old_admission)
                args.run=True
                with self.assertRaisesRegex(ValueError,'consumed/ambiguous'):driver.execute(args)
                self.assertFalse((out/'execution-seal-private.json').exists())
                argv=['metadata','--private-root',str(args.private_root),'--source',str(args.source),
                      '--experiment',str(out),'--entry-gate','guarded','--freeze-admission']
                with mock.patch.object(sys,'argv',argv):
                    with self.assertRaisesRegex(ValueError,'consumed control'):metadata.main()
                self.assertEqual(marker.read_bytes(),consumed);process.assert_not_called()

    def test_relocated_authored_candidate_fails_real_manifest_ownership(self):
        with TemporaryDirectory() as directory:
            root=Path(directory).resolve();source=root/'authored-source';source.mkdir()
            out=root/'candidate';binding=control.initialize_new_candidate(out)
            before={'python':{'schema':1,'roots':[],'sources':{}},'support':{}}
            old={'required_files':{},'bootstrap':str(source/'bootstrap'),
                 'legacy_cases':str(source/'legacy.c'),'bank_specs':[]}
            data={'authored_trusted_authority':True};generated={'files':{}};case='/* authored only */\n'
            def authority(args,snapshot):
                reads=preparation.inherited.prepared.Reads(root,source)
                return reads,{},root/'authored-predecessor',old,data
            reads=preparation.inherited.prepared.Reads(root,source)
            preparation.write_json(out/'source-contract-private.json',
                preparation.contract(before,data,reads,old,'guarded',binding))
            with mock.patch.object(preparation,'cases',return_value=case):
                manifest=preparation.manifest_for(out,before,data,old,generated,'guarded',binding)
            preparation.write_json(out/preparation.MANIFEST,manifest)
            (out/'native_result_classification_cases.c').write_bytes(case.replace('\n',preparation.os.linesep).encode())
            args=SimpleNamespace(private_root=root,source=source,experiment=out,entry_gate='guarded')
            with mock.patch.object(preparation,'snapshot',return_value=before), \
                 mock.patch.object(preparation,'authority',side_effect=authority), \
                 mock.patch.object(preparation,'generated_authority',return_value=generated), \
                 mock.patch.object(preparation,'cases',return_value=case):
                preparation.verified(args)  # Real Reads and metadata comparison, owned authored files.
                clone=root/'relocated';clone.mkdir()
                for name in ('source-contract-private.json',preparation.MANIFEST,
                             'native_result_classification_cases.c',control.CONTROL_NAME):
                    with (clone/name).open('xb') as stream:stream.write((out/name).read_bytes())
                args.experiment=clone
                with mock.patch.object(control,'inspect',side_effect=AssertionError('must reject before marker acquisition')):
                    with self.assertRaisesRegex(ValueError,'fresh gated manifest differs'):preparation.verified(args)


if __name__=='__main__':unittest.main(verbosity=2)
