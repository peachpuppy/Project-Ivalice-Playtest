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
import run_native_status_return as driver
from test_native_record_clear import authored_expectations, clear_transcript, authored_compiler_project


def approved():
    expected = authored_expectations()
    return {'expected': expected, 'profiles': [{'key': [r['case'], r['first'], r['quantum'], r['exmem_fixture']],
        'entry': r['after']} for r in expected['native_exmem_rows']]}


def transcript(model):
    lines = []
    for line in clear_transcript(model).decode('ascii').splitlines():
        lines.append(line)
        if not line.startswith('NATIVE_CLEAR_CASE_PASS '): continue
        values = tuple(map(int, re.findall(r'=([0-9]+)', line)))
        c, f, q, fixture, _, _, _, history, now, deadline, steps0, steps1, _ = values
        lines.append('NATIVE_STATUS_RETURN_ENTRY_PASS case=%d first=%d quantum=%d fixture=%d old=188 history=%d now=%d deadline=%d pending=1' % (c, f, q, fixture, history, now, deadline))
        lines.append('NATIVE_STATUS_RETURN_CASE_PASS case=%d first=%d quantum=%d fixture=%d retired=25 data=16 events=5 history=%d now=%d deadline=%d cpu0_steps=%d cpu1_steps=%d witness=full pending=1' % (c, f, q, fixture, history+5, now+25, deadline, steps0+25, steps1))
    return ('\n'.join(lines+[driver.FINAL])+'\n').encode('ascii')


class Driver(unittest.TestCase):
    def test_exact_actual_entry_macro_names(self):
        token = 'a'*64; ns = '{http://schemas.microsoft.com/developer/msbuild/2003}'
        legacy = authored_compiler_project(['C:/authored/main.c'], token)
        normal = legacy.replace(b'IVNC_APPROVED_RUN', b'IVNS_APPROVED_RUN').replace(b'IVNC_ENTRY_TOKEN', b'IVNS_ENTRY_TOKEN')
        self.assertTrue(driver.preparation.validate_entry_project(normal, token))
        bad = [legacy, normal.replace(b'IVNS_APPROVED_RUN', b'IVNC_APPROVED_RUN'),
               normal.replace(b'IVNS_ENTRY_TOKEN', b'IVNC_ENTRY_TOKEN'),
               normal.replace(b'IVNS_APPROVED_RUN=1', b'IVNS_APPROVED_RUN=0'),
               normal.replace(b'IVNS_APPROVED_RUN=1', b'IVNS_APPROVED_RUN=1;IVNS_APPROVED_RUN=0'),
               normal.replace(b'IVNS_APPROVED_RUN=1', b'IVNS_APPROVED_RUN=1;EXTRA=1'),
               normal.replace(token.encode(), b'b'*64),
               normal.replace(b'IVNS_APPROVED_RUN=1;', b''),
               normal.replace(b'IVNS_ENTRY_TOKEN', b'IVNC_ENTRY_TOKEN;IVNS_ENTRY_TOKEN')]
        for raw in bad:
            with self.assertRaises(ValueError): driver.preparation.validate_entry_project(raw, token)
        for field in ('AdditionalOptions', 'UndefinePreprocessorDefinitions', 'ForcedIncludeFiles'):
            root = ET.fromstring(normal)
            compiler = next(n for n in root.iter(ns+'ClCompile') if not n.get('Include'))
            ET.SubElement(compiler, ns+field).text = '/DIVNS_APPROVED_RUN=0'
            with self.assertRaises(ValueError): driver.preparation.validate_entry_project(ET.tostring(root), token)

    def test_closed_cpu_compiler_schema(self):
        token = 'a'*64; ns = '{http://schemas.microsoft.com/developer/msbuild/2003}'
        raw = authored_compiler_project(['C:/authored/bank.c'], token)
        root = ET.fromstring(raw)
        for node in root.iter(ns+'ClCompile'):
            for field in node:
                if field.tag == ns+'PreprocessorDefinitions':
                    field.text = field.text.replace('IVNC_APPROVED_RUN=1;IVNC_ENTRY_TOKEN="'+token+'"', 'NDS_STATIC_CPU=0;NDS_PROFILE_MEM_TIMING=1')
        normal = ET.tostring(root)
        self.assertTrue(driver.preparation.validate_cpu_project(normal, 0, None, token))
        for fault in range(14):
            bad = ET.fromstring(normal)
            group = next(n for n in bad if n.tag == ns+'ItemDefinitionGroup')
            compiler = group.find(ns+'ClCompile')
            if fault == 0: compiler.find(ns+'PreprocessorDefinitions').text += ';NDS_STATIC_CPU=1'
            if fault == 1: ET.SubElement(compiler, ns+'AdditionalOptions').text = '/DNDS_STATIC_CPU=1'
            if fault == 2: ET.SubElement(compiler, ns+'ForcedIncludeFiles').text = 'C:/authored/unknown.h'
            if fault == 3: ET.SubElement(compiler, ns+'UndefinePreprocessorDefinitions').text = 'NDS_STATIC_CPU'
            if fault == 4: compiler.find(ns+'PreprocessorDefinitions').set('Condition', 'false')
            if fault == 5: ET.SubElement(bad, ns+'Import', Project='C:/authored/unknown.props')
            if fault == 6:
                file = next(n for n in bad.iter(ns+'ClCompile') if n.get('Include'))
                ET.SubElement(file, ns+'PreprocessorDefinitions').text = 'NDS_STATIC_CPU=1'
            if fault == 7:
                prop = ET.SubElement(bad, ns+'PropertyGroup')
                ET.SubElement(prop, ns+'PreprocessorDefinitions').text = 'NDS_STATIC_CPU=1'
            if fault >= 8:
                extra = ('EXTRA=1', 'WIN32', 'INIT_CHECKED_HANDOFF=1',
                         'uint32_t=uint64_t', 'CMAKE_INTDIR="wrong"', 'NDEBUG')[fault-8]
                compiler.find(ns+'PreprocessorDefinitions').text += ';'+extra
            with self.subTest(fault=fault), self.assertRaises(ValueError):
                driver.preparation.validate_cpu_project(ET.tostring(bad), 0, None, token)
        root = ET.fromstring(normal)
        for compiler in root.iter(ns+'ClCompile'):
            if not compiler.get('Include'):
                ET.SubElement(compiler, ns+'ForcedIncludeFiles').text = 'C:/authored/bootstrap_namespace.h'
                field = compiler.find(ns+'PreprocessorDefinitions')
                field.text = field.text.replace(';CMAKE_INTDIR=', ';INIT_CHECKED_HANDOFF=1;CMAKE_INTDIR=')
        bootstrap = ET.tostring(root)
        self.assertTrue(driver.preparation.validate_cpu_project(bootstrap, 0, Path('C:/authored/bootstrap_namespace.h'), token))
        with self.assertRaises(ValueError):
            driver.preparation.validate_cpu_project(bootstrap, 0, Path('C:/authored/other.h'), token)
        with self.assertRaises(ValueError): driver.preparation.validate_cpu_project(normal, False, None, token)

    def test_exact_inherited_and_new_grammar(self):
        model = approved(); raw = transcript(model)
        passed, rows = driver.assessment(raw, 0, False, True, model)
        self.assertTrue(passed); self.assertEqual(len(rows['status_return']), 48)
        self.assertEqual(len(raw.splitlines()), 307)
        lines = raw.splitlines(keepends=True)
        variants = [raw[:-1], raw+b'extra\n', raw.replace(b'retired=25', b'retired=24', 1),
                    raw.replace(b'witness=full', b'witness=partial', 1), b'\xff'+raw,
                    raw.replace(b'old=149', b'old=188', 1), b'\n'.join(raw.splitlines()[:-2])+b'\n']
        index = next(i for i, line in enumerate(lines) if line.startswith(b'NATIVE_STATUS_RETURN_ENTRY_'))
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
