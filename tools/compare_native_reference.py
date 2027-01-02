"""Check that a native-mode run still behaves like the exact reference run.

Native-mode replacements (card page copy, instant math results, MI copies, ...)
change *timing*, so a native run no longer has byte-identical screens and
instruction counts at every frame. This tool compares a reference run and a
native run of the same route at sync points where timing should not matter:

  ram         guest ARM9 main RAM snapshots at chosen frames, diffed byte by
              byte and summarised per address region. Known timing-only
              state can be listed in an ignore file; ignored bytes are still
              counted and reported, never hidden.
  screens     screen hashes per frame (BMP captures and/or the runtime's
              DEV_SCREEN_HASH lines). "Settled" frames (idle menus, after
              loads) must match; elsewhere the tool reports where the screens
              diverge, the first frame where they match again, and how many
              frames ahead/behind native looks.
  save        the save chip image at the end of the run (save-memory.bin).
  card_pages  the DEV_CARD_PAGE sequence (rom, dest, hash) when the runs were
              made with IVALICE_DEV_CARD_PAGES=1.
  stop        how the program ended (DEV_BOOT_STOP reason; instruction count
              is informational in native mode).
  process     both runs finished the same way (no timeout / different exit).

Subcommands
  compare REF_RUN NATIVE_RUN --out DIR [--settled 4284,...]
      Compare two finished run folders (made by tools/run_dev_boot.py). No
      game process is started.
  run --routes FILE --route NAME --package DIR --label NAME --ref-exe EXE ...
      Run the route twice (reference arm, then native arm) through
      tools/run_dev_boot.py with RAM dumps/screen captures switched on, then
      compare. Optional --save-roundtrip loads each arm's save in the other
      mode via the route's load_route.
  roundtrip --routes FILE --load-route NAME --ref-save S1 --native-save S2 ...
      Save round trip on its own: a save made in native mode must load and
      match in reference mode, and the reverse.

Verdicts: MATCH, MATCH_EXCEPT_IGNORED (only ignore-listed bytes differ),
DIFFERENT (something real differs), INCOMPLETE (requested evidence missing).
--expect-identical (for reference vs reference) applies no ignore list and
treats every screen, stop-line and instruction-count difference as a failure.

Outputs in --out: comparison.json (machine-readable), verdict.txt (plain
language) and regions.md (per-region RAM diff table).

The checks themselves are in tools/native_run_checks.py; this file starts the
runs and holds the command line.

Run records, dumps and saves are private game data: keep --package/--out
inside the private DevBoot folder, never in the repository.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

import ivalice_paths
from native_run_checks import (FAIL, INCOMPLETE, MARK, PASS, PASS_IGNORED, collect_run, compare_runs, frame_list,
                               load_config, number, sha256_file, verdict_text, worst, write_outputs)

RUNNER = Path(__file__).with_name('run_dev_boot.py')
PAUSE_FILE = ivalice_paths.PAUSE_FILE
DEFAULT_RTC_SEED = '20261123120000'  # fixed RTC start for comparable launches
# Short names for --ref-option and --native-option.
OPTION_ENV = {'blocks': ('IVALICE_DEV_BLOCKS', '1'), 'card': ('IVALICE_DEV_NATIVE_CARD', '1'),
              'shadow': ('IVALICE_DEV_NATIVE_CARD', 'shadow'), 'pages': ('IVALICE_DEV_CARD_PAGES', '1')}


# --------------------------------------------------------------- running arms
def maple_paused(path=None):
    return Path(path or PAUSE_FILE).exists()


def affinity_mask(available, exclude, allowed=None):
    """CPU mask without the excluded logical CPUs (benchmark CPUs), limited to `allowed`."""
    mask = available if allowed is None else available & allowed
    for cpu in exclude:
        mask &= ~(1 << cpu)
    if not mask:
        raise ValueError('that CPU selection leaves no CPU')
    return mask


def cpu_selection(args):
    """(--exclude-cpus list, --cpu-mask int or None) from parsed arguments."""
    mask = getattr(args, 'cpu_mask', None)
    return frame_list(getattr(args, 'exclude_cpus', '')), (number(mask) if mask else None)


def exclude_cpus(cpus, allowed=None):
    """Keep this process (and the game processes it starts) off the given CPUs and,
    with `allowed`, on that mask only (e.g. 0xF0000F = CPUs 0-3 and 20-23)."""
    if not cpus and allowed is None:
        return None
    if os.name == 'nt':
        import ctypes as ct
        kernel = ct.WinDLL('kernel32', use_last_error=True)
        kernel.GetCurrentProcess.restype = ct.c_void_p
        own = ct.c_void_p(kernel.GetCurrentProcess())
        proc, system = ct.c_size_t(), ct.c_size_t()
        if not kernel.GetProcessAffinityMask(own, ct.byref(proc), ct.byref(system)):
            raise ct.WinError(ct.get_last_error())
        mask = affinity_mask(proc.value, cpus, allowed)
        if not kernel.SetProcessAffinityMask(own, ct.c_size_t(mask)):
            raise ct.WinError(ct.get_last_error())
        return mask
    current = {cpu for cpu in os.sched_getaffinity(0) if allowed is None or allowed >> cpu & 1}
    os.sched_setaffinity(0, current - set(cpus))
    return sum(1 << cpu for cpu in os.sched_getaffinity(0))


def arm_env(base, extra):
    """Environment for one arm: drop every inherited IVALICE_DEV_* switch, then add ours."""
    env = {k: v for k, v in base.items() if not k.upper().startswith('IVALICE_DEV_')}
    env.update(extra)
    return env


def parse_env_options(pairs, options):
    env = {}
    for option in options:
        if option not in OPTION_ENV:
            raise ValueError('unknown option %s (known: %s)' % (option, ', '.join(OPTION_ENV)))
        env[OPTION_ENV[option][0]] = OPTION_ENV[option][1]
    for pair in pairs:
        key, sep, value = pair.partition('=')
        if not sep or not key.startswith('IVALICE_DEV_'):
            raise ValueError('environment switches look like IVALICE_DEV_NAME=value: ' + pair)
        env[key] = value
    return env


def load_routes(path):
    data = json.loads(Path(path).read_text(encoding='utf-8'))
    root = Path(data.get('private_root', '.'))
    routes = {}
    for name, route in data['routes'].items():
        route = dict(route, name=name)
        for key in ('save', 'replay'):
            if route.get(key):
                p = Path(route[key])
                route[key] = p if p.is_absolute() else root / p
        routes[name] = route
    return routes, data.get('private_root')


def verify_route_inputs(route):
    for key in ('save', 'replay'):
        expected = route.get(key + '_sha256')
        if route.get(key) and expected and sha256_file(route[key]) != expected:
            raise RuntimeError('%s for route %s does not match its recorded SHA-256' % (key, route['name']))


def run_arm(route, *, exe, out, env_extra, ram_dir, ram_frames, capture_frames, screen_hash, card_pages,
            private_root=None, save_source=None, runner=None, launch=subprocess.run, pause_file=None):
    """One headless run of the route through run_dev_boot.py. Returns the run folder."""
    if maple_paused(pause_file):
        raise SystemExit('Maple hold (PAUSED.txt) active; nothing started before ' + Path(out).name)
    extra = dict(env_extra)
    if ram_frames:
        Path(ram_dir).mkdir(parents=True, exist_ok=False)
        extra['IVALICE_DEV_RAM_DUMP_DIR'] = str(Path(ram_dir).resolve())
        extra['IVALICE_DEV_RAM_DUMP_AT'] = ','.join(map(str, ram_frames))
    if screen_hash:
        extra['IVALICE_DEV_SCREEN_HASH'] = screen_hash
    if card_pages:
        extra['IVALICE_DEV_CARD_PAGES'] = '1'
    argv = [sys.executable, '-B', str(runner or RUNNER), '--exe', str(exe), '--out', str(out),
            '--seconds', str(route.get('seconds', 900)), '--save-scratch',
            '--save-source', str(save_source or route['save']), '--native-index', route.get('native_index', 'direct'),
            '--no-retention']
    if route.get('replay'):
        argv += ['--input-replay', str(route['replay']),
                 '--replay-tail-frames', str(route.get('replay_tail_frames', 1))]
    if capture_frames:
        argv += ['--capture-frames', ','.join(map(str, capture_frames))]
    if private_root:
        argv += ['--private-root', str(private_root)]
    print('compare_native_reference: launching %s' % Path(out).name, flush=True)
    launch(argv, env=arm_env(os.environ, extra), check=False)
    return Path(out)


def route_frames(route, args):
    settled = frame_list(args.settled) if getattr(args, 'settled', None) else list(route.get('settled_frames', []))
    ram = frame_list(args.ram_frames) if getattr(args, 'ram_frames', None) else list(route.get('ram_frames', []))
    capture = frame_list(args.capture_frames) if getattr(args, 'capture_frames', None) else list(
        route.get('capture_frames', []))
    capture = sorted(set(capture) | set(settled))
    if len(capture) > 8:
        raise ValueError('run_dev_boot captures at most 8 frames; settled + capture frames = %d' % len(capture))
    if len(ram) > 32:
        raise ValueError('the runtime dumps RAM at most 32 frames per run')
    return settled, ram, capture


def arms_from_args(args):
    ref_env = parse_env_options(args.ref_env, args.ref_option)
    nat_env = parse_env_options(args.native_env, args.native_option)
    # Same fixed RTC start in both arms (builds without IVALICE_DEV_RTC_SEED ignore it).
    if args.rtc_seed != 'host':
        for env in (ref_env, nat_env):
            env.setdefault('IVALICE_DEV_RTC_SEED', args.rtc_seed)
    return (Path(args.ref_exe), ref_env), (Path(args.native_exe or args.ref_exe), nat_env)


def command_run(args, launch=subprocess.run):
    routes, private_root = load_routes(args.routes)
    route = routes[args.route]
    settled, ram, capture = route_frames(route, args)
    verify_route_inputs(route)
    package = Path(args.package)
    (ref_exe, ref_env), (nat_exe, nat_env) = arms_from_args(args)
    compare_dir = package / (args.label + '-compare')
    dirs = dict(ref=package / (args.label + '-ref'), nat=package / (args.label + '-nat'))
    for path in [compare_dir, *dirs.values()]:
        if path.exists():
            raise RuntimeError('%s already exists; pick a new --label' % path)
    exclude_cpus(*cpu_selection(args))
    compare_dir.mkdir(parents=True)
    manifest = dict(route=args.route, settled=settled, ram_frames=ram, capture_frames=capture,
                    screen_hash=args.screen_hash, card_pages=args.card_pages, exclude_cpus=args.exclude_cpus,
                    cpu_mask=args.cpu_mask,
                    reference=dict(exe=str(ref_exe), exe_sha256=sha256_file(ref_exe), env=ref_env,
                                   run=str(dirs['ref'])),
                    native=dict(exe=str(nat_exe), exe_sha256=sha256_file(nat_exe), env=nat_env,
                                run=str(dirs['nat'])))
    (compare_dir / 'manifest.json').write_text(json.dumps(manifest, indent=1))
    for key, exe, env in (('ref', ref_exe, ref_env), ('nat', nat_exe, nat_env)):
        run_arm(route, exe=exe, out=dirs[key], env_extra=env, ram_dir=compare_dir / ('ram-' + key), ram_frames=ram,
                capture_frames=capture, screen_hash=args.screen_hash, card_pages=args.card_pages,
                private_root=private_root, launch=launch)
    config = load_config(args.config, extra_ignore=args.ignore)
    result = compare_runs(dirs['ref'], dirs['nat'], config=config, settled=settled, ram_frames=ram,
                          identical=args.expect_identical, route=args.route, require_card_pages=args.card_pages,
                          ref_ram_dir=compare_dir / 'ram-ref', nat_ram_dir=compare_dir / 'ram-nat')
    result['known_reference'] = check_known(route, collect_run(dirs['ref']))
    if args.save_roundtrip:
        result['save_roundtrip'] = roundtrip(routes, route.get('load_route'), dirs['ref'] / 'save-memory.bin',
                                             dirs['nat'] / 'save-memory.bin', package, args.label,
                                             (ref_exe, ref_env), (nat_exe, nat_env), config, args.force_loads,
                                             private_root, launch)
        if result['save_roundtrip']['status'] == FAIL:
            result['verdict'] = 'DIFFERENT'
        elif result['save_roundtrip']['status'] == INCOMPLETE and result['verdict'] != 'DIFFERENT':
            result['verdict'] = 'INCOMPLETE'
        result['verdict_text'] = verdict_text(result) + '[%s] Save round trip: %s\n' % (
            MARK[result['save_roundtrip']['status']], result['save_roundtrip']['summary'])
    if result['known_reference']:
        result['verdict_text'] += ('Reference arm vs recorded reference values: %s\n'
                                   % result['known_reference']['summary'])
    write_outputs(compare_dir, result)
    print(result['verdict_text'])
    print('wrote', compare_dir)
    return result


def check_known(route, ref):
    """Compare the reference arm with values recorded for this route earlier, if any."""
    known = route.get('known') or {}
    if not known:
        return None
    checks = {}
    if 'stop_instructions' in known:
        checks['stop_instructions'] = bool(ref['stop']) and ref['stop']['instructions'] == known['stop_instructions']
    frame = known.get('frame')
    if frame and ('top' in known or 'bottom' in known):
        got = ref['screens']['bmp'].get(frame)
        checks['screens'] = bool(got) and got == (known.get('top'), known.get('bottom'))
    if 'save_sha256' in known:
        checks['save'] = bool(ref['save']) and sha256_file(ref['save']) == known['save_sha256']
    ok = all(checks.values())
    return dict(status=PASS if ok else FAIL, checks=checks,
                summary=('matches (%s)' % ', '.join(checks)) if ok else
                'DIFFERS in %s' % ', '.join(k for k, v in checks.items() if not v))


def roundtrip(routes, load_name, ref_save, nat_save, package, label, ref_arm, nat_arm, config, force_loads=False,
              private_root=None, launch=subprocess.run):
    """Load each arm's save in both modes. Made-in-native must load like made-in-reference
    when loaded in reference mode, and the reverse in native mode."""
    ref_save, nat_save = Path(ref_save), Path(nat_save)
    if not ref_save.is_file() or not nat_save.is_file():
        return dict(status=INCOMPLETE, summary='a save-memory.bin is missing')
    same = ref_save.read_bytes() == nat_save.read_bytes()
    out = dict(saves_identical=same, reference_save_sha256=sha256_file(ref_save),
               native_save_sha256=sha256_file(nat_save))
    if same and not force_loads:
        out.update(status=PASS, summary='both modes wrote byte-identical saves, so each loads the same in either mode '
                                        '(no load runs needed)')
        return out
    if not load_name or load_name not in routes:
        out.update(status=INCOMPLETE, summary='saves differ but no load_route is defined for this route')
        return out
    load = routes[load_name]
    settled, ram, capture = route_frames(load, argparse.Namespace())
    package = Path(package)
    runs = {}
    for made, save in (('r', ref_save), ('n', nat_save)):
        for mode, (exe, env) in (('r', ref_arm), ('n', nat_arm)):
            key = 'made-%s-loaded-%s' % ({'r': 'ref', 'n': 'nat'}[made], {'r': 'ref', 'n': 'nat'}[mode])
            run_dir = package / ('%s-load-%s%s' % (label, made, mode))
            ram_dir = package / ('%s-load-%s%s-ram' % (label, made, mode))
            run_arm(load, exe=exe, out=run_dir, env_extra=env, ram_dir=ram_dir, ram_frames=ram, capture_frames=capture,
                    screen_hash=None, card_pages=False, private_root=private_root, save_source=save, launch=launch)
            runs[key] = (run_dir, ram_dir)
    pairs = dict(reference_mode=('made-ref-loaded-ref', 'made-nat-loaded-ref'),
                 native_mode=('made-ref-loaded-nat', 'made-nat-loaded-nat'))
    out['loads'] = {}
    for name, (a, b) in pairs.items():
        result = compare_runs(runs[a][0], runs[b][0], config=config, settled=settled, ram_frames=ram,
                              route=load_name, ref_ram_dir=runs[a][1], nat_ram_dir=runs[b][1])
        out['loads'][name] = dict(verdict=result['verdict'], compared=[a, b],
                                  checks={k: dict(status=v['status'], summary=v['summary'])
                                          for k, v in result['checks'].items()})
    statuses = [{'MATCH': PASS, 'MATCH_EXCEPT_IGNORED': PASS_IGNORED, 'DIFFERENT': FAIL, 'INCOMPLETE': INCOMPLETE}[
        v['verdict']] for v in out['loads'].values()]
    out['status'] = worst(statuses)
    out['summary'] = 'saves %s; loaded in reference mode: %s; loaded in native mode: %s' % (
        'identical' if same else 'differ', out['loads']['reference_mode']['verdict'],
        out['loads']['native_mode']['verdict'])
    return out


def command_roundtrip(args, launch=subprocess.run):
    routes, private_root = load_routes(args.routes)
    exclude_cpus(*cpu_selection(args))
    config = load_config(args.config, extra_ignore=args.ignore)
    result = roundtrip(routes, args.load_route, args.ref_save, args.native_save, args.package, args.label,
                       *arms_from_args(args), config, args.force_loads, private_root, launch)
    out = Path(args.package) / (args.label + '-roundtrip.json')
    out.write_text(json.dumps(result, indent=1, default=str))
    print('[%s] Save round trip: %s' % (MARK[result['status']], result['summary']))
    print('wrote', out)
    return result


def command_compare(args):
    config = load_config(args.config, extra_ignore=args.ignore)
    result = compare_runs(args.reference, args.native, config=config, settled=frame_list(args.settled),
                          ram_frames=frame_list(args.ram_frames), identical=args.expect_identical,
                          route=args.route_name, require_card_pages=args.card_pages,
                          ref_ram_dir=args.ref_ram_dir, nat_ram_dir=args.native_ram_dir)
    write_outputs(args.out, result)
    print(result['verdict_text'])
    return result


def add_common(parser):
    parser.add_argument('--config', type=Path,
                        help='regions/ignore JSON (default: compare_native_reference_config.json)')
    parser.add_argument('--ignore', action='append', default=[], metavar='START-END:WHY',
                        help='extra RAM range to ignore, e.g. 0x0212B000-0x0212B010:thread stack')
    parser.add_argument('--expect-identical', action='store_true',
                        help='reference vs reference: no ignore list, every frame and the instruction count must match')


def add_arms(parser):
    parser.add_argument('--ref-exe', required=True, type=Path)
    parser.add_argument('--native-exe', type=Path, help='defaults to --ref-exe (same build, different switches)')
    parser.add_argument('--ref-env', action='append', default=[], metavar='IVALICE_DEV_X=V')
    parser.add_argument('--native-env', action='append', default=[], metavar='IVALICE_DEV_X=V')
    parser.add_argument('--ref-option', action='append', default=[], choices=sorted(OPTION_ENV))
    parser.add_argument('--native-option', action='append', default=[], choices=sorted(OPTION_ENV),
                        help='shorthand: card, shadow, blocks, pages')
    parser.add_argument('--package', required=True, type=Path, help='private package folder that receives the runs')
    parser.add_argument('--label', required=True, help='name prefix for the new run folders, e.g. cmp-901')
    parser.add_argument('--routes', required=True, type=Path, help='private routes JSON')
    parser.add_argument('--exclude-cpus', default='', help='logical CPUs to keep the game off, e.g. 12,14,16,18')
    parser.add_argument('--cpu-mask', help='only run on these logical CPUs, e.g. 0xF0000F = CPUs 0-3 and 20-23')
    parser.add_argument('--force-loads', action='store_true',
                        help='run the save load checks even if saves are identical')
    parser.add_argument('--rtc-seed', default=DEFAULT_RTC_SEED, metavar='YYYYMMDDhhmmss|host',
                        help='IVALICE_DEV_RTC_SEED for both arms (default %(default)s); host = use the host clock')


def parse_arguments(argv):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    compare = commands.add_parser('compare', help='compare two finished run folders')
    compare.add_argument('reference', type=Path)
    compare.add_argument('native', type=Path)
    compare.add_argument('--out', required=True, type=Path)
    compare.add_argument('--settled', default='', help='frames whose screens must match, e.g. 4284')
    compare.add_argument('--ram-frames', default='', help='snapshot frames that must exist in both runs')
    compare.add_argument('--ref-ram-dir', type=Path)
    compare.add_argument('--native-ram-dir', type=Path)
    compare.add_argument('--route-name')
    compare.add_argument('--card-pages', action='store_true', help='both runs must carry DEV_CARD_PAGE lines')
    add_common(compare)
    run = commands.add_parser('run', help='run reference and native arms of a route, then compare')
    run.add_argument('--route', required=True)
    run.add_argument('--settled', default='')
    run.add_argument('--ram-frames', default='')
    run.add_argument('--capture-frames', default='')
    run.add_argument('--screen-hash', help='first:last[:step] for IVALICE_DEV_SCREEN_HASH (builds that have it)')
    run.add_argument('--card-pages', action='store_true', help='set IVALICE_DEV_CARD_PAGES=1 in both arms')
    run.add_argument('--save-roundtrip', action='store_true',
                     help="also load each save in the other mode (route's load_route)")
    add_arms(run)
    add_common(run)
    roundtrip = commands.add_parser('roundtrip', help='save round trip only')
    roundtrip.add_argument('--load-route', required=True)
    roundtrip.add_argument('--ref-save', required=True, type=Path)
    roundtrip.add_argument('--native-save', required=True, type=Path)
    add_arms(roundtrip)
    add_common(roundtrip)
    return parser.parse_args(argv)


def main(argv=None):
    args = parse_arguments(argv)
    if args.command != 'compare' and maple_paused():
        raise SystemExit('Maple hold (PAUSED.txt) active; nothing started')
    result = {'compare': command_compare, 'run': command_run, 'roundtrip': command_roundtrip}[args.command](args)
    if 'verdict' in result:
        return 0 if result['verdict'] in ('MATCH', 'MATCH_EXCEPT_IGNORED') else 1
    return 0 if result['status'] in (PASS, PASS_IGNORED) else 1


if __name__ == '__main__':
    sys.exit(main())
