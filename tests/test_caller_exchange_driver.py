"""Authored transcripts and mocked process boundary; no original launch."""
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
import xml.etree.ElementTree as ET
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import run_native_caller_exchange as driver
from test_native_record_clear import authored_expectations, clear_transcript, authored_compiler_project


def approved():
    expected = authored_expectations()
    return {'expected': expected, 'profiles': [{'key': [r['case'], r['first'], r['quantum'], r['exmem_fixture']],
        'entry': r['after']} for r in expected['native_exmem_rows']]}


def transcript(model):
    from test_status_return_driver import transcript as status_transcript
    lines=[]
    for line in status_transcript(model).decode('ascii').splitlines():
        lines.append(line)
        if not line.startswith('NATIVE_STATUS_RETURN_CASE_PASS '):continue
        values=tuple(map(int,re.findall(r'=([0-9]+)',line)))
        c,f,q,fixture,_,_,_,history,now,deadline,steps0,steps1,_=values
        lines.append('NATIVE_CALLER_EXCHANGE_ENTRY_PASS case=%d first=%d quantum=%d fixture=%d old=213 history=%d now=%d deadline=%d pending=1'%(c,f,q,fixture,history,now,deadline))
        lines.append('NATIVE_CALLER_EXCHANGE_CASE_PASS case=%d first=%d quantum=%d fixture=%d retired=6 data=2 events=2 history=%d now=%d deadline=%d cpu0_steps=%d cpu1_steps=%d witness=full pending=1'%(c,f,q,fixture,history+2,now+6,deadline,steps0+6,steps1))
    return ('\n'.join(lines+[driver.FINAL])+'\n').encode('ascii')


class Driver(unittest.TestCase):
    def runtime_project(self,token,includes,source):
        ns='{http://schemas.microsoft.com/developer/msbuild/2003}'
        root=ET.fromstring(authored_compiler_project([str(source)],token))
        for node in root.iter(ns+'ClCompile'):
            if node.get('Include'):continue
            field=node.find(ns+'PreprocessorDefinitions')
            field.text=field.text.replace('IVNC_APPROVED_RUN=1;IVNC_ENTRY_TOKEN="'+token+'";','')
            ET.SubElement(node,ns+'AdditionalIncludeDirectories').text=';'.join(map(str,includes))+';%(AdditionalIncludeDirectories)'
        return root

    def test_closed_runtime_compiler_settings_and_search_paths(self):
        token='a'*64;ns='{http://schemas.microsoft.com/developer/msbuild/2003}'
        includes=['C:/authored/runtime','C:/authored/core'];source='C:/authored/bus.c'
        normal=self.runtime_project(token,includes,source)
        validate=driver.preparation.validate_runtime_project
        self.assertTrue(validate(ET.tostring(normal),token,includes,[source]))
        for fault in range(13):
            root=deepcopy(normal);compiler=next(n for n in root.iter(ns+'ClCompile') if not n.get('Include'))
            if fault==0:ET.SubElement(compiler,ns+'ForcedIncludeFiles').text='C:/authored/alias.h'
            if fault==1:ET.SubElement(compiler,ns+'AdditionalOptions').text='/FIalias.h'
            if fault==2:compiler.find(ns+'PreprocessorDefinitions').text+=';g_busf_main=g_busf_itcm'
            if fault==3:compiler.find(ns+'AdditionalIncludeDirectories').text='C:/authored/shadow;'+compiler.find(ns+'AdditionalIncludeDirectories').text
            if fault==4:compiler.find(ns+'AdditionalIncludeDirectories').text=';'.join(reversed(includes))+';%(AdditionalIncludeDirectories)'
            if fault==5:ET.SubElement(compiler,ns+'UndefinePreprocessorDefinitions').text='WIN32'
            if fault==6:ET.SubElement(compiler,ns+'CLToolPath').text='C:/authored/other'
            if fault==7:compiler.find(ns+'AdditionalIncludeDirectories').set('Condition','false')
            if fault==8:ET.SubElement(compiler,ns+'AdditionalIncludeDirectories').text='C:/authored/duplicate'
            if fault==9:ET.SubElement(root,ns+'Import',Project='C:/authored/other.props')
            if fault==10:ET.SubElement(next(n for n in root.iter(ns+'ClCompile') if n.get('Include')),ns+'ForcedIncludeFiles').text='C:/authored/alias.h'
            if fault==11:ET.SubElement(ET.SubElement(root,ns+'PropertyGroup'),ns+'ForcedIncludeFiles').text='C:/authored/alias.h'
            if fault==12:next(n for n in root.iter(ns+'ClCompile') if n.get('Include')).set('Include','C:/authored/other.c')
            with self.subTest(fault=fault),self.assertRaises(ValueError):validate(ET.tostring(root),token,includes,[source])

    def test_actual_collector_rejects_unbound_runtime_forced_header(self):
        prep=driver.preparation;ns='{http://schemas.microsoft.com/developer/msbuild/2003}'
        with TemporaryDirectory() as directory:
            out=Path(directory).resolve()/'candidate';build=out/'cmake-build'
            abi=build/'authored-cpu-public';abi.mkdir(parents=True);(abi/'abi_globals.inc').write_bytes(b'authored metadata only')
            source=Path(directory).resolve()/'upstream';manifest=b'authored manifest,never an executable';token=prep.sha(manifest)
            main=ET.fromstring(authored_compiler_project([str(prep.REPO/'tests/native_caller_exchange_harness.c')],token).replace(b'IVNC_',b'IVNX_'))
            for compiler in main.iter(ns+'ClCompile'):
                if not compiler.get('Include'):ET.SubElement(compiler,ns+'AdditionalIncludeDirectories').text=str(prep.REPO/'runtime')+';%(AdditionalIncludeDirectories)'
            ET.SubElement(ET.SubElement(main,ns+'ItemGroup'),ns+'ProjectReference',Include='ivalice_native_checked_bus.vcxproj')
            bus=self.runtime_project(token,[source/'recompiler/armv4t',source/'external/arm-recomp-core/common',prep.REPO/'runtime'],prep.REPO/'runtime/ivalice_native_checked_bus.c')
            for compiler in bus.iter(ns+'ClCompile'):
                if not compiler.get('Include'):ET.SubElement(compiler,ns+'ForcedIncludeFiles').text='C:/authored/alias.h'
            blobs={str((out/prep.MANIFEST).resolve()):manifest,
                str((build/'native_caller_exchange_test.vcxproj').resolve()):ET.tostring(main),
                str((build/'ivalice_native_checked_bus.vcxproj').resolve()):ET.tostring(bus)}
            class Reads:
                inputs={}
                def read(self,path,expected=None,kind=None):
                    key=str(Path(path).resolve());raw=blobs.get(key,b'authored source metadata only')
                    self.inputs[key]=prep.sha(raw);return raw
            reads=Reads();reads.source=source;reads.root=out.parent
            with patch.object(prep.inherited.prepared,'manifest_authority',side_effect=AssertionError('must reject before authority/source union')):
                with self.assertRaises(ValueError):prep.compiler_closure(reads,out,{'manifest':{'bank_specs':[]}})
            self.assertFalse(any('alias.h' in path for path in reads.inputs))

    def test_checked_bus_actual_header_dependency_evidence(self):
        source='C:/authored/bus.c';header='C:/authored/upstream/runtime_arm.h'
        lines=['^'+source,header,'C:/authored/bus.h'];raw=('\r\n'.join(lines)+'\r\n').encode('utf-16')
        self.assertTrue(driver.preparation.checked_bus_read_log(raw,source,header))
        bad=[b'not UTF16',raw.replace('runtime_arm.h'.encode('utf-16-le'),'runtime_alt.h'.encode('utf-16-le')),
             ('\r\n'.join(['^C:/authored/other.c']+lines[1:])+'\r\n').encode('utf-16'),
             ('\r\n'.join(lines+['^'+source])+'\r\n').encode('utf-16'),
             ('\r\n'.join(lines+[header])+'\r\n').encode('utf-16'),
             ('\r\n'.join(['^'+source,'C:/authored/shadow/runtime_arm.h'])+'\r\n').encode('utf-16')]
        for value in bad:
            with self.assertRaises(ValueError):driver.preparation.checked_bus_read_log(value,source,header)

    def test_exact_actual_entry_macro_names(self):
        token = 'a'*64; ns = '{http://schemas.microsoft.com/developer/msbuild/2003}'
        legacy = authored_compiler_project(['C:/authored/main.c'], token)
        normal = legacy.replace(b'IVNC_APPROVED_RUN', b'IVNX_APPROVED_RUN').replace(b'IVNC_ENTRY_TOKEN', b'IVNX_ENTRY_TOKEN')
        self.assertTrue(driver.preparation.validate_entry_project(normal, token))
        bad = [legacy, normal.replace(b'IVNX_APPROVED_RUN', b'IVNC_APPROVED_RUN'),
               normal.replace(b'IVNX_ENTRY_TOKEN', b'IVNC_ENTRY_TOKEN'),
               normal.replace(b'IVNX_APPROVED_RUN=1', b'IVNX_APPROVED_RUN=0'),
               normal.replace(b'IVNX_APPROVED_RUN=1', b'IVNX_APPROVED_RUN=1;IVNX_APPROVED_RUN=0'),
               normal.replace(b'IVNX_APPROVED_RUN=1', b'IVNX_APPROVED_RUN=1;EXTRA=1'),
               normal.replace(token.encode(), b'b'*64),
               normal.replace(b'IVNX_APPROVED_RUN=1;', b''),
               normal.replace(b'IVNX_ENTRY_TOKEN', b'IVNC_ENTRY_TOKEN;IVNX_ENTRY_TOKEN')]
        for raw in bad:
            with self.assertRaises(ValueError): driver.preparation.validate_entry_project(raw, token)
        for field in ('AdditionalOptions', 'UndefinePreprocessorDefinitions', 'ForcedIncludeFiles'):
            root = ET.fromstring(normal)
            compiler = next(n for n in root.iter(ns+'ClCompile') if not n.get('Include'))
            ET.SubElement(compiler, ns+field).text = '/DIVNX_APPROVED_RUN=0'
            with self.assertRaises(ValueError): driver.preparation.validate_entry_project(ET.tostring(root), token)

    def test_exact_inherited_and_new_grammar(self):
        model = approved(); raw = transcript(model)
        passed, rows = driver.assessment(raw, 0, False, True, model)
        self.assertTrue(passed); self.assertEqual(len(rows['caller_exchange']), 48)
        self.assertEqual(len(raw.splitlines()), 404)
        lines = raw.splitlines(keepends=True)
        variants = [raw[:-1], raw+b'extra\n', raw.replace(b'retired=25', b'retired=24', 1),
                    raw.replace(b'retired=6 data=2 events=2', b'retired=5 data=2 events=2', 1),
                    raw.replace(b'old=213', b'old=214', 1),
                    raw.replace(b'witness=full', b'witness=partial', 1), b'\xff'+raw,
                    raw.replace(b'old=149', b'old=188', 1), b'\n'.join(raw.splitlines()[:-2])+b'\n']
        index = next(i for i, line in enumerate(lines) if line.startswith(b'NATIVE_CALLER_EXCHANGE_ENTRY_'))
        duplicate = list(lines); duplicate[index+2] = duplicate[index]
        variants.append(b''.join(duplicate))
        switched = list(lines); switched[index], switched[index+1] = switched[index+1], switched[index]
        variants.append(b''.join(switched))
        for bad in variants:
            with self.subTest(length=len(bad)): self.assertFalse(driver.assessment(bad, 0, False, True, model)[0])
        for code, timeout, stable in ((False, False, True), (0.0, False, True), (1, False, True),
                                       (0, 0, True), (0, True, True), (0, False, 1), (0, False, False)):
            self.assertFalse(driver.assessment(raw, code, timeout, stable, model)[0])

    def fixture(self, directory):
        root = Path(directory).resolve(); out = root/'candidate'; out.mkdir()
        image = out/'authored-dummy.exe'; image.write_bytes(b'authored dummy never launched')
        checked = {str(image): hashlib.sha256(image.read_bytes()).hexdigest()}
        args = SimpleNamespace(private_root=root, experiment=out, source=root/'unused-source',
            freeze=False, run=False, reviewed_admission_sha256=None)
        return args, (image, checked, 'a'*64, approved())

    def freeze(self, args):
        args.freeze = True; driver.run(args); args.freeze = False
        args.reviewed_admission_sha256 = hashlib.sha256((args.experiment/'admission-frozen-private.json').read_bytes()).hexdigest()

    def test_default_freeze_and_wrong_review_never_launch(self):
        with TemporaryDirectory() as directory:
            args, binding = self.fixture(directory)
            with patch.object(driver.preparation, 'verify', return_value=binding), patch.object(driver.subprocess, 'run', side_effect=AssertionError('must not launch')), patch('builtins.print'):
                driver.run(args); self.freeze(args)
                self.assertFalse((args.experiment/'execution-seal-private.json').exists())
                with self.assertRaises(ValueError): self.freeze(args)
                args.freeze = False; args.run = True; args.reviewed_admission_sha256 = 'b'*64
                with self.assertRaises(ValueError): driver.run(args)
                self.assertFalse((args.experiment/'execution-seal-private.json').exists())

    def test_success_seals_before_mock_launch_and_no_retry(self):
        with TemporaryDirectory() as directory:
            args, binding = self.fixture(directory)
            def launch(command, **kwargs):
                self.assertTrue((args.experiment/'execution-seal-private.json').is_file())
                self.assertEqual(command, [str(binding[0]), driver.ENTRY_ARGUMENT, binding[2]])
                self.assertEqual(kwargs['timeout'], 40)
                kwargs['stdout'].write(transcript(binding[3])); return SimpleNamespace(returncode=0)
            with patch.object(driver.preparation, 'verify', return_value=binding), patch.object(driver.subprocess, 'run', side_effect=launch) as process, patch('builtins.print'):
                self.freeze(args); args.run = True; driver.run(args)
                self.assertEqual(process.call_count, 1)
                with self.assertRaises(ValueError): driver.run(args)
                args.run = False; driver.run(args)
                self.assertEqual(process.call_count, 1)

    def test_timeout_and_failed_creation_are_terminal(self):
        for failure in (OSError('authored launch failure'), subprocess.TimeoutExpired('authored', 40)):
            with self.subTest(failure=type(failure).__name__), TemporaryDirectory() as directory:
                args, binding = self.fixture(directory)
                with patch.object(driver.preparation, 'verify', return_value=binding), patch.object(driver.subprocess, 'run', side_effect=failure) as process, patch('builtins.print'):
                    self.freeze(args); args.run = True
                    with self.assertRaises(SystemExit): driver.run(args)
                    result = json.loads((args.experiment/'execution-result-private.json').read_text())
                    self.assertFalse(result['native_verified']); self.assertIsNone(result['exit_code'])
                    self.assertIs(result['timed_out'], isinstance(failure, subprocess.TimeoutExpired))
                    with self.assertRaises(ValueError): driver.run(args)
                    args.run = False; driver.run(args); self.assertEqual(process.call_count, 1)

    def test_partial_seal_and_changed_image_refuse(self):
        with TemporaryDirectory() as directory:
            args, binding = self.fixture(directory)
            with patch.object(driver.preparation, 'verify', return_value=binding), patch.object(driver.subprocess, 'run', side_effect=AssertionError('no process')), patch('builtins.print'):
                self.freeze(args); binding[0].write_bytes(b'changed'); args.run = True
                with self.assertRaises(ValueError): driver.run(args)
                self.assertFalse((args.experiment/'execution-seal-private.json').exists())
                (args.experiment/'execution-seal-private.json').write_text('{}')
                with self.assertRaises(ValueError): driver.run(args)


if __name__ == '__main__': unittest.main()
