"""Native-vs-reference comparison harness, using synthetic dumps and logs only (no game data)."""
from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import compare_native_reference as cmp  # noqa: E402
import native_run_checks  # noqa: E402

RAM = 0x400000
VBLANK = 0x023FFC3C  # first default ignore entry


def ram_image(changes=()):
    data = bytearray(RAM)
    data[0x1000:0x1010] = bytes(range(16))  # some non-zero content
    for address, value in changes:
        data[address - native_run_checks.RAM_BASE] = value
    return bytes(data)


class FakeRun:
    """Writes a run folder shaped like tools/run_dev_boot.py output."""

    def __init__(self, root, name, *, instructions=1000, reason='input replay observation limit', pc='02000800',
                 status='RETURNED', exit_code=1, dumps=None, hashes=None, bmps=None, save=b'\xff' * 64,
                 pages=None, extra_lines=()):
        self.dir = Path(root) / name
        self.dir.mkdir()
        lines = ['DEV_RAM_TOOLS dumps=%d pokes=0' % len(dumps or {})]
        ram_dir = Path(root) / (name + '-ram')
        for frame, data in (dumps or {}).items():
            ram_dir.mkdir(exist_ok=True)
            path = ram_dir / ('ram-%d.bin' % frame)
            path.write_bytes(data)
            lines.append('DEV_RAM_DUMP frame=%d path=%s' % (frame, path))
        for frame, (top, bottom) in (hashes or {}).items():
            lines.append('DEV_SCREEN_HASH frame=%d top=%016x bottom=%016x' % (frame, top, bottom))
        for frame, (top, bottom) in (bmps or {}).items():
            folder = self.dir / 'sampled-frames' / ('frame-%d' % frame)
            folder.mkdir(parents=True)
            (folder / 'top.bmp').write_bytes(b'BM' + top)
            (folder / 'bottom.bmp').write_bytes(b'BM' + bottom)
            lines.append('DEV_SAMPLE_FRAME_CAPTURED frame=%d' % frame)
        for n, (rom, dest, fnv) in enumerate(pages or [], 1):
            lines.append('DEV_CARD_PAGE n=%d rom=%08x dest=%08x len=512 fnv=%08x' % (n, rom, dest, fnv))
        if pages is not None:
            lines.append('DEV_CARD_PAGES count=%d digest=%08x' % (len(pages), sum(p[2] for p in pages) & 0xffffffff))
        lines.extend(extra_lines)
        lines.append('DEV_BOOT_STOP reason=%s cpu=0 pc=%s mode=arm instructions=%d' % (reason, pc, instructions))
        (self.dir / 'stderr.log').write_text('\n'.join(lines) + '\n')
        (self.dir / 'process.json').write_text(json.dumps(dict(status=status, exit=exit_code, elapsed_seconds=1.0)))
        if save is not None:
            (self.dir / 'save-memory.bin').write_bytes(save)


def stream(n=20, changed=(), shift=None):
    """Screen hash stream: frame f -> (f, f+1000) unless changed/shifted."""
    out = {}
    for frame in range(1, n + 1):
        source = frame
        if shift and shift[0] <= frame <= shift[1]:
            source = frame + shift[2]
        out[frame] = (source, source + 1000)
        if frame in changed:
            out[frame] = (0xdead, 0xbeef)
    return out


class Tmp(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)


class ByteDiffs(unittest.TestCase):
    def test_runs_merge_nearby_bytes_and_count_only_differing_ones(self):
        a = bytes(64)
        b = bytearray(a)
        b[3] = b[5] = 1
        b[40] = 1
        addresses = native_run_checks.diff_addresses(a, bytes(b), 0x100)
        self.assertEqual(addresses, [0x103, 0x105, 0x128])
        self.assertEqual(native_run_checks.to_runs(addresses), [[0x103, 0x106, 2], [0x128, 0x129, 1]])

    def test_length_difference_counts_as_changed(self):
        self.assertEqual(native_run_checks.diff_addresses(b'ab', b'abcd'), [2, 3])

    def test_full_dump_region_table(self):
        config = native_run_checks.load_config()
        ref = ram_image()
        nat = ram_image([(0x02100000, 7), (0x02100001, 7), (0x023E0010, 9), (VBLANK, 1)])
        result = native_run_checks.compare_memory(ref, nat, config)
        self.assertEqual(result['status'], native_run_checks.FAIL)
        self.assertEqual(result['changed_bytes'], 3)
        self.assertEqual(result['ignored_bytes'], 1)
        self.assertEqual(result['ignored_by_entry'], {'sdk-vblank-counter': 1})
        rows = {row['region']: row for row in result['regions']}
        self.assertEqual(rows['arm9-main']['changed_bytes'], 2)
        self.assertEqual(rows['arm9-main']['changed_runs'], 1)
        self.assertEqual(rows['arm7-main']['changed_bytes'], 1)
        self.assertEqual(rows['shared-system']['ignored_bytes'], 1)
        self.assertEqual(result['blocks'][0], dict(block='0x02100000-0x0210FFFF', changed_bytes=2))

    def test_ignored_only_and_identical_mode(self):
        config = native_run_checks.load_config()
        ref, nat = ram_image(), ram_image([(VBLANK, 3)])
        self.assertEqual(native_run_checks.compare_memory(ref, nat, config)['status'], native_run_checks.PASS_IGNORED)
        self.assertEqual(native_run_checks.compare_memory(ref, nat, config, identical=True)['status'], native_run_checks.FAIL)
        self.assertEqual(native_run_checks.compare_memory(ref, ref, config)['status'], native_run_checks.PASS)

    def test_host_clock_rtc_copy_is_ignored_even_in_identical_mode(self):
        # Two launches minutes apart differ in the RTC minute/second bytes (0x027FFDED-EE).
        config = native_run_checks.load_config()
        ref, nat = ram_image([(0x023FFDED, 0x14), (0x023FFDEE, 0x27)]), ram_image([(0x023FFDED, 0x16),
                                                                                  (0x023FFDEE, 0x25)])
        result = native_run_checks.compare_memory(ref, nat, config, identical=True)
        self.assertEqual(result['status'], native_run_checks.PASS_IGNORED)
        self.assertEqual(result['ignored_by_entry'], {'rtc-copy-host-clock': 2})
        vblank = native_run_checks.compare_memory(ram_image(), ram_image([(VBLANK, 1)]), config, identical=True)
        self.assertEqual(vblank['status'], native_run_checks.FAIL)

    def test_command_line_ignore_and_bad_entries(self):
        config = native_run_checks.load_config(extra_ignore=['0x02100000-0x02100002:test stack'])
        result = native_run_checks.compare_memory(ram_image(), ram_image([(0x02100001, 5)]), config)
        self.assertEqual(result['status'], native_run_checks.PASS_IGNORED)
        with self.assertRaises(ValueError):
            native_run_checks.load_config(extra_ignore=['0x10-0x10'])

    def test_every_default_ignore_entry_is_documented(self):
        data = json.loads(native_run_checks.DEFAULT_CONFIG.read_text())
        for entry in data['ignore']:
            self.assertTrue(entry['why'].strip() and entry['status'].strip(), entry['name'])
            self.assertLess(native_run_checks.number(entry['start']), native_run_checks.number(entry['end']))
            self.assertTrue(native_run_checks.RAM_BASE <= native_run_checks.number(entry['start']) < native_run_checks.RAM_BASE + RAM)


MUL64, ADD64 = 0x5D588B656C078965, 0x269EC3
CTX64 = 0x02126004
CTX16 = 0x022F13E8


def with_rng(x64=None, x16=None, rand=None):
    """Synthetic RAM image with the main Rand32 context, one 16-bit context and C rand() state."""
    data = bytearray(ram_image())
    if x64 is not None:
        data[CTX64 - native_run_checks.RAM_BASE:CTX64 - native_run_checks.RAM_BASE + 24] = (x64.to_bytes(8, 'little') + MUL64.to_bytes(8, 'little')
                                                                + ADD64.to_bytes(8, 'little'))
    if x16 is not None:
        data[CTX16 - native_run_checks.RAM_BASE:CTX16 - native_run_checks.RAM_BASE + 12] = (x16.to_bytes(4, 'little') + (0x5D588B65).to_bytes(4, 'little')
                                                                + (0x269EC3).to_bytes(4, 'little'))
    if rand is not None:
        data[0x0211BD2C - native_run_checks.RAM_BASE:0x0211BD30 - native_run_checks.RAM_BASE] = rand.to_bytes(4, 'little')
    return bytes(data)


def draws(x, n, mul=MUL64, add=ADD64, bits=64):
    for _ in range(n):
        x = (x * mul + add) & ((1 << bits) - 1)
    return x


class Rng(unittest.TestCase):
    def setUp(self):
        self.config = native_run_checks.load_config()

    def run_pair(self, ref, nat):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        a = FakeRun(temp.name, 'a', dumps={100: ref}).dir
        b = FakeRun(temp.name, 'b', dumps={100: nat}).dir
        return native_run_checks.check_rng(native_run_checks.collect_run(a), native_run_checks.collect_run(b), self.config)

    def test_distance_both_directions(self):
        x = 0x58EA53DAF9082EE1
        self.assertEqual(native_run_checks.lcg_distance(x, draws(x, 7), MUL64, ADD64, (1 << 64) - 1, 100), 7)
        self.assertEqual(native_run_checks.lcg_distance(draws(x, 7), x, MUL64, ADD64, (1 << 64) - 1, 100), -7)
        self.assertIsNone(native_run_checks.lcg_distance(x, x + 1, MUL64, ADD64, (1 << 64) - 1, 100))

    def test_same_states_pass(self):
        check = self.run_pair(with_rng(x64=5, x16=9, rand=1), with_rng(x64=5, x16=9, rand=1))
        self.assertEqual(check['status'], native_run_checks.PASS, check['summary'])
        self.assertIn('same number of draws', check['summary'])
        states = check['frames'][0]['states']
        self.assertEqual({s['generator'] for s in states}, {'main-rand32', 'c-rand', 'rand16-contexts'})
        # The 64-bit context's own mul/add tail is not reported as a 16-bit context.
        self.assertEqual([s['address'] for s in states if s['generator'] == 'rand16-contexts'], ['0x022F13E8'])

    def test_main_rng_draws_apart(self):
        check = self.run_pair(with_rng(x64=1234), with_rng(x64=draws(1234, 5)))
        self.assertEqual(check['status'], native_run_checks.FAIL)
        main = next(s for s in check['frames'][0]['states'] if s['generator'] == 'main-rand32')
        self.assertEqual((main['draws_apart'], main['note']), (5, 'native is 5 draw(s) ahead'))

    def test_context_seeded_one_vblank_apart(self):
        check = self.run_pair(with_rng(x16=0xA47), with_rng(x16=0xA46))
        row = next(s for s in check['frames'][0]['states'] if s['generator'] == 'rand16-contexts')
        self.assertEqual(row['address'], '0x022F13E8')
        self.assertIsNone(row['draws_apart'])
        self.assertIn('different seed (states differ by -1', row['note'])
        self.assertEqual(check['status'], native_run_checks.FAIL)

    def test_static_image_pools_are_not_contexts(self):
        data = bytearray(ram_image())
        data[0x1EB80:0x1EB88] = (0x5D588B65).to_bytes(4, 'little') + (0x269EC3).to_bytes(4, 'little')
        gen = next(g for g in self.config['rng'] if g['kind'] == 'scan-lcg32-context')
        self.assertEqual(native_run_checks.rng_states(bytes(data), gen), {})


class Screens(unittest.TestCase):
    def test_divergence_then_match_again_and_lag(self):
        ref = stream(20)
        nat = stream(20, shift=(5, 8, 2))  # native shows frame f+2's picture on frames 5..8
        frames, mismatched, stretches = native_run_checks.screen_stretches(ref, nat)
        self.assertEqual(mismatched, [5, 6, 7, 8])
        self.assertEqual(stretches, [dict(first_diverged=5, last_diverged=8, matched_again_at=9)])
        self.assertEqual(native_run_checks.estimate_lag(ref, nat, mismatched), {2: 4})

    def test_still_different_at_end(self):
        _, _, stretches = native_run_checks.screen_stretches(stream(10), stream(10, changed=(9, 10)))
        self.assertEqual(stretches, [dict(first_diverged=9, last_diverged=10, matched_again_at=None)])


class CompareRuns(Tmp):
    def pair(self, ref_kwargs=None, nat_kwargs=None):
        base = dict(dumps={100: ram_image(), 200: ram_image()}, hashes=stream(20), bmps={20: (b'top', b'bottom')},
                    pages=[(0x1000, 0x02200000, 0xaa), (0x1200, 0x02200200, 0xbb), (0x1400, 0x02200400, 0xcc)])
        ref = FakeRun(self.root, 'ref', **dict(base, **(ref_kwargs or {})))
        nat = FakeRun(self.root, 'nat', **dict(base, **(nat_kwargs or {})))
        return ref.dir, nat.dir

    def test_identical_runs_match_in_both_modes(self):
        ref, nat = self.pair()
        for identical in (False, True):
            result = native_run_checks.compare_runs(ref, nat, settled=[20], identical=identical)
            self.assertEqual(result['verdict'], 'MATCH', result['verdict_text'])
        self.assertIn('VERDICT: MATCH', result['verdict_text'])
        self.assertIn('Identical mode: only host-clock', result['verdict_text'])

    def test_timing_only_native_differences_still_match(self):
        ref, nat = self.pair(nat_kwargs=dict(instructions=800, pc='02000900', hashes=stream(20, shift=(5, 8, 2)),
                                             dumps={100: ram_image(), 200: ram_image([(VBLANK, 1)])}))
        result = native_run_checks.compare_runs(ref, nat, settled=[20])
        self.assertEqual(result['verdict'], 'MATCH_EXCEPT_IGNORED', result['verdict_text'])
        screens = result['checks']['screens']
        self.assertEqual(screens['sources']['log']['stretches'][0]['matched_again_at'], 9)
        self.assertIn('matched again at frame 9', screens['summary'])
        self.assertIn('2 frame(s) ahead', screens['summary'])
        self.assertEqual(result['checks']['stop']['instruction_change_pct'], -20.0)
        strict = native_run_checks.compare_runs(ref, nat, settled=[20], identical=True)
        self.assertEqual(strict['verdict'], 'DIFFERENT')
        self.assertEqual(strict['checks']['stop']['status'], native_run_checks.FAIL)
        self.assertEqual(strict['checks']['ram']['status'], native_run_checks.FAIL)

    def test_screen_line_of_a_wide_run(self):
        line = 'DEV_SCREEN_HASH frame=7 top=00000000000000AB bottom=00000000000000cd'
        for end in ('', ' wide=00000000000000ef width=342'):
            hashes = native_run_checks.parse_log(line + end)['screen_hashes']
            self.assertEqual(hashes, {7: ('00000000000000ab', '00000000000000cd')})

    def test_settled_screen_mismatch_fails(self):
        ref, nat = self.pair(nat_kwargs=dict(bmps={20: (b'top', b'other')}))
        result = native_run_checks.compare_runs(ref, nat, settled=[20])
        self.assertEqual(result['verdict'], 'DIFFERENT')
        self.assertEqual(result['checks']['screens']['settled'][0]['status'], native_run_checks.FAIL)

    def test_settled_frame_not_captured_is_incomplete(self):
        ref, nat = self.pair()
        result = native_run_checks.compare_runs(ref, nat, settled=[999])
        self.assertEqual(result['verdict'], 'INCOMPLETE')

    def test_real_ram_difference_and_region_report(self):
        ref, nat = self.pair(nat_kwargs=dict(dumps={100: ram_image(), 200: ram_image([(0x0212B804, 0xE7)])}))
        result = native_run_checks.compare_runs(ref, nat, settled=[20])
        self.assertEqual(result['verdict'], 'DIFFERENT')
        frame = result['checks']['ram']['frames'][1]
        self.assertEqual((frame['frame'], frame['changed_bytes']), (200, 1))
        self.assertIn('0x0212B804-0x0212B804', frame['runs'][0])
        out = self.root / 'out'
        native_run_checks.write_outputs(out, result)
        table = (out / 'regions.md').read_text()
        self.assertIn('| arm9-main | 0x02000000-0x023DFFFF | 1 | 1 | 0 |', table)
        self.assertEqual(json.loads((out / 'comparison.json').read_text())['verdict'], 'DIFFERENT')
        self.assertTrue((out / 'verdict.txt').read_text().startswith('VERDICT: DIFFERENT'))

    def test_timing_only_candidate_is_named_but_still_counted(self):
        ref, nat = self.pair(nat_kwargs=dict(dumps={100: ram_image(), 200: ram_image([(0x02127628, 0x94)])}))
        check = native_run_checks.compare_runs(ref, nat)['checks']['ram']
        self.assertEqual(check['status'], native_run_checks.FAIL)
        self.assertEqual(check['frames'][1]['candidate_bytes'], {'thread-stack-wait-queue': 1})
        self.assertIn('every difference is in known timing-only candidate(s) thread-stack-wait-queue', check['summary'])

    def test_missing_snapshot_is_incomplete(self):
        ref, nat = self.pair(nat_kwargs=dict(dumps={100: ram_image()}))
        result = native_run_checks.compare_runs(ref, nat, ram_frames=[100, 200])
        self.assertEqual(result['checks']['ram']['status'], native_run_checks.INCOMPLETE)
        self.assertEqual(result['verdict'], 'INCOMPLETE')
        # Not requested: only frames both runs have are compared.
        loose = native_run_checks.compare_runs(ref, nat)['checks']['ram']
        self.assertEqual((loose['status'], [r['frame'] for r in loose['frames']]), (native_run_checks.PASS, [100]))

    def test_run_without_dumps_means_ram_not_checked(self):
        ref, nat = self.pair(nat_kwargs=dict(dumps={}))
        check = native_run_checks.compare_runs(ref, nat)['checks']['ram']
        self.assertEqual(check['status'], native_run_checks.NOT_RUN)
        self.assertIn('RAM not checked: no snapshots in the native run', check['summary'])

    def test_card_page_sequence(self):
        pages = [(0x1000, 0x02200000, 0xaa), (0x1200, 0x02200200, 0xbb), (0x1400, 0x02200400, 0xcd)]
        ref, nat = self.pair(nat_kwargs=dict(pages=pages))
        check = native_run_checks.compare_runs(ref, nat)['checks']['card_pages']
        self.assertEqual(check['status'], native_run_checks.FAIL)
        self.assertEqual(check['first_difference']['native'], dict(n=3, rom='00001400', dest='02200400', hash='000000cd'))
        self.assertEqual(check['first_difference']['reference']['hash'], '000000cc')

    def test_card_pages_only_one_side_or_none(self):
        ref, nat = self.pair(nat_kwargs=dict(pages=None))
        self.assertEqual(native_run_checks.compare_runs(ref, nat)['checks']['card_pages']['status'], native_run_checks.NOT_RUN)
        self.assertEqual(native_run_checks.compare_runs(ref, nat, require_card_pages=True)['checks']['card_pages']['status'],
                         native_run_checks.INCOMPLETE)
        none = Path(self.root / 'none')
        none.mkdir()
        a = FakeRun(none, 'a').dir
        b = FakeRun(none, 'b').dir
        self.assertEqual(native_run_checks.compare_runs(a, b)['checks']['card_pages']['status'], native_run_checks.NOT_RUN)

    def test_native_card_mismatch_line_fails(self):
        ref, nat = self.pair(nat_kwargs=dict(extra_lines=['DEV_NATIVE_CARD_MISMATCH page=4 field=dest']))
        self.assertEqual(native_run_checks.compare_runs(ref, nat)['checks']['native_card']['status'], native_run_checks.FAIL)

    def test_native_card_summary_counts(self):
        line = ('DEV_NATIVE_CARD mode=shadow hits=9 pages=0 words=0 charged_ticks=0 fallbacks=registers:0,card:0,'
                'serial:0,code:0,dma:0,dest:0 shadow_match=9 shadow_mismatch=%d shadow_abandoned=0 shadow_pending=0')
        ref, nat = self.pair(nat_kwargs=dict(extra_lines=[line % 0]))
        self.assertEqual(native_run_checks.compare_runs(ref, nat)['checks']['native_card']['status'], native_run_checks.PASS)
        root = self.root / 'second'
        root.mkdir()
        self.root = root
        ref, nat = self.pair(nat_kwargs=dict(extra_lines=[line % 12]))
        check = native_run_checks.compare_runs(ref, nat)['checks']['native_card']
        self.assertEqual((check['status'], check['shadow_mismatch_total']), (native_run_checks.FAIL, 12))

    def test_save_stop_and_process_differences(self):
        ref, nat = self.pair(nat_kwargs=dict(save=b'\xff' * 63 + b'\x00', reason='native stop', status='TIMEOUT_KILLED',
                                             exit_code=None))
        checks = native_run_checks.compare_runs(ref, nat)['checks']
        self.assertEqual(checks['save']['status'], native_run_checks.FAIL)
        self.assertIn('0x0000003F', checks['save']['summary'])
        self.assertEqual(checks['stop']['status'], native_run_checks.FAIL)
        self.assertEqual(checks['process']['status'], native_run_checks.FAIL)

    def test_cli_compare_exit_codes(self):
        ref, nat = self.pair()
        with redirect_stdout(io.StringIO()):
            self.assertEqual(cmp.main(['compare', str(ref), str(nat), '--out', str(self.root / 'o1'),
                                       '--settled', '20', '--expect-identical']), 0)
            self.assertEqual(cmp.main(['compare', str(ref), str(nat), '--out', str(self.root / 'o2'),
                                       '--settled', '999']), 1)


class Running(Tmp):
    def test_environment_and_affinity_helpers(self):
        env = cmp.arm_env({'PATH': 'x', 'IVALICE_DEV_BLOCKS': '1', 'ivalice_dev_window': '1'},
                          {'IVALICE_DEV_NATIVE_CARD': '1'})
        self.assertEqual(env, {'PATH': 'x', 'IVALICE_DEV_NATIVE_CARD': '1'})
        self.assertEqual(cmp.parse_env_options(['IVALICE_DEV_MATH_NOW=1'], ['card']),
                         {'IVALICE_DEV_NATIVE_CARD': '1', 'IVALICE_DEV_MATH_NOW': '1'})
        with self.assertRaises(ValueError):
            cmp.parse_env_options(['PATH=x'], [])
        mask = cmp.affinity_mask((1 << 20) - 1, [12, 14, 16, 18])
        self.assertEqual([cpu for cpu in range(20) if not mask >> cpu & 1], [12, 14, 16, 18])
        with self.assertRaises(ValueError):
            cmp.affinity_mask(1 << 12, [12])
        # Timing reserves CPUs 4-19 (whole cores): only 0-3 and 20-23 remain.
        allowed = cmp.affinity_mask((1 << 24) - 1, [], 0xF0000F)
        self.assertEqual([cpu for cpu in range(24) if allowed >> cpu & 1], [0, 1, 2, 3, 20, 21, 22, 23])
        args = cmp.argparse.Namespace(exclude_cpus='', cpu_mask='0xF0000F')
        self.assertEqual(cmp.cpu_selection(args), ([], 0xF0000F))

    def test_frame_limits(self):
        route = dict(settled_frames=[10], capture_frames=list(range(1, 9)))
        with self.assertRaises(ValueError):
            cmp.route_frames(route, cmp.argparse.Namespace())
        self.assertEqual(cmp.route_frames(dict(settled_frames=[10], ram_frames=[5]), cmp.argparse.Namespace()),
                         ([10], [5], [10]))

    def test_maple_hold_stops_before_launch(self):
        pause = self.root / 'PAUSED.txt'
        pause.write_text('hold')
        launched = []
        with self.assertRaises(SystemExit):
            cmp.run_arm(dict(save='s', seconds=1), exe='e', out=self.root / 'x', env_extra={}, ram_dir=self.root / 'r',
                        ram_frames=[1], capture_frames=[], screen_hash=None, card_pages=False,
                        launch=lambda *a, **k: launched.append(a), pause_file=pause)
        self.assertEqual(launched, [])


class FakeLauncher:
    """Stands in for run_dev_boot.py: makes a deterministic run folder from argv/env.
    Runs whose env holds IVALICE_DEV_NATIVE_CARD write a save with one changed byte."""

    def __init__(self, native_save_changes=False):
        self.calls = []
        self.native_save_changes = native_save_changes

    def __call__(self, argv, env, check):
        self.calls.append((argv, env))
        out = Path(argv[argv.index('--out') + 1])
        out.mkdir()
        save = bytearray(Path(argv[argv.index('--save-source') + 1]).read_bytes())
        native = 'IVALICE_DEV_NATIVE_CARD' in env
        if native and self.native_save_changes:
            save[0] ^= 1
        (out / 'save-memory.bin').write_bytes(bytes(save))
        lines = []
        if 'IVALICE_DEV_RTC_SEED' in env:
            lines.append('DEV_RTC_SEED fixed=%s weekday=1' % env['IVALICE_DEV_RTC_SEED'])
        if 'IVALICE_DEV_RAM_DUMP_DIR' in env:
            for frame in env['IVALICE_DEV_RAM_DUMP_AT'].split(','):
                path = Path(env['IVALICE_DEV_RAM_DUMP_DIR']) / ('ram-%s.bin' % frame)
                path.write_bytes(ram_image([(0x02000100, save[0])]))
                lines.append('DEV_RAM_DUMP frame=%s path=%s' % (frame, path))
        if '--capture-frames' in argv:
            for frame in argv[argv.index('--capture-frames') + 1].split(','):
                folder = out / 'sampled-frames' / ('frame-' + frame)
                folder.mkdir(parents=True)
                (folder / 'top.bmp').write_bytes(b'T' + bytes([save[0]]))
                (folder / 'bottom.bmp').write_bytes(b'B')
        lines.append('DEV_BOOT_STOP reason=input replay observation limit cpu=0 pc=02000000 mode=arm '
                     'instructions=%d' % (900 if native else 1000))
        (out / 'stderr.log').write_text('\n'.join(lines) + '\n')
        (out / 'process.json').write_text(json.dumps(dict(status='RETURNED', exit=1)))


class EndToEnd(Tmp):
    def setUp(self):
        super().setUp()
        self.private = self.root / 'DevBoot'
        self.package = self.private / 'startup-20990101-1'
        self.package.mkdir(parents=True)
        (self.private / 'save.bin').write_bytes(bytes(64))
        (self.private / 'replay.txt').write_text('1 0\n')
        (self.package / 'game.exe').write_bytes(b'exe')
        self.routes = self.root / 'routes.json'
        self.routes.write_text(json.dumps(dict(private_root=str(self.private), routes=dict(
            walk=dict(save='save.bin', replay='replay.txt', settled_frames=[50], ram_frames=[10, 50],
                      capture_frames=[25], load_route='load', known=dict(stop_instructions=1000)),
            load=dict(save='save.bin', replay='replay.txt', settled_frames=[30], ram_frames=[30])))))
        patcher = patch.object(cmp, 'PAUSE_FILE', self.root / 'no-pause.txt')
        patcher.start()
        self.addCleanup(patcher.stop)

    def invoke(self, launcher, *extra):
        argv = ['run', '--routes', str(self.routes), '--route', 'walk', '--package', str(self.package),
                '--label', 'cmp-1', '--ref-exe', str(self.package / 'game.exe'), '--native-option', 'card', *extra]
        captured = {}
        original = cmp.command_run

        def run(args):
            captured['result'] = original(args, launch=launcher)
            return captured['result']

        with patch.object(cmp, 'command_run', run), redirect_stdout(io.StringIO()):
            code = cmp.main(argv)
        return code, captured['result']

    def test_run_two_arms_and_identical_saves(self):
        launcher = FakeLauncher()
        code, result = self.invoke(launcher, '--save-roundtrip')
        self.assertEqual(code, 0, result['verdict_text'])
        self.assertEqual(result['verdict'], 'MATCH')
        self.assertEqual(len(launcher.calls), 2)
        ref_env, nat_env = launcher.calls[0][1], launcher.calls[1][1]
        self.assertNotIn('IVALICE_DEV_NATIVE_CARD', ref_env)
        self.assertEqual(nat_env['IVALICE_DEV_NATIVE_CARD'], '1')
        self.assertEqual(ref_env['IVALICE_DEV_RAM_DUMP_AT'], '10,50')
        argv = launcher.calls[0][0]
        self.assertEqual(argv[argv.index('--capture-frames') + 1], '25,50')
        self.assertIn('--private-root', argv)
        self.assertTrue(result['save_roundtrip']['saves_identical'])
        self.assertEqual(result['known_reference']['status'], native_run_checks.PASS)
        compare_dir = self.package / 'cmp-1-compare'
        self.assertTrue((compare_dir / 'verdict.txt').read_text().startswith('VERDICT: MATCH'))
        self.assertEqual(json.loads((compare_dir / 'manifest.json').read_text())['native']['env'],
                         {'IVALICE_DEV_NATIVE_CARD': '1', 'IVALICE_DEV_RTC_SEED': cmp.DEFAULT_RTC_SEED})
        self.assertEqual(ref_env['IVALICE_DEV_RTC_SEED'], cmp.DEFAULT_RTC_SEED)
        self.assertIn('RTC fixed in both (fixed=%s' % cmp.DEFAULT_RTC_SEED, result['checks']['process']['summary'])

    def test_host_clock_option_leaves_rtc_unseeded(self):
        launcher = FakeLauncher()
        code, result = self.invoke(launcher, '--rtc-seed', 'host')
        self.assertNotIn('IVALICE_DEV_RTC_SEED', launcher.calls[0][1])
        self.assertIn('RTC from the host clock', result['checks']['process']['summary'])

    def test_different_saves_trigger_four_loads(self):
        launcher = FakeLauncher(native_save_changes=True)
        code, result = self.invoke(launcher, '--save-roundtrip')
        self.assertEqual(code, 1)
        self.assertEqual(result['checks']['save']['status'], native_run_checks.FAIL)
        self.assertEqual(len(launcher.calls), 6)
        loads = result['save_roundtrip']['loads']
        # The fake writes save byte 0 into RAM and the top screen, so the
        # native-made save loads differently in reference mode.
        self.assertEqual(loads['reference_mode']['verdict'], 'DIFFERENT')
        self.assertEqual(result['save_roundtrip']['status'], native_run_checks.FAIL)
        self.assertIn('Save round trip', result['verdict_text'])

    def test_existing_label_is_refused(self):
        (self.package / 'cmp-1-ref').mkdir()
        with self.assertRaises(RuntimeError):
            self.invoke(FakeLauncher())

    def test_changed_route_input_is_refused(self):
        data = json.loads(self.routes.read_text())
        data['routes']['walk']['save_sha256'] = '0' * 64
        self.routes.write_text(json.dumps(data))
        with self.assertRaises(RuntimeError):
            self.invoke(FakeLauncher())


if __name__ == '__main__':
    unittest.main()
