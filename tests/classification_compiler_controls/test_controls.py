"""Authored metadata controls; call production decisions, never native machinery."""
from copy import deepcopy
import hashlib
from pathlib import Path
import stat
from types import SimpleNamespace
import unittest
from unittest import mock

import prepare_native_result_classification as production

observations = []

def case_count():
    return len(observations)

def baseline():
    expected = {'bridge': {'C:/authored/bridge.c', 'C:/authored/bus.c'},
                'bank': {'C:/authored/bank.c'}}
    parsed = {role: {name: ['C:/authored/header.h'] for name in sources}
              for role, sources in expected.items()}
    return expected, parsed

class CompilerControls(unittest.TestCase):
    def setUp(self):
        self.root = FIXTURE_ROOT / self._testMethodName
        self.root.mkdir()

    def accepts(self, name, expected, parsed):
        before = deepcopy((expected, parsed))
        self.assertIs(production.validate_role_source_groups(expected, parsed), True)
        self.assertEqual((expected, parsed), before)
        observations.append(name)

    def rejects(self, name, expected, parsed):
        before = deepcopy((expected, parsed))
        with self.assertRaises(ValueError):
            production.validate_role_source_groups(expected, parsed)
        self.assertEqual((expected, parsed), before)
        observations.append(name)

    def test_01_baseline_and_windows_spelling(self):
        expected, parsed = baseline()
        self.accepts('baseline', expected, parsed)
        parsed['bridge']['c:\\AUTHORED\\BUS.C'] = parsed['bridge'].pop('C:/authored/bus.c')
        self.accepts('permitted Windows slash/case spelling', expected, parsed)

    def test_02_listed_source_never_read(self):
        expected, parsed = baseline()
        del parsed['bridge']['C:/authored/bus.c']
        self.rejects('project lists bus; read record omits bus', expected, parsed)

    def test_03_wrong_role_preserves_global_union(self):
        expected, parsed = baseline()
        original_union = set().union(*(set(group) for group in parsed.values()))
        parsed['bank']['C:/authored/bus.c'] = parsed['bridge'].pop('C:/authored/bus.c')
        parsed['bridge']['C:/authored/bank.c'] = parsed['bank'].pop('C:/authored/bank.c')
        self.assertEqual(set().union(*(set(group) for group in parsed.values())), original_union)
        self.rejects('swapped role groups with same global union', expected, parsed)

    def test_04_duplicate_source_ownership(self):
        expected, parsed = baseline()
        expected['bank'].add('C:/authored/bus.c')
        parsed['bank']['C:/authored/bus.c'] = ['C:/authored/different.h']
        self.rejects('duplicate source ownership despite per-role equality', expected, parsed)

    def test_05_duplicate_group_and_alias_collisions(self):
        raw = '^C:/authored/bus.c\nC:/authored/header.h\n^c:\\AUTHORED\\BUS.C\nC:/authored/other.h\n'.encode('utf-16')
        with self.assertRaises(ValueError):
            production.dependency_groups(raw)
        observations.append('duplicate dependency primary with different dependencies')
        expected, parsed = baseline()
        expected['bridge'].add('c:\\AUTHORED\\BUS.C')
        self.rejects('normalized duplicate in expected source set', expected, parsed)
        expected, parsed = baseline()
        parsed['bridge']['c:\\AUTHORED\\BUS.C'] = []
        self.rejects('normalized duplicate in parsed source groups', expected, parsed)

    def test_06_exact_role_keyset(self):
        expected, parsed = baseline()
        del parsed['bank']
        self.rejects('missing role record', expected, parsed)
        expected, parsed = baseline()
        parsed['extra'] = {}
        self.rejects('extra empty role record', expected, parsed)

    def test_07_exact_per_role_source_sets(self):
        expected, parsed = baseline()
        parsed['bank']['C:/authored/extra.c'] = []
        self.rejects('extra primary source', expected, parsed)
        expected, parsed = baseline()
        parsed['bank'] = production.dependency_groups(b''.decode().encode('utf-16'))
        self.rejects('empty record for nonempty role', expected, parsed)
        expected, parsed = baseline()
        parsed['bank']['C:/authored/bank.c'] = []
        self.accepts('empty dependency list still names primary source', expected, parsed)

    def test_08_existing_checked_header_leaf(self):
        source, header = 'C:/authored/bus.c', 'C:/authored/runtime_arm.h'
        normal = ('^' + source + '\n' + header + '\n').encode('utf-16')
        self.assertIs(production.previous.checked_bus_read_log(normal, source, header), True)
        observations.append('existing pinned-header leaf baseline')
        shadow = ('^' + source + '\nC:/authored/shadow/runtime_arm.h\n').encode('utf-16')
        with self.assertRaises(ValueError):
            production.previous.checked_bus_read_log(shadow, source, header)
        observations.append('existing pinned-header leaf substitution')

    def real_reads(self):
        source = self.root / 'authored-source'
        source.mkdir()
        # Real production Reads; root is this test's owned fixture directory.
        return production.inherited.prepared.Reads(self.root, source), source

    def test_09_raw_hash_vs_canonical_lf(self):
        reads, source = self.real_reads()
        path = source / 'authored_header.h'
        lf, crlf = b'extern unsigned authored_value;\n', b'extern unsigned authored_value;\r\n'
        self.assertEqual(lf, crlf.replace(b'\r\n', b'\n'))
        self.assertNotEqual(hashlib.sha256(lf).hexdigest(), hashlib.sha256(crlf).hexdigest())
        path.write_bytes(lf)
        captured = reads.read(path, hashlib.sha256(lf).hexdigest(), 'source')
        self.assertEqual(captured, lf)
        self.assertEqual(reads.inputs[str(path.resolve())], hashlib.sha256(lf).hexdigest())
        observations.append('raw LF identity captured')
        path.write_bytes(crlf)
        fresh = production.inherited.prepared.Reads(self.root, source)
        with self.assertRaises(ValueError):
            fresh.read(path, hashlib.sha256(lf).hexdigest(), 'source')
        observations.append('stale raw pin rejects canonically equivalent CRLF')
        self.assertEqual(fresh.read(path, kind='source'), crlf)
        self.assertEqual(fresh.inputs[str(path.resolve())], hashlib.sha256(crlf).hexdigest())
        observations.append('fresh capture records distinct raw CRLF identity')

    def test_10_capture_hash_parse_same_bytes(self):
        reads, source = self.real_reads()
        path = source / 'authored.readrecord'
        original = '^C:/authored/a.c\nC:/authored/a.h\n'.encode('utf-16')
        replacement = '^C:/authored/other.c\nC:/authored/other.h\n'.encode('utf-16')
        path.write_bytes(original)
        raw = reads.read(path, kind='source')
        path.write_bytes(replacement)
        # Production parser must consume its raw argument without re-acquisition.
        with mock.patch.object(Path, 'read_bytes', side_effect=AssertionError('parser reread')):
            groups = production.dependency_groups(raw)
        self.assertEqual(set(groups), {'c:/authored/a.c'})
        self.assertEqual(reads.inputs[str(path.resolve())], hashlib.sha256(raw).hexdigest())
        with self.assertRaises(ValueError):
            reads.stable()
        observations.append('captured bytes hash/parse agree; later observed drift rejects')

    def test_11_real_reads_repeat_and_stability(self):
        reads, source = self.real_reads()
        path = source / 'authored.txt'
        path.write_bytes(b'authored first')
        self.assertEqual(reads.read(path, kind='source'), b'authored first')
        self.assertEqual(reads.read(path, kind='source'), b'authored first')
        reads.stable()
        observations.append('unchanged repeat capture and stability')
        path.write_bytes(b'authored replacement')
        with self.assertRaises(ValueError):
            reads.read(path, kind='source')
        with self.assertRaises(ValueError):
            reads.stable()
        observations.append('real repeated read and stability detect changed bytes')

    def test_12_source_scope_escape_before_read(self):
        reads, source = self.real_reads()
        outside = self.root / 'outside-source.txt'
        outside.write_bytes(b'authored outside declared source role')
        escaped = source / '..' / outside.name
        with mock.patch.object(Path, 'read_bytes', side_effect=AssertionError('scope escape read')):
            with self.assertRaises(ValueError):
                reads.read(escaped, kind='source')
        self.assertEqual(reads.inputs, {})
        observations.append('resolved source-scope escape rejects before acquisition')

    def test_13_public_path_policy_without_acquisition(self):
        negatives = (
            'tools/.env.py', 'runtime/.env.h', 'tests/.env.inc',
            'tests/fixtures/exmem-source-bindings-v1/.env.json',
            'tools/.ENV.PY', 'runtime/.ENV.local.h',
            'tests/fixtures/exmem-source-bindings-v1/.env.local/case.json',
            'tests/fixtures/exmem-source-bindings-v1/private/case.json',
            'tests/fixtures/exmem-source-bindings-v1/build/case.json',
            'tests/fixtures/exmem-source-bindings-v1/generated/case.h',
            'tests/fixtures/exmem-source-bindings-v1/CMakeUserPresets.json',
            'tests/fixtures/exmem-source-bindings-v1/.env.example',
        )
        positives = (
            'tools/prepare_native_result_classification.py',
            'runtime/ivalice_native_context.h', 'tests/test_authored_policy.py',
            'tests/fixtures/exmem-source-bindings-v1/authored_case.json', '.gitignore',
        )
        # Invented strings only. Block acquisition/probing methods as an extra
        # witness that policy evaluation cannot inspect local config contents.
        with mock.patch.object(Path, 'read_bytes', side_effect=AssertionError('policy read')), \
                mock.patch.object(Path, 'open', side_effect=AssertionError('policy open')), \
                mock.patch.object(Path, 'stat', side_effect=AssertionError('policy stat')):
            for name in negatives:
                with self.subTest(excluded=name):
                    self.assertFalse(PUBLIC_SOURCE_POLICY(PUBLIC_ROOT/name))
            for name in positives:
                with self.subTest(authorized=name):
                    self.assertTrue(PUBLIC_SOURCE_POLICY(PUBLIC_ROOT/name))
        observations.append('pure public policy: 12 excluded invented paths reject')
        observations.append('pure public policy: 5 authorized invented paths accept')

    def test_14_output_ownership_before_creation(self):
        workspace=PUBLIC_ROOT;output=workspace/'build/result-classification-package-01/compiler-controls'
        attempt_path=output/('attempt-'+'a'*32)
        normal=SimpleNamespace(st_mode=stat.S_IFDIR|0o700,st_file_attributes=0)
        build=workspace/'build'
        with mock.patch.object(Path,'resolve',autospec=True,side_effect=lambda p:p), \
             mock.patch.object(Path,'lstat',return_value=normal), \
             mock.patch.object(Path,'mkdir',side_effect=AssertionError('policy must not create')):
            self.assertEqual(OUTPUT_OWNER_POLICY(workspace,output,attempt_path),(output,attempt_path))
        observations.append('owned output ancestry accepts without writes')
        def missing(p):
            if p==output.parent:raise FileNotFoundError('invented missing tail')
            return normal
        with mock.patch.object(Path,'resolve',autospec=True,side_effect=lambda p:p), \
             mock.patch.object(Path,'lstat',autospec=True,side_effect=missing), \
             mock.patch.object(Path,'mkdir',side_effect=AssertionError('policy must not create')):
            OUTPUT_OWNER_POLICY(workspace,output,attempt_path)
        observations.append('owned missing output tail accepts without writes')
        for kind,info in (
                ('junction',SimpleNamespace(st_mode=stat.S_IFDIR,st_file_attributes=0x400)),
                ('symlink',SimpleNamespace(st_mode=stat.S_IFLNK,st_file_attributes=0)),
                ('nondirectory',SimpleNamespace(st_mode=stat.S_IFREG,st_file_attributes=0))):
            probes=[]
            def redirected(p):
                probes.append(p)
                return info if p==build else normal
            with mock.patch.object(Path,'resolve',autospec=True,side_effect=lambda p:p), \
                 mock.patch.object(Path,'lstat',autospec=True,side_effect=redirected), \
                 mock.patch.object(Path,'mkdir') as mkdir:
                with self.assertRaises(ValueError):OUTPUT_OWNER_POLICY(workspace,output,attempt_path)
                mkdir.assert_not_called()
            self.assertFalse(any(p!=build and build in p.parents for p in probes))
            observations.append('invented '+kind+' ancestry rejects before descendant probe/write')
        def resolved_escape(p):return output.parent/'foreign' if p==output else p
        with mock.patch.object(Path,'resolve',autospec=True,side_effect=resolved_escape), \
             mock.patch.object(Path,'lstat',return_value=normal),mock.patch.object(Path,'mkdir') as mkdir:
            with self.assertRaises(ValueError):OUTPUT_OWNER_POLICY(workspace,output,attempt_path)
            mkdir.assert_not_called()
        observations.append('invented resolved output escape rejects without writes')
        for changed_output,changed_attempt in ((output.parent/'foreign',attempt_path),(output,output.parent/'attempt-foreign')):
            with mock.patch.object(Path,'lstat',side_effect=AssertionError('foreign path probe')), \
                 mock.patch.object(Path,'resolve',side_effect=AssertionError('foreign path resolution')), \
                 mock.patch.object(Path,'mkdir') as mkdir:
                with self.assertRaises(ValueError):OUTPUT_OWNER_POLICY(workspace,changed_output,changed_attempt)
                mkdir.assert_not_called()
            observations.append('foreign output/attempt namespace rejects before metadata acquisition')

    def test_15_bootstrap_rejection_has_no_mkdir(self):
        workspace=PUBLIC_ROOT;output=workspace/'build/result-classification-package-01/compiler-controls'
        attempt_path=output/('attempt-'+'b'*32);build=workspace/'build'
        def metadata(p):
            return SimpleNamespace(st_mode=stat.S_IFDIR,st_file_attributes=0x400 if p==build else 0)
        with mock.patch.object(Path,'resolve',autospec=True,side_effect=lambda p:p), \
             mock.patch.object(Path,'lstat',autospec=True,side_effect=metadata), \
             mock.patch.object(Path,'mkdir') as mkdir:
            with self.assertRaises(ValueError):CREATE_OWNED_OUTPUT(workspace,output,attempt_path)
            mkdir.assert_not_called()
        observations.append('real bootstrap helper rejects redirection before its first mkdir')
