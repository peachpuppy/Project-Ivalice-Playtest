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

Run records, dumps and saves are private game data: keep --package/--out
inside the private DevBoot folder, never in the repository.
"""
import argparse
import functools
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import ivalice_paths

RAM_BASE = 0x02000000
RAM_SIZE = 0x400000
DEFAULT_CONFIG = Path(__file__).with_name('compare_native_reference_config.json')
RUNNER = Path(__file__).with_name('run_dev_boot.py')
PAUSE_FILE = ivalice_paths.PAUSE_FILE
DEFAULT_RTC_SEED = '20261123120000'  # fixed RTC start for comparable launches
MERGE_GAP = 8          # differing bytes closer than this are reported as one run
LAG_WINDOW = 8         # frames searched either side when estimating screen lag
MAX_LISTED_RUNS = 40   # per snapshot in the JSON
OPTION_ENV = {'blocks': ('IVALICE_DEV_BLOCKS', '1'), 'card': ('IVALICE_DEV_NATIVE_CARD', '1'),
              'shadow': ('IVALICE_DEV_NATIVE_CARD', 'shadow'), 'pages': ('IVALICE_DEV_CARD_PAGES', '1')}

PASS, PASS_IGNORED, FAIL, INCOMPLETE, NOT_RUN = 'pass', 'pass-ignored', 'fail', 'incomplete', 'not-run'

STOP_RE = re.compile(r'^DEV_BOOT_STOP reason=(.*) cpu=(\d+) pc=([0-9a-fA-F]+) mode=(\S+) instructions=(\d+)\s*$')
DUMP_RE = re.compile(r'^DEV_RAM_DUMP frame=(\d+) path=(.+?)\s*$')
HASH_RE = re.compile(r'^DEV_SCREEN_HASH frame=(\d+) top=([0-9a-fA-F]+) bottom=([0-9a-fA-F]+)\s*$')
PAGE_RE = re.compile(r'^DEV_CARD_PAGE n=(\d+) rom=([0-9a-fA-F]+) dest=([0-9a-fA-F]+) len=(\d+) fnv=([0-9a-fA-F]+)\s*$')
PAGES_RE = re.compile(r'^DEV_CARD_PAGES count=(\d+) digest=([0-9a-fA-F]+)\s*$')


# ---------------------------------------------------------------- small helpers
def number(value):
    """Accept 4284, "4284", "0x02000000"."""
    return value if isinstance(value, int) else int(str(value), 0)


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as stream:
        for block in iter(lambda: stream.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def frame_list(text):
    if not text:
        return []
    return sorted({int(part) for part in str(text).split(',') if part.strip()})


def load_config(path=None, *, extra_ignore=()):
    """Region names and ignore entries. Each ignore entry: name, applies_to (ram|save),
    start, end (exclusive), why. CLI extras look like 0x023FF000-0x023FF010:reason."""
    data = json.loads(Path(path or DEFAULT_CONFIG).read_text(encoding='utf-8'))
    regions = [dict(name=r['name'], start=number(r['start']), end=number(r['end']), about=r.get('about', ''))
               for r in data.get('regions', [])]
    ignore = []
    for entry in data.get('ignore', []):
        if entry.get('enabled', True) is False:
            continue
        # identical_too: host-clock state that differs between ANY two launches, so it is
        # skipped even under --expect-identical (still counted in the report).
        ignore.append(dict(name=entry['name'], applies_to=entry.get('applies_to', 'ram'), start=number(entry['start']),
                           end=number(entry['end']), why=entry.get('why', ''), status=entry.get('status', ''),
                           identical_too=bool(entry.get('identical_too', False))))
    for text in extra_ignore:
        span, _, why = text.partition(':')
        start, _, end = span.partition('-')
        ignore.append(dict(name='cli:' + span, applies_to='ram', start=number(start), end=number(end),
                           why=why or 'given on the command line', status='cli', identical_too=False))
    for entry in ignore:
        if entry['end'] <= entry['start'] or entry['applies_to'] not in ('ram', 'save'):
            raise ValueError('bad ignore entry ' + entry['name'])
    for region in regions:
        if region['end'] <= region['start']:
            raise ValueError('bad region ' + region['name'])
    rng = []
    for entry in data.get('rng', []):
        if entry.get('kind') not in ('lcg64', 'lcg32', 'scan-lcg32-context'):
            raise ValueError('bad rng entry ' + entry.get('name', '?'))
        rng.append(dict(name=entry['name'], kind=entry['kind'], address=number(entry.get('address', 0)),
                        mul=number(entry['mul']), add=number(entry['add']),
                        search_draws=int(entry.get('search_draws', 100000)),
                        exclude=[(number(a), number(b)) for a, b in entry.get('exclude', [])],
                        why=entry.get('why', '')))
    candidates = [dict(name=c['name'], start=number(c['start']), end=number(c['end']), status=c.get('status', ''),
                       why=c.get('why', '')) for c in data.get('candidates', [])]
    return dict(regions=regions, ignore=ignore, rng=rng, candidates=candidates)


# ------------------------------------------------------------------ byte diffs
def diff_addresses(a, b, base=0):
    """Addresses (base + offset) of every byte that differs. Equal 4 KiB pages and
    64-byte lines are skipped with fast slice compares. A length difference counts
    every byte past the shorter buffer as different."""
    out = []
    size = min(len(a), len(b))
    for page in range(0, size, 4096):
        end = min(page + 4096, size)
        if a[page:end] == b[page:end]:
            continue
        for line in range(page, end, 64):
            stop = min(line + 64, end)
            if a[line:stop] != b[line:stop]:
                out.extend(base + i for i in range(line, stop) if a[i] != b[i])
    out.extend(base + i for i in range(size, max(len(a), len(b))))
    return out


def to_runs(addresses, gap=MERGE_GAP):
    """Group sorted addresses into runs: [start, end_exclusive, differing_bytes]."""
    runs = []
    for address in addresses:
        if runs and address - runs[-1][1] < gap:
            runs[-1][1] = address + 1
            runs[-1][2] += 1
        else:
            runs.append([address, address + 1, 1])
    return runs


def split_ignored(addresses, ignore, applies_to):
    """Return (kept, {ignore name: count}) for the entries of one kind."""
    spans = sorted((e['start'], e['end'], e['name']) for e in ignore if e['applies_to'] == applies_to)
    kept, ignored = [], {}
    for address in addresses:
        for start, end, name in spans:
            if start <= address < end:
                ignored[name] = ignored.get(name, 0) + 1
                break
        else:
            kept.append(address)
    return kept, ignored


def region_of(address, regions):
    for region in regions:
        if region['start'] <= address < region['end']:
            return region['name']
    return 'other'


def region_rows(kept, ignored_addresses, regions):
    """Per-region table rows: changed (not ignored) bytes, runs, ignored bytes, first runs."""
    names = [r['name'] for r in regions] + ['other']
    rows = {name: dict(region=name, changed_bytes=0, ignored_bytes=0, runs=[]) for name in names}
    for run in to_runs(kept):
        row = rows[region_of(run[0], regions)]
        row['changed_bytes'] += run[2]
        row['runs'].append(run)
    for address in ignored_addresses:
        rows[region_of(address, regions)]['ignored_bytes'] += 1
    table = []
    for region in regions + [dict(name='other', start=None, end=None)]:
        row = rows[region['name']]
        if region['name'] == 'other' and not row['changed_bytes'] and not row['ignored_bytes']:
            continue
        table.append(dict(region=row['region'], start=region['start'], end=region['end'],
                          changed_bytes=row['changed_bytes'], changed_runs=len(row['runs']),
                          ignored_bytes=row['ignored_bytes'], first_runs=[fmt_run(r) for r in row['runs'][:3]]))
    return table


def block_rows(kept, size=0x10000, limit=20):
    """The 64 KiB blocks with the most changed (not ignored) bytes."""
    counts = {}
    for address in kept:
        counts[address - address % size] = counts.get(address - address % size, 0) + 1
    top = sorted(counts.items(), key=lambda item: (-item[1], item[0]))[:limit]
    return [dict(block='0x%08X-0x%08X' % (start, start + size - 1), changed_bytes=count) for start, count in top]


def fmt_run(run):
    return '0x%08X-0x%08X (%d bytes differ)' % (run[0], run[1] - 1, run[2])


def active_ignore(config, identical):
    """Identical mode keeps only host-clock entries (identical_too)."""
    return [e for e in config['ignore'] if not identical or e.get('identical_too')]


def compare_memory(ref, nat, config, *, base=RAM_BASE, applies_to='ram', identical=False):
    """Diff two memory images. Returns a summary with status pass/pass-ignored/fail."""
    addresses = diff_addresses(ref, nat, base)
    kept, ignored = split_ignored(addresses, active_ignore(config, identical), applies_to)
    kept_set = set(kept)
    ignored_addresses = [a for a in addresses if a not in kept_set]
    runs = to_runs(kept)
    status = FAIL if kept else PASS_IGNORED if ignored else PASS
    if len(ref) != len(nat):
        status = FAIL
    # Known timing-only candidates are NOT ignored; they are only named in the report.
    candidates = {}
    if applies_to == 'ram':
        for entry in config.get('candidates', []):
            hits = sum(1 for a in kept if entry['start'] <= a < entry['end'])
            if hits:
                candidates[entry['name']] = hits
    return dict(status=status, sizes=[len(ref), len(nat)], changed_bytes=len(kept), changed_runs=len(runs),
                ignored_bytes=len(ignored_addresses), ignored_by_entry=ignored, candidate_bytes=candidates,
                runs=[fmt_run(r) for r in runs[:MAX_LISTED_RUNS]], runs_truncated=len(runs) > MAX_LISTED_RUNS,
                regions=region_rows(kept, ignored_addresses, config['regions']) if applies_to == 'ram' else [],
                blocks=block_rows(kept) if applies_to == 'ram' else [])


# ---------------------------------------------------------------- run records
def parse_log(text):
    """Pull the comparison-relevant lines out of a run's stderr.log."""
    info = dict(stop=None, dumps={}, screen_hashes={}, card_pages=[], card_pages_total=None,
                native_card=[], native_card_mismatch=[], screen_hash_range=None, rtc_seed=None)
    for line in text.splitlines():
        if line.startswith('DEV_BOOT_STOP'):
            m = STOP_RE.match(line)
            info['stop'] = (dict(line=line.strip(), reason=m.group(1), cpu=int(m.group(2)), pc=m.group(3).lower(),
                                 mode=m.group(4), instructions=int(m.group(5)))
                            if m else dict(line=line.strip(), reason=line.strip(), cpu=None, pc=None, mode=None,
                                           instructions=None))
        elif line.startswith('DEV_RAM_DUMP '):
            m = DUMP_RE.match(line)
            if m:
                info['dumps'][int(m.group(1))] = m.group(2)
        elif line.startswith('DEV_SCREEN_HASH '):
            m = HASH_RE.match(line)
            if m:
                info['screen_hashes'][int(m.group(1))] = (m.group(2).lower(), m.group(3).lower())
        elif line.startswith('DEV_SCREEN_HASH_RANGE'):
            info['screen_hash_range'] = line.strip()
        elif line.startswith('DEV_CARD_PAGE '):
            m = PAGE_RE.match(line)
            if m:
                info['card_pages'].append((m.group(2).lower(), m.group(3).lower(), int(m.group(4)), m.group(5).lower()))
        elif line.startswith('DEV_CARD_PAGES '):
            m = PAGES_RE.match(line)
            if m:
                info['card_pages_total'] = dict(count=int(m.group(1)), digest=m.group(2).lower())
        elif line.startswith('DEV_RTC_SEED'):
            info['rtc_seed'] = line.strip()
        elif line.startswith('DEV_NATIVE_CARD_MISMATCH'):
            info['native_card_mismatch'].append(line.strip())
        elif line.startswith('DEV_NATIVE_CARD '):
            info['native_card'].append(line.strip())
    return info


def collect_run(run_dir, ram_dir=None):
    """Everything the comparison needs from one finished run folder."""
    run_dir = Path(run_dir)
    log_path = run_dir / 'stderr.log'
    log = parse_log(log_path.read_text(errors='replace')) if log_path.is_file() else parse_log('')
    process = None
    if (run_dir / 'process.json').is_file():
        process = json.loads((run_dir / 'process.json').read_text())
    dumps = {}
    for frame, path in log['dumps'].items():
        candidate = Path(path)
        if not candidate.is_file() and ram_dir:
            candidate = Path(ram_dir) / ('ram-%d.bin' % frame)
        if candidate.is_file():
            dumps[frame] = candidate
    if ram_dir and Path(ram_dir).is_dir():
        for path in Path(ram_dir).glob('ram-*.bin'):
            m = re.fullmatch(r'ram-(\d+)\.bin', path.name)
            if m:
                dumps.setdefault(int(m.group(1)), path)
    bmp = {}
    samples = run_dir / 'sampled-frames'
    if samples.is_dir():
        for folder in samples.iterdir():
            m = re.fullmatch(r'frame-(\d+)', folder.name)
            if m and (folder / 'top.bmp').is_file() and (folder / 'bottom.bmp').is_file():
                bmp[int(m.group(1))] = (sha256_file(folder / 'top.bmp'), sha256_file(folder / 'bottom.bmp'))
    save = run_dir / 'save-memory.bin'
    return dict(run=str(run_dir), process=process, stop=log['stop'], dumps=dumps,
                screens={'bmp': bmp, 'log': log['screen_hashes']}, screen_hash_range=log['screen_hash_range'],
                card_pages=log['card_pages'], card_pages_total=log['card_pages_total'],
                native_card=log['native_card'], native_card_mismatch=log['native_card_mismatch'],
                rtc_seed=log['rtc_seed'], save=save if save.is_file() else None)


# --------------------------------------------------------------------- checks
def check_process(ref, nat):
    if ref['process'] is None or nat['process'] is None:
        return dict(status=INCOMPLETE, summary='process.json missing from a run folder')
    a, b = ref['process'], nat['process']
    same = (a.get('status'), a.get('exit')) == (b.get('status'), b.get('exit'))
    timed_out = 'TIMEOUT_KILLED' in (a.get('status'), b.get('status'))
    status = PASS if same and not timed_out else FAIL
    summary = ('both runs ended the same way (status %s, exit %s)' % (a.get('status'), a.get('exit')) if same else
               'runs ended differently: reference %s/%s, native %s/%s' % (a.get('status'), a.get('exit'),
                                                                         b.get('status'), b.get('exit')))
    if timed_out:
        summary += '; a run hit its time limit'
    seeds = (ref.get('rtc_seed'), nat.get('rtc_seed'))
    if seeds[0] and seeds[0] == seeds[1] and 'invalid' not in seeds[0]:
        summary += '; RTC fixed in both (%s)' % seeds[0].split(' ', 1)[1]
    elif any(seeds):
        summary += '; RTC seeds differ or invalid: %s / %s' % seeds
    else:
        summary += '; RTC from the host clock'
    return dict(status=status, summary=summary, reference=dict(status=a.get('status'), exit=a.get('exit'),
                elapsed_seconds=a.get('elapsed_seconds')), native=dict(status=b.get('status'), exit=b.get('exit'),
                elapsed_seconds=b.get('elapsed_seconds')))


def check_stop(ref, nat, identical):
    a, b = ref['stop'], nat['stop']
    if a is None or b is None:
        return dict(status=INCOMPLETE, summary='DEV_BOOT_STOP line missing from a run')
    out = dict(reference=a['line'], native=b['line'])
    if a['instructions'] and b['instructions'] is not None:
        out['instruction_change_pct'] = round(100.0 * (b['instructions'] - a['instructions']) / a['instructions'], 3)
    if identical:
        ok = a['line'] == b['line']
        out.update(status=PASS if ok else FAIL,
                   summary='identical stop line' if ok else 'stop lines differ (identical runs expected)')
    else:
        ok = a['reason'] == b['reason']
        note = ''
        if 'instruction_change_pct' in out:
            note = '; native ran %+.2f%% guest instructions (informational)' % out['instruction_change_pct']
        out.update(status=PASS if ok else FAIL,
                   summary=('same stop reason "%s"%s' % (a['reason'], note)) if ok else
                   'stop reasons differ: reference "%s", native "%s"' % (a['reason'], b['reason']))
    return out


def check_ram(ref, nat, config, frames, identical):
    """Requested frames (--ram-frames / route ram_frames) must exist in both runs.
    Without a request, only frames both runs happen to have are compared."""
    if frames:
        wanted = sorted(set(frames) | (set(ref['dumps']) & set(nat['dumps'])))
    else:
        wanted = sorted(set(ref['dumps']) & set(nat['dumps']))
    if not wanted:
        missing = [side for side, run in (('reference', ref), ('native', nat)) if not run['dumps']]
        return dict(status=NOT_RUN, frames=[], summary='RAM not checked: no snapshots in the %s run%s' % (
            ' or '.join(missing) or 'same-frame', 's' if len(missing) > 1 else ''))
    rows = []
    for frame in wanted:
        if frame not in ref['dumps'] or frame not in nat['dumps']:
            rows.append(dict(frame=frame, status=INCOMPLETE,
                             summary='snapshot missing in %s' % ('reference' if frame not in ref['dumps'] else 'native')))
            continue
        result = compare_memory(ref['dumps'][frame].read_bytes(), nat['dumps'][frame].read_bytes(), config,
                                identical=identical)
        result['frame'] = frame
        rows.append(result)
    status = worst(row['status'] for row in rows)
    differing = [r for r in rows if r['status'] == FAIL]
    ignored_only = [r for r in rows if r['status'] == PASS_IGNORED]
    parts = ['%d snapshot(s) at frame(s) %s' % (len(rows), ', '.join(str(r['frame']) for r in rows))]
    if differing:
        parts.append('%d differ: %s' % (len(differing), '; '.join(
            'frame %d: %d bytes in %d runs' % (r['frame'], r['changed_bytes'], r['changed_runs']) for r in differing)))
    if ignored_only:
        parts.append('%d differ only in ignore-listed bytes' % len(ignored_only))
    only_candidates = [r for r in differing if sum(r['candidate_bytes'].values()) == r['changed_bytes']]
    named = sorted({name for r in differing for name in r['candidate_bytes']})
    if named:
        parts.append('%s known timing-only candidate(s) %s (unconfirmed, still counted)' % (
            'every difference is in' if len(only_candidates) == len(differing) else
            '%d of %d differing snapshot(s) are only in' % (len(only_candidates), len(differing)), ', '.join(named)))
    if status == PASS:
        parts.append('all identical')
    return dict(status=status, summary='; '.join(parts), frames=rows)


def screen_stretches(ref, nat):
    """Walk the frames both runs hashed; return compared frames, mismatches and
    divergence stretches with the frame where screens matched again."""
    frames = sorted(set(ref) & set(nat))
    stretches, current = [], None
    mismatched = []
    for frame in frames:
        same = ref[frame] == nat[frame]
        if not same:
            mismatched.append(frame)
            if current is None:
                current = dict(first_diverged=frame, last_diverged=frame, matched_again_at=None)
                stretches.append(current)
            else:
                current['last_diverged'] = frame
        elif current is not None:
            current['matched_again_at'] = frame
            current = None
    return frames, mismatched, stretches


def estimate_lag(ref, nat, mismatched, window=LAG_WINDOW):
    """For each mismatched frame f, find the nearest d with nat[f] == ref[f+d].
    d > 0 means native shows a picture the reference reaches d frames later."""
    histogram = {}
    for frame in mismatched:
        for distance in range(1, window + 1):
            hit = None
            for d in (distance, -distance):
                if ref.get(frame + d) == nat[frame]:
                    hit = d
                    break
            if hit is not None:
                histogram[hit] = histogram.get(hit, 0) + 1
                break
    return dict(sorted(histogram.items()))


def check_screens(ref, nat, settled, identical):
    sources = {}
    for source in ('log', 'bmp'):
        a, b = ref['screens'][source], nat['screens'][source]
        if not a and not b:
            continue
        frames, mismatched, stretches = screen_stretches(a, b)
        sources[source] = dict(frames_compared=len(frames), mismatched=len(mismatched),
                               first_mismatch=mismatched[0] if mismatched else None, stretches=stretches[:50],
                               lag_histogram=estimate_lag(a, b, mismatched),
                               only_reference=len(set(a) - set(b)), only_native=len(set(b) - set(a)))
    if not sources:
        return dict(status=NOT_RUN if not settled else INCOMPLETE,
                    summary='no screen hashes or captures in either run', sources={}, settled=[])
    settled_rows = []
    for frame in settled:
        seen = [(s, ref['screens'][s][frame] == nat['screens'][s][frame]) for s in ('log', 'bmp')
                if frame in ref['screens'][s] and frame in nat['screens'][s]]
        settled_rows.append(dict(frame=frame, status=INCOMPLETE if not seen else
                                 PASS if all(ok for _, ok in seen) else FAIL, sources=[s for s, _ in seen]))
    statuses = [row['status'] for row in settled_rows]
    if identical:
        statuses += [FAIL if info['mismatched'] else PASS for info in sources.values()]
    status = worst(statuses) if statuses else PASS
    parts = []
    for source, info in sources.items():
        label = 'runtime hashes' if source == 'log' else 'BMP captures'
        text = '%s: %d frame(s) compared, %d differ' % (label, info['frames_compared'], info['mismatched'])
        if info['stretches']:
            again = [s['matched_again_at'] for s in info['stretches'] if s['matched_again_at'] is not None]
            text += ', first at frame %d' % info['first_mismatch']
            if again:
                text += ', matched again at frame %d' % again[0]
            elif info['stretches'][-1]['matched_again_at'] is None:
                text += ', still different at the last compared frame'
            if info['lag_histogram']:
                lag, count = max(info['lag_histogram'].items(), key=lambda item: item[1])
                text += ' (native looks %d frame(s) %s on %d of them)' % (abs(lag), 'ahead' if lag > 0 else 'behind',
                                                                         count)
        parts.append(text)
    if settled_rows:
        bad = [r['frame'] for r in settled_rows if r['status'] != PASS]
        parts.append('settled frame(s) %s %s' % (', '.join(str(r['frame']) for r in settled_rows),
                                                  'all match' if not bad else 'NOT matching/missing: %s' %
                                                  ', '.join(map(str, bad))))
    return dict(status=status, summary='; '.join(parts), sources=sources, settled=settled_rows)


def check_save(ref, nat, config, identical):
    if ref['save'] is None and nat['save'] is None:
        return dict(status=NOT_RUN, summary='no save-memory.bin in either run')
    if ref['save'] is None or nat['save'] is None:
        return dict(status=INCOMPLETE, summary='save-memory.bin missing from one run')
    a, b = ref['save'].read_bytes(), nat['save'].read_bytes()
    result = compare_memory(a, b, config, base=0, applies_to='save', identical=identical)
    result.update(reference_sha256=hashlib.sha256(a).hexdigest(), native_sha256=hashlib.sha256(b).hexdigest())
    result['summary'] = ('identical (%d bytes)' % len(a) if result['status'] == PASS else
                         'only ignore-listed bytes differ' if result['status'] == PASS_IGNORED else
                         '%d bytes differ in %d runs, first %s' % (result['changed_bytes'], result['changed_runs'],
                                                                   result['runs'][0] if result['runs'] else 'size'))
    return result


@functools.lru_cache(maxsize=4096)  # states often repeat across snapshots
def lcg_distance(a, b, mul, add, mask, limit):
    """Draws from state a to state b (positive: b is later) or b to a (negative).
    None when the two states are more than `limit` draws apart (or on different seeds)."""
    if a == b:
        return 0
    x, y = a, b
    for n in range(1, limit + 1):
        x = (x * mul + add) & mask
        y = (y * mul + add) & mask
        if x == b:
            return n
        if y == a:
            return -n
    return None


def rng_states(data, gen, base=RAM_BASE):
    """{address: x} for one generator in one RAM image; only live (signature intact) states."""
    if gen['kind'] == 'lcg32':
        o = gen['address'] - base
        return {gen['address']: int.from_bytes(data[o:o + 4], 'little')} if 0 <= o <= len(data) - 4 else {}
    if gen['kind'] == 'lcg64':
        o = gen['address'] - base
        tail = gen['mul'].to_bytes(8, 'little') + gen['add'].to_bytes(8, 'little')
        if 0 <= o <= len(data) - 24 and data[o + 8:o + 24] == tail:
            return {gen['address']: int.from_bytes(data[o:o + 8], 'little')}
        return {}
    signature = gen['mul'].to_bytes(4, 'little') + gen['add'].to_bytes(4, 'little')
    states, at = {}, data.find(signature)
    while at >= 0:
        address = at - 4 + base
        if at % 4 == 0 and at >= 4 and not any(lo <= address < hi for lo, hi in gen['exclude']):
            states[address] = int.from_bytes(data[at - 4:at], 'little')
        at = data.find(signature, at + 1)
    return states


def describe_rng(gen, address, xr, xn):
    """One generator's state in both runs, with the draw distance when they differ."""
    bits = 64 if gen['kind'] == 'lcg64' else 32
    row = dict(generator=gen['name'], address='0x%08X' % address, reference='%0*x' % (bits // 4, xr),
               native='%0*x' % (bits // 4, xn))
    d = lcg_distance(xr, xn, gen['mul'], gen['add'], (1 << bits) - 1, gen['search_draws'])
    row['draws_apart'] = d
    if d == 0:
        row['note'] = 'same state'
    elif d is not None:
        row['note'] = 'native is %d draw(s) %s' % (abs(d), 'ahead' if d > 0 else 'behind')
    elif abs(xr - xn) < 1 << 20:
        row['note'] = 'different seed (states differ by %+d; e.g. seeded on another VBlank count), or more than %d draws apart' % (
            xn - xr, gen['search_draws'])
    else:
        row['note'] = 'different sequence or more than %d draws apart' % gen['search_draws']
    return row


def check_rng(ref, nat, config):
    """RNG state at each RAM snapshot both runs have. Equal state = same number of draws
    since the same seed. A difference fails, because later random choices would differ."""
    gens = config.get('rng', [])
    frames = sorted(set(ref['dumps']) & set(nat['dumps']))
    if not gens or not frames:
        return dict(status=NOT_RUN, frames=[],
                    summary='RNG not checked: %s' % ('no RNG entries in the config' if not gens else 'no RAM snapshots'))
    rows, differing = [], []
    for frame in frames:
        a, b = ref['dumps'][frame].read_bytes(), nat['dumps'][frame].read_bytes()
        found = []
        # The mul/add tail of a live 64-bit context looks like a 32-bit context: skip it.
        inside64 = [(s, s + 24) for g in gens if g['kind'] == 'lcg64' for s in set(rng_states(a, g)) | set(rng_states(b, g))]
        for gen in gens:
            sa, sb = rng_states(a, gen), rng_states(b, gen)
            if gen['kind'] == 'scan-lcg32-context':
                sa, sb = ({k: v for k, v in s.items() if not any(lo <= k < hi for lo, hi in inside64)} for s in (sa, sb))
            for address in sorted(set(sa) | set(sb)):
                if address in sa and address in sb:
                    row = describe_rng(gen, address, sa[address], sb[address])
                else:
                    row = dict(generator=gen['name'], address='0x%08X' % address, draws_apart=None,
                               note='live only in the %s run' % ('reference' if address in sa else 'native'))
                found.append(row)
                if row['draws_apart'] != 0:
                    differing.append((frame, row))
        rows.append(dict(frame=frame, states=found))
    live = sorted({(r['generator'], r['address']) for f in rows for r in f['states']})
    if not differing:
        summary = '%d RNG state(s) identical at all %d snapshot(s): same number of draws in both runs' % (
            len(live), len(frames))
        return dict(status=PASS, summary=summary, frames=rows)
    first_frame = differing[0][0]
    names = sorted({'%s@%s' % (r['generator'], r['address']) for _, r in differing})
    summary = '%d of %d RNG state(s) differ from frame %d (%s); first: %s' % (
        len(names), len(live), first_frame, ', '.join(names[:4]) + (' ...' if len(names) > 4 else ''),
        differing[0][1]['note'])
    return dict(status=FAIL, summary=summary, frames=rows)


def check_card_pages(ref, nat, required=False):
    """required (--card-pages): both runs must carry the page log."""
    a, b = ref['card_pages'], nat['card_pages']
    if not a and not b and not ref['card_pages_total'] and not nat['card_pages_total']:
        return dict(status=INCOMPLETE if required else NOT_RUN,
                    summary='no DEV_CARD_PAGE lines (run with IVALICE_DEV_CARD_PAGES=1 / --card-pages)')
    if bool(a) != bool(b):
        return dict(status=INCOMPLETE if required else NOT_RUN,
                    summary='card pages not compared: DEV_CARD_PAGE lines only in the %s run' %
                    ('reference' if a else 'native'), reference_pages=len(a), native_pages=len(b))
    first = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), None)
    if first is None and len(a) != len(b):
        first = min(len(a), len(b))
    totals_same = ref['card_pages_total'] == nat['card_pages_total']
    out = dict(reference_pages=len(a), native_pages=len(b), reference_total=ref['card_pages_total'],
               native_total=nat['card_pages_total'])
    if first is None and totals_same:
        out.update(status=PASS, summary='%d pages, same (rom, dest, hash) sequence' % len(a))
    else:
        def show(seq, i):
            return None if i is None or i >= len(seq) else dict(n=i + 1, rom=seq[i][0], dest=seq[i][1], hash=seq[i][3])
        out.update(status=FAIL, first_difference=dict(reference=show(a, first), native=show(b, first)),
                   summary=('page sequences differ first at page %d of %d/%d' % (first + 1, len(a), len(b))
                            if first is not None else 'page totals differ'))
    return out


def check_native_card(ref, nat):
    mismatches = ref['native_card_mismatch'] + nat['native_card_mismatch']
    if not (ref['native_card'] or nat['native_card'] or mismatches):
        return dict(status=NOT_RUN, summary='no native card lines')
    # The end-of-run summary counts shadow mismatches beyond the 8 printed lines.
    counted = sum(int(m.group(1)) for line in ref['native_card'] + nat['native_card']
                  for m in [re.search(r'\bshadow_mismatch=(\d+)', line)] if m)
    bad = bool(mismatches) or counted > 0
    return dict(status=FAIL if bad else PASS, mismatch_lines=mismatches[:16], shadow_mismatch_total=counted,
                reference=ref['native_card'], native=nat['native_card'],
                summary=('%d shadow/native mismatch line(s), shadow_mismatch total %d' % (len(mismatches), counted))
                if bad else 'no shadow/native mismatches reported')


ORDER = {PASS: 0, NOT_RUN: 0, PASS_IGNORED: 1, INCOMPLETE: 2, FAIL: 3}


def worst(statuses):
    statuses = list(statuses)
    return max(statuses, key=lambda s: ORDER[s]) if statuses else PASS


def compare_runs(ref_dir, nat_dir, *, config=None, settled=(), ram_frames=(), identical=False, route=None,
                 ref_ram_dir=None, nat_ram_dir=None, require_card_pages=False):
    config = config or load_config()
    ref, nat = collect_run(ref_dir, ref_ram_dir), collect_run(nat_dir, nat_ram_dir)
    checks = dict(process=check_process(ref, nat), stop=check_stop(ref, nat, identical),
                  ram=check_ram(ref, nat, config, ram_frames, identical),
                  rng=check_rng(ref, nat, config),
                  screens=check_screens(ref, nat, list(settled), identical),
                  save=check_save(ref, nat, config, identical), card_pages=check_card_pages(ref, nat, require_card_pages),
                  native_card=check_native_card(ref, nat))
    overall = worst(check['status'] for check in checks.values())
    verdict = {PASS: 'MATCH', PASS_IGNORED: 'MATCH_EXCEPT_IGNORED', FAIL: 'DIFFERENT', INCOMPLETE: 'INCOMPLETE'}[overall]
    result = dict(tool='compare_native_reference', version=1, route=route, reference=str(ref_dir), native=str(nat_dir),
                  mode='identical-expected' if identical else 'native-vs-reference', verdict=verdict,
                  settled_frames=list(settled), ignore=active_ignore(config, identical), checks=checks)
    result['verdict_text'] = verdict_text(result)
    return result


EXPLAIN = {
    'MATCH': 'the native run behaved like the reference at every sync point checked.',
    'MATCH_EXCEPT_IGNORED': 'the runs agree except in ignore-listed bytes (timing-only or host-clock state; counted below).',
    'DIFFERENT': 'something the game relies on differs; look at the failing checks below.',
    'INCOMPLETE': 'some requested evidence is missing, so no full verdict is possible.',
}
TITLES = dict(process='Program finished', stop='How it stopped', ram='Guest RAM', rng='RNG state', screens='Screens',
              save='Save file', card_pages='Card page log', native_card='Native card checks')
MARK = {PASS: 'ok', PASS_IGNORED: 'ok*', FAIL: 'DIFFERENT', INCOMPLETE: 'missing', NOT_RUN: 'not checked'}


def verdict_text(result):
    lines = ['VERDICT: %s - %s' % (result['verdict'], EXPLAIN[result['verdict']]),
             'Route: %s   Mode: %s' % (result.get('route') or '(none)', result['mode']),
             'Reference: %s' % result['reference'], 'Native:    %s' % result['native'], '']
    for key, title in TITLES.items():
        check = result['checks'][key]
        lines.append('[%s] %s: %s' % (MARK[check['status']], title, check['summary']))
    if result['mode'] == 'identical-expected':
        lines.append('')
        lines.append('Identical mode: only host-clock ignore entries applied (RTC seeded from the launch time); every other byte, every frame and the instruction count had to match.')
    elif any(c['status'] == PASS_IGNORED for c in result['checks'].values()):
        lines.append('')
        lines.append('ok* = only ignore-listed bytes differed (see regions.md and the ignore list in comparison.json).')
    return '\n'.join(lines) + '\n'


def regions_markdown(result):
    lines = ['# RAM differences by region', '', 'Verdict: **%s** (%s)' % (result['verdict'], result['mode']), '']
    frames = result['checks']['ram'].get('frames', [])
    if not frames:
        lines.append('No RAM snapshots were compared.')
    for row in frames:
        lines.append('## Frame %d: %s' % (row['frame'], row['status']))
        lines.append('')
        if 'regions' not in row:
            lines.append(row.get('summary', ''))
            lines.append('')
            continue
        lines.append('| Region | Range | Changed bytes | Runs | Ignored bytes | First changed runs |')
        lines.append('|---|---|---:|---:|---:|---|')
        for region in row['regions']:
            span = ('0x%08X-0x%08X' % (region['start'], region['end'] - 1)) if region['start'] is not None else '-'
            lines.append('| %s | %s | %d | %d | %d | %s |' % (region['region'], span, region['changed_bytes'],
                                                         region['changed_runs'], region['ignored_bytes'],
                                                         '<br>'.join(region['first_runs']) or '-'))
        if row['blocks']:
            lines.append('')
            lines.append('Busiest 64 KiB blocks: ' + ', '.join('%s (%d)' % (b['block'], b['changed_bytes'])
                                                             for b in row['blocks'][:8]))
        if row['ignored_by_entry']:
            lines.append('')
            lines.append('Ignore-list hits: ' + ', '.join('%s=%d' % item for item in sorted(row['ignored_by_entry'].items())))
        lines.append('')
    return '\n'.join(lines) + '\n'


def write_outputs(out, result):
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    (out / 'comparison.json').write_text(json.dumps(result, indent=1, default=str))
    (out / 'verdict.txt').write_text(result['verdict_text'])
    (out / 'regions.md').write_text(regions_markdown(result))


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
        argv += ['--input-replay', str(route['replay']), '--replay-tail-frames', str(route.get('replay_tail_frames', 1))]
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
                    screen_hash=args.screen_hash, card_pages=args.card_pages, exclude_cpus=args.exclude_cpus, cpu_mask=args.cpu_mask,
                    reference=dict(exe=str(ref_exe), exe_sha256=sha256_file(ref_exe), env=ref_env, run=str(dirs['ref'])),
                    native=dict(exe=str(nat_exe), exe_sha256=sha256_file(nat_exe), env=nat_env, run=str(dirs['nat'])))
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
        result['verdict_text'] += 'Reference arm vs recorded reference values: %s\n' % result['known_reference']['summary']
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
                          ram_frames=frame_list(args.ram_frames), identical=args.expect_identical, route=args.route_name,
                          require_card_pages=args.card_pages,
                          ref_ram_dir=args.ref_ram_dir, nat_ram_dir=args.native_ram_dir)
    write_outputs(args.out, result)
    print(result['verdict_text'])
    return result


def add_common(p):
    p.add_argument('--config', type=Path, help='regions/ignore JSON (default: compare_native_reference_config.json)')
    p.add_argument('--ignore', action='append', default=[], metavar='START-END:WHY',
                   help='extra RAM range to ignore, e.g. 0x0212B000-0x0212B010:thread stack')
    p.add_argument('--expect-identical', action='store_true',
                   help='reference vs reference: no ignore list, every frame and the instruction count must match')


def add_arms(p):
    p.add_argument('--ref-exe', required=True, type=Path)
    p.add_argument('--native-exe', type=Path, help='defaults to --ref-exe (same build, different switches)')
    p.add_argument('--ref-env', action='append', default=[], metavar='IVALICE_DEV_X=V')
    p.add_argument('--native-env', action='append', default=[], metavar='IVALICE_DEV_X=V')
    p.add_argument('--ref-option', action='append', default=[], choices=sorted(OPTION_ENV))
    p.add_argument('--native-option', action='append', default=[], choices=sorted(OPTION_ENV),
                   help='shorthand: card, shadow, blocks, pages')
    p.add_argument('--package', required=True, type=Path, help='private package folder that receives the runs')
    p.add_argument('--label', required=True, help='name prefix for the new run folders, e.g. cmp-901')
    p.add_argument('--routes', required=True, type=Path, help='private routes JSON')
    p.add_argument('--exclude-cpus', default='', help='logical CPUs to keep the game off, e.g. 12,14,16,18')
    p.add_argument('--cpu-mask', help='only run on these logical CPUs, e.g. 0xF0000F = CPUs 0-3 and 20-23')
    p.add_argument('--force-loads', action='store_true', help='run the save load checks even if saves are identical')
    p.add_argument('--rtc-seed', default=DEFAULT_RTC_SEED, metavar='YYYYMMDDhhmmss|host',
                   help='IVALICE_DEV_RTC_SEED for both arms (default %(default)s); host = use the host clock')


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest='command', required=True)
    c = sub.add_parser('compare', help='compare two finished run folders')
    c.add_argument('reference', type=Path)
    c.add_argument('native', type=Path)
    c.add_argument('--out', required=True, type=Path)
    c.add_argument('--settled', default='', help='frames whose screens must match, e.g. 4284')
    c.add_argument('--ram-frames', default='', help='snapshot frames that must exist in both runs')
    c.add_argument('--ref-ram-dir', type=Path)
    c.add_argument('--native-ram-dir', type=Path)
    c.add_argument('--route-name')
    c.add_argument('--card-pages', action='store_true', help='both runs must carry DEV_CARD_PAGE lines')
    add_common(c)
    r = sub.add_parser('run', help='run reference and native arms of a route, then compare')
    r.add_argument('--route', required=True)
    r.add_argument('--settled', default='')
    r.add_argument('--ram-frames', default='')
    r.add_argument('--capture-frames', default='')
    r.add_argument('--screen-hash', help='first:last[:step] for IVALICE_DEV_SCREEN_HASH (builds that have it)')
    r.add_argument('--card-pages', action='store_true', help='set IVALICE_DEV_CARD_PAGES=1 in both arms')
    r.add_argument('--save-roundtrip', action='store_true', help="also load each save in the other mode (route's load_route)")
    add_arms(r)
    add_common(r)
    t = sub.add_parser('roundtrip', help='save round trip only')
    t.add_argument('--load-route', required=True)
    t.add_argument('--ref-save', required=True, type=Path)
    t.add_argument('--native-save', required=True, type=Path)
    add_arms(t)
    add_common(t)
    args = p.parse_args(argv)
    if args.command != 'compare' and maple_paused():
        raise SystemExit('Maple hold (PAUSED.txt) active; nothing started')
    result = {'compare': command_compare, 'run': command_run, 'roundtrip': command_roundtrip}[args.command](args)
    status = result.get('verdict') or {PASS: 'MATCH', PASS_IGNORED: 'MATCH_EXCEPT_IGNORED'}.get(result.get('status'), 'X')
    return 0 if status in ('MATCH', 'MATCH_EXCEPT_IGNORED') else 1


if __name__ == '__main__':
    sys.exit(main())
