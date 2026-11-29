"""Authored proof fixtures only; no ROM, translator, game or private package."""
import hashlib
import json
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import retain_private_dev_boot as retention
import test_private_inline_switch_batch as fixtures


class ProofRetentionTests(unittest.TestCase):
    def setUp(self):
        original = fixtures.fixture.InventoryTests.setUp
        def authored_root(f):
            original(f)
            old = f.package
            f.root = f.root / 'DevBoot'; f.root.mkdir()
            f.package = f.root / 'startup-20261116-001'; f.package.mkdir()
            for path in old.iterdir():
                (f.package / path.name).write_bytes(path.read_bytes())
        self.fixture = fixtures.BatchTests()
        with patch.object(fixtures.fixture.InventoryTests, 'setUp', authored_root):
            self.fixture.setUp()
        self.addCleanup(self.fixture.doCleanups)
        self.f = self.fixture.f; self.root = self.f.root; self.parent = self.f.package
        original_bank = self.f.meta['extra_banks'][0]
        registration = dict(original_bank, id='copy_cpu0_90', root_evidence_kind=None, entry_count=1)
        self.f.meta['extra_banks'].append(registration)
        reg_name = registration['id']
        raw = (self.parent / (original_bank['id'] + '.bin')).read_bytes()
        self.f.write(reg_name, raw, fixtures.fixture.O, {(fixtures.fixture.O + 32, 'arm')}, '')
        for suffix in fixtures.batch.rooted.region.BANK_FILES:
            path = self.parent / (reg_name + suffix)
            if not path.exists():
                path.write_text('/* authored registration fixture */')
        self.f.meta['extra_banks'].append(dict(id='copy_cpu1_99', cpu=1, entry_count=1))
        for suffix in fixtures.batch.rooted.region.BANK_FILES:
            (self.parent / ('copy_cpu1_99' + suffix)).write_text('authored unrelated ARM7 bank')
        (self.parent / 'preparation.json').write_text(json.dumps(self.f.meta))
        self.child = self.root / 'startup-20261116-010'
        self.fixture.args.out = self.child
        with patch.object(fixtures.batch.rooted.region, 'pinned_translator', return_value='authored'), \
                patch.object(fixtures.batch.frontier.subprocess, 'run', side_effect=self.fixture.fake_translate):
            fixtures.batch.prepare(self.fixture.args)
        for n in range(3, 10):
            package = self.root / ('startup-20261116-%03d' % n); package.mkdir()
            (package / 'preparation.json').write_text('{"extra_banks":[]}')
        run = self.child / 'run-01'; run.mkdir(); self.manifest = run / 'retention.jsonl'
        for name in ('save-memory.bin', 'input-replay.txt', 'stderr.log'):
            (run / name).write_text('authored retained evidence')
        self.build = self.parent / 'build-old'; self.build.mkdir()
        for name in ('CMakeCache.txt', 'discard.obj', 'discard.pdb', 'discard.exe'):
            (self.build / name).write_text('authored obsolete build')
        self.native = self.parent / 'native-build-01'; self.native.mkdir()
        for name in ('build.json', 'ivalice_dev_boot.exe'):
            (self.native / name).write_text('authored old executable')

    def call(self, **kwargs):
        return retention.retain(self.root, self.child, keep_recent=3, busy_probe=lambda: False, **kwargs)

    def inspect(self):
        meta = json.loads((self.child / 'preparation.json').read_text())
        return fixtures.batch.inventory.inspect(self.child, meta, private_root=self.root)

    def test_expired_batch_parent_replans_identically_and_builds_are_removed(self):
        before = self.inspect(); self.assertTrue(before['novelty_complete'])
        frozen = {p: p.read_bytes() for p in (self.child / 'run-01').iterdir()}
        report = self.call()
        selected = {row['path'] for row in report['files']}
        self.assertNotIn(str((self.parent / 'image0.bin').relative_to(self.root)), selected)
        self.assertIn(str((self.parent / 'image1.bin').relative_to(self.root)), selected)
        self.assertIn(str((self.build / 'discard.obj').relative_to(self.root)), selected)
        self.call(apply=True, manifest=self.manifest)
        self.assertEqual(self.inspect(), before)
        self.assertFalse((self.native / 'ivalice_dev_boot.exe').exists())
        self.assertFalse((self.build / 'discard.pdb').exists())
        self.assertFalse((self.parent / 'image1.bin').exists())
        self.assertFalse((self.parent / 'copy_cpu1_99.c').exists())
        self.assertFalse((self.parent / 'copy_cpu0_90.c').exists())
        self.assertTrue((self.parent / 'copy_cpu0_90_dispatch.c').exists())
        for p, raw in frozen.items(): self.assertEqual(p.read_bytes(), raw)
        events = [json.loads(s) for s in self.manifest.read_text().splitlines()]
        self.assertEqual(events[-1]['event'], 'completed')
        self.assertEqual(sum(e['event'] == 'deleted' for e in events), len(report['files']))

    def install_r2_dependency(self):
        # Retention-only authored edge; caller semantics are tested separately.
        meta=json.loads((self.child/'preparation.json').read_text())
        bank=next(b for b in reversed(meta['extra_banks']) if b['cpu']==0)
        callee=fixtures.fixture.R+16
        review=dict(schema='ivalice-r2-object-callback-review-v1',
            resident_sha256=hashlib.sha256((self.child/'image0.bin').read_bytes()).hexdigest(),callee=callee)
        review_path=self.parent/'authored-review.json';review_bytes=json.dumps(review).encode();review_path.write_bytes(review_bytes)
        request=dict(independent_review=str(review_path),independent_review_sha256=hashlib.sha256(review_bytes).hexdigest(),contract=dict(callee=callee))
        request_path=self.parent/'authored-request.json';request_bytes=json.dumps(request).encode();request_path.write_bytes(request_bytes)
        evidence=self.child/'r2-callback-roots.json'
        evidence.write_text(json.dumps(dict(schema='ivalice-reviewed-r2-callback-roots-v1',
            parent=str(self.parent),parent_preparation_sha256=hashlib.sha256((self.parent/'preparation.json').read_bytes()).hexdigest(),
            identity={k:bank[k] for k in fixtures.batch.inventory.IDENTITY},bank=bank['id'],
            request=request,request_path=str(request_path),request_sha256=hashlib.sha256(request_bytes).hexdigest(),
            review_sha256=hashlib.sha256(review_bytes).hexdigest())))
        bank.update(root_evidence_kind='reviewed_r2_callback_cfg_entry',evidence=str(evidence))
        (self.child/'preparation.json').write_text(json.dumps(meta))
        return request_path,review_path

    def test_r2_parent_inputs_survive_while_obsolete_binary_is_removed(self):
        request,review=self.install_r2_dependency()
        self.call(apply=True,manifest=self.manifest)
        self.assertTrue((self.parent/'authored_cpu0.c').is_file())
        self.assertTrue((self.parent/'copy_cpu0_0_dispatch.c').is_file())
        self.assertTrue(request.is_file());self.assertTrue(review.is_file())
        self.assertFalse((self.native/'ivalice_dev_boot.exe').exists())
        self.assertFalse((self.parent/'image1.bin').exists())

    def test_r2_changed_independent_review_refuses_before_deletion(self):
        _,review=self.install_r2_dependency();review.write_text('{}')
        with self.assertRaisesRegex(ValueError,'R2 request/review'):
            self.call(apply=True,manifest=self.manifest)
        self.assertTrue((self.native/'ivalice_dev_boot.exe').is_file())
        self.assertFalse(self.manifest.exists())

    def test_transitive_batch_parent_preserves_only_required_inputs(self):
        # Attach a second known proof edge; this tests retention's dependency
        # closure, while the previous test checks the real verifier end to end.
        grandparent = self.root / 'startup-20261116-002'; grandparent.mkdir()
        for path in self.parent.iterdir():
            if path.is_file(): (grandparent / path.name).write_bytes(path.read_bytes())
        grand = json.loads((grandparent / 'preparation.json').read_text())
        report = json.loads((self.child / 'inline-switch-batch.json').read_text())
        bank = dict(grand['extra_banks'][0], root_evidence_kind='inline_switch_case_cfg_entry',
                    evidence=str(self.parent / 'inline-switch-batch.json'))
        inherited = dict(report, parent=str(grandparent),
                         parent_preparation_sha256=hashlib.sha256((grandparent / 'preparation.json').read_bytes()).hexdigest(),
                         groups=[dict(id=bank['id'], identity={k:bank[k] for k in fixtures.batch.inventory.IDENTITY})])
        (self.parent / 'inline-switch-batch.json').write_text(json.dumps(inherited))
        meta = json.loads((self.parent / 'preparation.json').read_text()); meta['extra_banks'][0] = bank
        (self.parent / 'preparation.json').write_text(json.dumps(meta))
        report['parent_preparation_sha256'] = hashlib.sha256((self.parent / 'preparation.json').read_bytes()).hexdigest()
        (self.child / 'inline-switch-batch.json').write_text(json.dumps(report))
        self.call(apply=True, manifest=self.manifest)
        self.assertTrue((grandparent / 'copy_cpu0_0_dispatch.c').is_file())
        self.assertFalse((grandparent / 'image1.bin').exists())

    def test_observed_parent_keeps_image_config_and_real_verifier_result(self):
        self.check_observed_parent(matched_copy=False)

    def test_observed_matched_copy_keeps_image_config_and_real_verifier_result(self):
        self.check_observed_parent(matched_copy=True)

    def check_observed_parent(self, *, matched_copy):
        parent = self.root / 'startup-20261116-002'; parent.mkdir()
        for name in ('image0.bin', 'cpu0.toml', 'preparation.json'):
            (parent / name).write_bytes((self.parent / name).read_bytes())
        run = parent / 'run-01'; run.mkdir()
        meta = json.loads((self.child / 'preparation.json').read_text())
        bank = dict(meta['extra_banks'][0], root_evidence_kind='observed_frontier_cfg_entry',
                    evidence=str(self.child / 'observed-overlay-root.json'))
        meta['extra_banks'] = [bank]
        identity = {k:bank[k] for k in fixtures.batch.inventory.IDENTITY}
        pc = fixtures.fixture.O + 32
        raw = (self.child / (bank['id'] + '.bin')).read_bytes()[32:48]
        hashes = [fixtures.batch.inventory.overlay.fnv32(raw[:n]) for n in (4, 8, 16)]
        prefix = dict(pc=pc, thumb=0, size=16, hashes=hashes)
        (run / 'process.json').write_text('{"status":"RETURNED","exit":86}')
        (run / 'stderr.log').write_text('native copy prefix hashes=%x,%x,%x\nnative copy mapping unresolved available=16\nDEV_BOOT_STOP reason=missing native code cpu=0 pc=%08x mode=ARM\n' % (*hashes, pc))
        if matched_copy:
            for package in (parent, self.child):
                image_path = package / 'image0.bin'
                image = bytearray(image_path.read_bytes())
                previous = hashlib.sha1(image).hexdigest()
                image[128:144] = raw
                image_path.write_bytes(image)
                config = package / 'cpu0.toml'
                config.write_text(config.read_text().replace(previous, hashlib.sha1(image).hexdigest()))
            (run / 'stderr.log').write_text('DEV_BOOT_STOP reason=missing native code cpu=0 pc=%08x mode=ARM\n' % pc)
            copy = dict(cpu=0, pc=pc, thumb=0, runtime_start=pc, size=16, source_start=fixtures.fixture.R + 128)
            (run / 'native-copy.json').write_text(json.dumps(copy))
            prefix['matched_copy_sha256'] = hashlib.sha256(raw).hexdigest()
        observation = self.child / 'frontier.json'
        observation.write_text(json.dumps(dict(identity, observation_kind='live_frontier_prefix',
                                               origin_run=str(run), frontier_prefix=prefix)))
        report = dict(schema='ivalice-observed-overlay-root-v1', parent=str(parent), origin_run=str(run),
                      evidence=str(observation), identity=identity, root=dict(address=pc, mode='arm'),
                      typed_seeds=[dict(address=pc, mode='arm')], added_dispatch_entries=bank['entry_count'])
        (self.child / 'observed-overlay-root.json').write_text(json.dumps(report))
        (self.child / 'preparation.json').write_text(json.dumps(meta))
        before = self.inspect(); self.assertTrue(before['novelty_complete'])
        self.call(apply=True, manifest=self.manifest)
        self.assertEqual(self.inspect(), before)
        self.assertTrue((parent / 'image0.bin').is_file()); self.assertTrue((parent / 'cpu0.toml').is_file())
        self.assertFalse((self.parent / 'copy_cpu0_0.bin').exists())

    def test_corrupt_missing_and_external_parent_refuse_before_deleting(self):
        path = self.child / 'inline-switch-batch.json'; raw = path.read_bytes(); report = json.loads(raw)
        for change in ({'parent': str(self.root / '..' / self.parent.name)},
                       {'parent': str(self.root.parent)}, {'parent_preparation_sha256': '0' * 64},
                       {'schema': 'unknown'}):
            path.write_text(json.dumps(dict(report, **change)))
            with self.assertRaises(ValueError): self.call(apply=True, manifest=self.manifest)
            self.assertTrue((self.build / 'discard.obj').exists()); self.assertFalse(self.manifest.exists())
        path.write_bytes(raw)
        (self.parent / 'copy_cpu0_0_dispatch.c').unlink()
        with self.assertRaisesRegex(ValueError, 'missing'): self.call()

    def test_guarded_observation_preserves_ARM9_source_parent_and_rejects_stale_hash(self):
        # Retention-only dependency edge; parser/trace semantics have separate fixtures.
        meta=json.loads((self.child/'preparation.json').read_text())
        bank=next(b for b in reversed(meta['extra_banks']) if b['cpu']==0)
        identity={k:bank[k] for k in fixtures.batch.inventory.IDENTITY}
        run=self.parent/'run-02';run.mkdir()
        (run/'process.json').write_text('{"status":"RETURNED","exit":86}')
        (run/'stderr.log').write_text('native copy mapping unresolved available=16\n')
        observation=self.child/'guard-frontier.json'
        observation.write_text(json.dumps(dict(identity,observation_kind='live_frontier_prefix',origin_run=str(run))))
        digest=hashlib.sha256((self.parent/'preparation.json').read_bytes()).hexdigest()
        report=dict(schema='ivalice-observed-overlay-root-v1',identity=identity,parent=str(self.parent),
            origin_run=str(run),evidence=str(observation),guard_cases=dict(source_preparation_sha256='0'*64))
        path=self.child/'observed-overlay-root.json';path.write_text(json.dumps(report))
        bank.update(root_evidence_kind='observed_frontier_cfg_entry',evidence=str(path))
        meta['extra_banks']=[bank];(self.child/'preparation.json').write_text(json.dumps(meta))
        with self.assertRaisesRegex(ValueError,'guarded-source parent'):
            self.call(apply=True,manifest=self.manifest)
        self.assertFalse(self.manifest.exists());self.assertTrue((self.native/'ivalice_dev_boot.exe').exists())
        report['guard_cases']['source_preparation_sha256']=digest;path.write_text(json.dumps(report))
        self.call(apply=True,manifest=self.manifest)
        self.assertTrue((self.parent/'authored_cpu0.c').exists())
        self.assertTrue((self.parent/'copy_cpu0_0.c').exists())
        self.assertFalse((self.native/'ivalice_dev_boot.exe').exists())
        self.assertFalse((self.parent/'image1.bin').exists())

    def test_reparse_alias_rejected_without_link_privilege(self):
        from types import SimpleNamespace
        original = Path.lstat; target = self.parent / 'image0.bin'
        def reparse(path, *args, **kwargs):
            info = original(path, *args, **kwargs)
            return SimpleNamespace(st_mode=info.st_mode, st_file_attributes=0x400) if path == target else info
        with patch.object(Path, 'lstat', reparse):
            with self.assertRaisesRegex(ValueError, 'reparse'): self.call()

    def test_recursive_self_reference_refused_before_deletion(self):
        meta = json.loads((self.parent / 'preparation.json').read_text())
        bank = meta['extra_banks'][0]
        bank.update(root_evidence_kind='inline_switch_case_cfg_entry',
                    evidence=str(self.child / 'inline-switch-batch.json'))
        report = json.loads((self.child / 'inline-switch-batch.json').read_text())
        report['groups'].append(dict(id=bank['id'], identity={k:bank[k] for k in fixtures.batch.inventory.IDENTITY}))
        (self.parent / 'preparation.json').write_text(json.dumps(meta))
        report['parent_preparation_sha256'] = hashlib.sha256((self.parent / 'preparation.json').read_bytes()).hexdigest()
        (self.child / 'inline-switch-batch.json').write_text(json.dumps(report))
        with self.assertRaisesRegex(ValueError, 'cycle'): self.call(apply=True, manifest=self.manifest)
        self.assertTrue((self.build / 'discard.obj').exists()); self.assertFalse(self.manifest.exists())


if __name__ == '__main__': unittest.main()
