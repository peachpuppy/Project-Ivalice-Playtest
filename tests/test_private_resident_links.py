"""Authored-only checks for offline resident constant-link gap preparation."""
import hashlib
import json
from pathlib import Path
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import prepare_private_resident_links as links
import extend_private_resident_region as region
import test_private_resident_region as fixtures

BASE = fixtures.BASE


def slot(origin, target, kind='f'):
    return f'static NdsLinkSlot _lnk_{origin:08X}_{kind} = {{0, 0u, 0x{target:08X}u, 0}};\n'


class LinkPlannerTests(unittest.TestCase):
    def test_supported_branch_modes_and_sign_extension(self):
        raw = bytearray(32)
        raw[0:4] = (0xea000000).to_bytes(4, 'little')
        self.assertEqual(links.branch_target(raw, BASE, BASE, 'arm'), (BASE+8, 'arm'))
        raw[0:4] = (0xfb000000).to_bytes(4, 'little')
        self.assertEqual(links.branch_target(raw, BASE, BASE, 'arm'), (BASE+10, 'thumb'))
        raw[4:6] = (0xe7fc).to_bytes(2, 'little')
        self.assertEqual(links.branch_target(raw, BASE, BASE+4, 'thumb'), (BASE, 'thumb'))
        raw[6:8] = (0xd0fe).to_bytes(2, 'little')
        self.assertEqual(links.branch_target(raw, BASE, BASE+6, 'thumb'), (BASE+6, 'thumb'))
        for instruction in (0xde00, 0xdf00, 0xf000):
            raw[6:8] = instruction.to_bytes(2, 'little')
            self.assertIsNone(links.branch_target(raw, BASE, BASE+6, 'thumb'))
        self.assertIsNone(links.branch_target(raw, BASE, BASE+1, 'arm'))
        self.assertIsNone(links.branch_target(raw, BASE, BASE+32, 'thumb'))

    def test_link_evidence_rejects_wrong_mode_unaligned_and_unverified_predecessor(self):
        raw = (0xea000000).to_bytes(4, 'little') + bytes(28)
        known = {(BASE, 'arm'), (BASE+12, 'thumb')}
        source = (slot(BASE, BASE+8, 'b') + slot(BASE, BASE+9, 'b') +
                  slot(BASE+14, BASE+15) + slot(BASE+18, BASE+19) +
                  slot(BASE+15, BASE+15) + slot(BASE+2, BASE+2) + slot(BASE+32, BASE+32))
        roots, counts = links.collect_links([source], known, raw, BASE)
        self.assertEqual(set(roots), {(BASE+8, 'arm'), (BASE+14, 'thumb')})
        self.assertEqual(counts['unverified_b'], 1)
        self.assertEqual(counts['unverified_f'], 2)
        self.assertEqual(counts['outside_image_or_unaligned'], 2)

    def test_complete_runs_budget_and_mode_identity(self):
        known = {(BASE+8, 'arm'), (BASE+8, 'thumb')}
        roots = {(BASE, mode): {'references': 1, 'kinds': {'f'}} for mode in links.WIDTH}
        planned, report = links.plan_gaps(known, roots, BASE, bytes(16), 5, 4)
        self.assertEqual(planned, {(BASE, 'arm'), (BASE+4, 'arm')})
        self.assertEqual(report['deferred']['entry_budget'], 1)
        planned, _ = links.plan_gaps(known, roots, BASE, bytes(16), 6, 4)
        self.assertEqual(len(planned), 6)
        self.assertIn((BASE, 'arm'), planned)
        self.assertIn((BASE, 'thumb'), planned)
        with self.assertRaises(ValueError):
            links.plan_gaps(known, roots, BASE, bytes(16), 0)
        with self.assertRaises(ValueError):
            links.plan_gaps(known, roots, BASE, bytes(16), 8, 65)
        for address in (BASE-2, BASE+1, BASE+16):
            with self.assertRaisesRegex(ValueError, 'aligned link'):
                links.plan_gaps(known, {(address, 'thumb'): {'references': 1}}, BASE, bytes(16), 8)

    def test_open_long_and_image_end_runs_are_deferred(self):
        roots = {(BASE, 'thumb'): {'references': 1, 'kinds': {'f'}}}
        planned, report = links.plan_gaps({(BASE+12, 'thumb')}, roots, BASE, bytes(16), 8, 4)
        self.assertFalse(planned)
        self.assertEqual(report['deferred']['not_closed_within_gap_limit'], 1)
        planned, _ = links.plan_gaps(set(), roots, BASE, bytes(8), 8, 4)
        self.assertFalse(planned)

    def test_false_fallthrough_after_unconditional_branches_is_not_evidence(self):
        raw = bytearray(32)
        raw[0:4] = (0xea000000).to_bytes(4, 'little')  # B A+8, not A+4.
        raw[12:14] = (0xe000).to_bytes(2, 'little')  # B A+16, not A+14.
        known = {(BASE, 'arm'), (BASE+12, 'thumb')}
        source = slot(BASE+4, BASE+4) + slot(BASE+14, BASE+15)
        roots, counts = links.collect_links([source], known, raw, BASE)
        self.assertFalse(roots)
        self.assertEqual(counts['unverified_f'], 2)
        raw[0:4] = (0x0a000000).to_bytes(4, 'little')  # Conditional B may fall through.
        raw[12:14] = (0xd000).to_bytes(2, 'little')
        roots, _ = links.collect_links([source], known, raw, BASE)
        self.assertEqual(set(roots), {(BASE+4, 'arm'), (BASE+14, 'thumb')})

    def test_returns_pc_loads_exceptions_and_calls(self):
        for word in (0xe12fff1e, 0xe1a0f00e, 0xe59ff000, 0xe8bd8000, 0xe8b00000, 0xef000000):
            self.assertFalse(links.can_fallthrough(word.to_bytes(4, 'little'), BASE, BASE, 'arm'))
        for word in (0xeb000000, 0xfa000000, 0xe12fff33, 0xe1a00000, 0x012fff1e):
            self.assertTrue(links.can_fallthrough(word.to_bytes(4, 'little'), BASE, BASE, 'arm'))
        for half in (0xe000, 0x4770, 0x46f7, 0xbd00, 0xbc00, 0xc800, 0xbe00, 0xdf00, 0xde00):
            self.assertFalse(links.can_fallthrough(half.to_bytes(2, 'little'), BASE, BASE, 'thumb'))
        for half in (0xd000, 0x4780, 0x46c0, 0xb500, 0xbc01, 0xc801):
            self.assertTrue(links.can_fallthrough(half.to_bytes(2, 'little'), BASE, BASE, 'thumb'))
        pair = bytes.fromhex('00f001f8')
        self.assertTrue(links.can_fallthrough(pair, BASE, BASE, 'thumb'))
        self.assertTrue(links.can_fallthrough(pair, BASE, BASE+2, 'thumb'))

    def test_gap_does_not_walk_past_a_terminator_into_literal_data(self):
        raw = (0xea000000).to_bytes(4, 'little') + bytes(12)
        roots = {(BASE, 'arm'): {'references': 1, 'kinds': {'b'}}}
        planned, report = links.plan_gaps({(BASE+8, 'arm')}, roots, BASE, raw, 8, 4)
        self.assertFalse(planned)
        self.assertEqual(report['deferred']['nonsequential_or_undecoded_instruction'], 1)
        conditional = (0x0a000000).to_bytes(4, 'little') + bytes(12)
        planned, _ = links.plan_gaps({(BASE+8, 'arm')}, roots, BASE, conditional, 8, 4)
        self.assertEqual(planned, {(BASE, 'arm'), (BASE+4, 'arm')})

    def test_terminal_blocks_emit_endpoint_without_literal_tail_and_follow_exact_edge(self):
        raw = bytearray(32)
        raw[0:4] = (0xea000000).to_bytes(4, 'little')  # B BASE+8.
        raw[8:12] = (0xe1a00000).to_bytes(4, 'little')
        raw[12:16] = (0xe12fff1e).to_bytes(4, 'little')  # BX LR.
        roots = {(BASE, 'arm'): {'references': 1, 'kinds': {'b'}}}
        planned, report = links.plan_gaps({(BASE+16, 'arm')}, roots, BASE, raw, 8, 4, terminals=True)
        self.assertEqual(planned, {(BASE, 'arm'), (BASE+8, 'arm'), (BASE+12, 'arm')})
        self.assertNotIn((BASE+4, 'arm'), planned)
        self.assertEqual(report['discovered_direct_targets'], 1)
        self.assertEqual(report['selected_endpoints'], {'direct_branch': 1, 'return': 1})
        emitted_tail = slot(BASE+4, BASE+4)
        self.assertFalse(links.collect_links([emitted_tail], {(BASE, 'arm')}, raw, BASE)[0])
        limited, _ = links.plan_gaps(set(), roots, BASE, raw, 2, 4, terminals=True)
        self.assertEqual(limited, {(BASE, 'arm')})  # Never publish half the two-entry return block.

    def test_terminal_mode_switch_identity_and_unknown_are_kept_separate(self):
        raw = bytearray(32)
        raw[0:4] = (0xfa000000).to_bytes(4, 'little')  # BLX BASE+8, Thumb target.
        raw[4:8] = (0xe12fff1e).to_bytes(4, 'little')
        raw[8:10] = (0x4770).to_bytes(2, 'little')
        raw[16:18] = (0xbe00).to_bytes(2, 'little')  # BKPT is not a normal block endpoint.
        roots = {(BASE, 'arm'): {'references': 1, 'kinds': {'b'}},
                 (BASE+16, 'thumb'): {'references': 1, 'kinds': {'b'}}}
        planned, report = links.plan_gaps({(BASE+8, 'arm')}, roots, BASE, raw, 8, 4, terminals=True)
        self.assertEqual(planned, {(BASE, 'arm'), (BASE+4, 'arm'), (BASE+8, 'thumb')})
        self.assertNotIn((BASE+10, 'thumb'), planned)
        self.assertEqual(report['deferred']['nonsequential_or_undecoded_instruction'], 1)
        self.assertIsNone(links.terminal_kind(raw, BASE, BASE, 'arm'))
        self.assertIsNone(links.terminal_kind(raw, BASE, BASE+16, 'thumb'))

    def test_exact_terminal_loop_is_bounded_and_thumb_return_has_no_successor(self):
        raw = bytearray(32)
        raw[0:2] = (0xe002).to_bytes(2, 'little')  # B BASE+8.
        raw[8:10] = (0xe7fa).to_bytes(2, 'little')  # B BASE+0.
        raw[16:18] = (0xbd00).to_bytes(2, 'little')
        roots = {(BASE, 'thumb'): {'references': 1, 'kinds': {'b'}},
                 (BASE+16, 'thumb'): {'references': 1, 'kinds': {'b'}}}
        planned, report = links.plan_gaps(set(), roots, BASE, raw, 8, 4, terminals=True)
        self.assertEqual(planned, {(BASE, 'thumb'), (BASE+8, 'thumb'), (BASE+16, 'thumb')})
        self.assertEqual(report['discovered_direct_targets'], 1)
        for instruction in (0xe59ff000, 0xe1a0f00e, 0xe8bd8000):
            self.assertIsNotNone(links.terminal_kind(instruction.to_bytes(4, 'little'), BASE, BASE, 'arm'))
        self.assertIsNone(links.terminal_kind((0x0a000000).to_bytes(4, 'little'), BASE, BASE, 'arm'))


    def test_load_pc_endpoints_defer_byte_and_unsupported_addressing_forms(self):
        for word in (0xe590f000, 0xe59ff000, 0xe490f004, 0xe5b0f004, 0xe790f001):
            with self.subTest(word=hex(word)):
                self.assertEqual(links.terminal_kind(word.to_bytes(4, 'little'), BASE, BASE, 'arm'), 'indirect_branch')
        for word in (0xe5d0f000, 0xe4d0f004, 0xe4b0f004, 0xe4bff004,
                     0xe5bff004, 0xe79ff00f, 0xe790f011):
            with self.subTest(word=hex(word)):
                raw = word.to_bytes(4, 'little')
                self.assertIsNone(links.terminal_kind(raw, BASE, BASE, 'arm'))
                planned, _ = links.plan_gaps(set(), {(BASE, 'arm'): {'references': 1, 'kinds': {'b'}}},
                                            BASE, raw, 4, 4, terminals=True)
                self.assertFalse(planned)


class LinkPreparationTests(unittest.TestCase):
    def setUp(self):
        # Reuse only the existing authored fixture builder, not its test suite.
        self.fixture = fixtures.RegionTests('test_row_checks_follow_shared_validation_descriptor')
        self.fixture.setUp()
        self.addCleanup(self.fixture.doCleanups)
        f = self.fixture
        raw = bytearray(f.raw)
        raw[8:12] = (0xe1a00000).to_bytes(4, 'little')  # Sequential ARM MOV.
        raw[30:32] = (0xd000).to_bytes(2, 'little')  # Conditional Thumb B to BASE+34.
        f.raw = bytes(raw)
        (f.pkg/'image0.bin').write_bytes(f.raw)
        f.make_config('authored_cpu0', 'cpu0.toml', 0, BASE, f.raw, {(BASE, 'arm')})
        arm = {(BASE+i, 'arm') for i in (0, 8, 20, 36)}
        (f.pkg/'authored_cpu0_dispatch.c').write_text(fixtures.dispatch('authored_cpu0', arm))
        thumb = {(BASE+i, 'thumb') for i in (6, 30, 38)}
        f.make_config(f.old, f.old+'.toml', 0, BASE, f.raw, thumb)
        (f.pkg/(f.old+'_dispatch.c')).write_text(fixtures.dispatch(f.old, thumb))
        (f.pkg/(f.old+'.bin')).write_bytes(f.raw)
        f.meta['extra_banks'][0].update(entry_count=3, source_sha256=hashlib.sha256(f.raw).hexdigest())
        (f.pkg/'authored_cpu0.c').write_text(slot(BASE+12, BASE+12))
        (f.pkg/(f.old+'.c')).write_text(slot(BASE+32, BASE+33) + slot(BASE+30, BASE+35, 'b'))
        f.meta['resident_region'] = {'resident_keys_before': 999999, 'resident_keys_after': 999999}
        f.save_meta()
        self.args = SimpleNamespace(package=f.pkg, out=f.root/'static-child', source=f.args.source,
                                    private_root=f.root, max_new_entries=32, max_gap_entries=4,
                                    chunk_entries=4, plan_only=False)

        def emit(command, **kwargs):
            config = Path(command[command.index('--config')+1]).read_text()
            f.mode = 'thumb' if 'mode="thumb"' in config else 'arm'
            f.emit(command, **kwargs)
            name = command[command.index('--bank')+1]
            stage = Path(command[command.index('--out')+1])
            addresses = [int(a) for a, _, _ in region.ENTRY.findall(config)]
            end = max(addresses) + links.WIDTH[f.mode]
            (stage/(name+'.c')).write_text(slot(end, end | (f.mode=='thumb')))
        self.emit_patch = patch.object(region.subprocess, 'run', side_effect=emit)
        self.emit_patch.start()
        self.addCleanup(self.emit_patch.stop)

    def test_both_modes_actual_delta_and_parent_preservation(self):
        f = self.fixture
        before = {p.relative_to(f.pkg): p.read_bytes() for p in f.pkg.rglob('*') if p.is_file()}
        report = links.prepare(self.args)
        self.assertEqual(report['resident_keys_before'], 7)
        self.assertEqual(report['resident_keys_after'], 12)
        self.assertEqual(report['added_by_mode'], {'arm': 2, 'thumb': 3})
        self.assertEqual(report['verified_link_targets_before'], 3)
        self.assertEqual(report['verified_link_targets_after'], 0)
        self.assertEqual(report['input_link_targets_registered'], 3)
        self.assertEqual(report['execution'], 'NOT_RUN')
        self.assertEqual(len(f.calls), 2)
        self.assertEqual(report['total_banks_after'], 5)
        self.assertNotEqual(report['dispatch_digest_before'], report['dispatch_digest_after'])
        for path, data in before.items():
            self.assertEqual((f.pkg/path).read_bytes(), data)
        meta = json.loads((self.args.out/'preparation.json').read_text())
        keys, _ = region.existing_keys(self.args.out, meta['images'], meta['extra_banks'], 0)
        self.assertTrue({(BASE+36, 'arm'), (BASE+36, 'thumb')} <= keys)
        self.assertEqual(meta['resident_link_batch']['resident_keys_after'], 12)
        self.assertEqual(meta['current_preparation_operation'], 'resident_link_batch')
        self.assertTrue((self.args.out/'link-translation-arm').is_dir())
        self.assertTrue((self.args.out/'link-translation-thumb').is_dir())

    def test_static_rejection_is_accounted_without_required_runtime_frontier(self):
        self.fixture.behavior = lambda batch: {BASE+12} & set(batch)
        report = links.prepare(self.args)
        self.assertEqual(report['added_dispatch_keys'], 4)
        self.assertEqual(report['input_link_targets_registered'], 2)
        self.assertEqual(report['verified_link_targets_after'], 1)
        self.assertEqual(report['generation']['arm']['dropped_speculative_entries'], 1)
        self.assertFalse(any(row['contains_frontier'] for row in report['generation']['arm']['attempts']))

    def test_terminal_preparation_omits_unreachable_generated_tail(self):
        f = self.fixture
        raw = bytearray(f.raw)
        raw[12:16] = (0xe12fff1e).to_bytes(4, 'little')
        raw[32:34] = (0xbd00).to_bytes(2, 'little')
        f.raw = bytes(raw)
        (f.pkg/'image0.bin').write_bytes(f.raw)
        (f.pkg/(f.old+'.bin')).write_bytes(f.raw)
        f.make_config('authored_cpu0', 'cpu0.toml', 0, BASE, f.raw, {(BASE, 'arm')})
        f.make_config(f.old, f.old+'.toml', 0, BASE, f.raw, {(BASE+i, 'thumb') for i in (6, 30, 38)})
        f.meta['extra_banks'][0]['source_sha256'] = hashlib.sha256(f.raw).hexdigest()
        f.save_meta()
        self.args.terminal_blocks = True
        report = links.prepare(self.args)
        self.assertEqual(report['added_by_mode'], {'arm': 1, 'thumb': 3})
        self.assertEqual(report['input_link_targets_registered'], 3)
        meta = json.loads((self.args.out/'preparation.json').read_text())
        keys, _ = region.existing_keys(self.args.out, meta['images'], meta['extra_banks'], 0)
        self.assertNotIn((BASE+16, 'arm'), keys)
        self.assertEqual(report['plan']['selected_endpoints']['return'], 2)

    def test_plan_only_never_creates_output_or_invokes_translator(self):
        self.args.plan_only = True
        result = links.prepare(self.args)
        self.assertEqual(result['planned_dispatch_keys'], 5)
        self.assertFalse(self.args.out.exists())
        self.assertFalse(self.fixture.calls)

    def test_immutable_bank_reuse_never_links_mutable_main_or_authored_inputs(self):
        f = self.fixture
        report = links.prepare(self.args)
        storage = report['parent_storage']
        self.assertGreater(storage['copied_bytes'], 0)
        for name in ('private_main.c', 'authored_cpu0.c', 'cpu0.toml', 'image0.bin'):
            self.assertFalse((f.pkg/name).samefile(self.args.out/name))
        if storage['linked_files']:
            self.assertEqual(storage['linked_files'], len(region.BANK_FILES))
            self.assertTrue((f.pkg/(f.old+'.c')).samefile(self.args.out/(f.old+'.c')))
        self.assertEqual(storage['linked_bytes'] + storage['copied_bytes'],
                         sum((f.pkg/name).stat().st_size for name in region.parent_files(f.meta)))

    def test_unsupported_hardlinks_fall_back_to_independent_copies(self):
        with patch.object(links.os, 'link', side_effect=OSError('authored unsupported filesystem')):
            report = links.prepare(self.args)
        self.assertEqual(report['parent_storage']['linked_files'], 0)
        self.assertEqual(report['parent_storage']['linked_bytes'], 0)
        self.assertFalse((self.fixture.pkg/(self.fixture.old+'.c')).samefile(self.args.out/(self.fixture.old+'.c')))

    def test_overlay_same_address_is_not_a_resident_source_or_modified(self):
        f = self.fixture
        name = 'copy_cpu0_1'
        f.meta['extra_banks'].append(dict(id=name, cpu=0, runtime_start=BASE, source_start=BASE,
                                         size=128, entry_count=1, source_kind='owned_rom_overlay',
                                         overlay_sha256='authored distinct overlay identity'))
        for suffix in region.BANK_FILES:
            (f.pkg/(name+suffix)).write_bytes(b'authored overlay ' + suffix.encode())
        (f.pkg/(name+'.c')).write_text(slot(BASE+10, BASE+11))
        f.save_meta()
        report = links.prepare(self.args)
        self.assertEqual(report['verified_link_targets_before'], 3)
        for suffix in region.BANK_FILES:
            self.assertEqual((f.pkg/(name+suffix)).read_bytes(), (self.args.out/(name+suffix)).read_bytes())

    def test_wrong_source_and_resource_limits_fail_before_output(self):
        f = self.fixture
        binary = f.pkg/(f.old+'.bin')
        binary.write_bytes(f.raw[::-1])
        with self.assertRaisesRegex(ValueError, 'bytes differ'):
            links.prepare(self.args)
        self.assertFalse(self.args.out.exists())
        binary.write_bytes(f.raw)
        with patch.object(region, 'MAX_BANKS', 4), self.assertRaisesRegex(ValueError, 'bank slots'):
            links.prepare(self.args)
        self.assertFalse(self.args.out.exists())
        self.args.out.mkdir()
        with self.assertRaisesRegex(ValueError, 'fresh'):
            links.prepare(self.args)
        self.assertFalse(f.calls)


if __name__ == '__main__':
    unittest.main()
