"""Summarize an IVALICE_DEV_FRAME_PROFILE run per frame window.

usage: frame_profile_report.py PREFIX [--routes ROUTES_JSON --route NAME] [--window NAME=A-B ...]
                               [--regions REGIONS_ROWS_C] [--slow-ms 25] [--top 12] [--worst 5]

PREFIX is the value given to IVALICE_DEV_FRAME_PROFILE (files PREFIX.frames.csv,
PREFIX.slices.bin, PREFIX.meta.txt). Windows come from routes.json `dip_windows`
(frame ranges, inclusive) and/or --window. --regions maps ARM9 start-PC granules to
region blocks using the package's regions_cpu0_rows.c (rows "{0xADDRu, thumb, fn, ...}").

For each window it prints: the worst frames with their split into sections (ms),
the average split of the slow frames (over --slow-ms) next to the window's median
frame, and the code that the slow frames' slices started in, ranked by host time.
Section names: arm9/arm7 run (guest code, net of devices), irq (slices that start in
IRQ mode), halt (one-turn slices of a halted CPU), device9/7 (device advance at the
slice's first turn, net), geometry (3D command engine), render2d/3d, audio, gx_mmio
(guest geometry register access), outside (main loop between slices).
"""
import argparse
import collections
import csv
import json
import re
import statistics
import numpy as np
from pathlib import Path

SECTIONS = ['arm9_run', 'arm9_irq', 'arm9_halt', 'arm7_run', 'arm7_irq', 'arm7_halt', 'device9', 'device7',
            'geometry', 'render2d', 'render3d', 'audio', 'gx_mmio', 'outside']
KINDS = ['run', 'irq', 'halt']

ap = argparse.ArgumentParser()
ap.add_argument('prefix')
ap.add_argument('--routes')
ap.add_argument('--route')
ap.add_argument('--window', action='append', default=[])
ap.add_argument('--regions')
ap.add_argument('--slow-ms', type=float, default=25.0)
ap.add_argument('--top', type=int, default=12)
ap.add_argument('--worst', type=int, default=5)
ap.add_argument('--json', help='also write the numbers to this file')
a = ap.parse_args()

meta = dict(l.strip().split('=', 1) for l in open(a.prefix + '.meta.txt') if '=' in l)
hz = float(meta['tick_hz'])
shift = int(meta['shift'])
ms = lambda ticks: ticks * 1000.0 / hz

frames = {}
for row in csv.DictReader(open(a.prefix + '.frames.csv')):
    r = {k: int(v) for k, v in row.items()}
    frames[r['frame']] = r

# Records: frame, key, ticks, slices, turns, instructions (uint32 each).
recs = np.fromfile(a.prefix + '.slices.bin', dtype='<u4')
recs = recs[:len(recs) - len(recs) % 6].reshape(-1, 6).astype(np.uint64)

region_of = {}  # granule -> region number (ARM9)
region_span = {}
if a.regions:
    votes = collections.defaultdict(collections.Counter)
    for m in re.finditer(r'\{0x([0-9A-Fa-f]+)u,\s*(\d)u,\s*regions_cpu0_(\d+),', open(a.regions).read()):
        addr, region = int(m.group(1), 16), int(m.group(3))
        votes[addr >> shift][region] += 1
        lo, hi = region_span.get(region, (addr, addr))
        region_span[region] = (min(lo, addr), max(hi, addr))
    region_of = {g: c.most_common(1)[0][0] for g, c in votes.items()}


def label(key):
    cpu, kind, g = key >> 31, (key >> 29) & 3, key & 0x1FFFFFFF
    name = 'ARM%d' % (7 if cpu else 9)
    if g == 0x1FFFFFFF:
        return name + ' other (table overflow)'
    if kind == 2:
        return name + ' halted'
    tag = ' [irq]' if kind == 1 else ''
    if not cpu and g in region_of:
        r = region_of[g]
        lo, hi = region_span[r]
        return 'ARM9 region %d %08X-%08X%s' % (r, lo, hi, tag)
    return '%s %08X-%08X%s%s' % (name, g << shift, ((g + 1) << shift) - 1, tag, '' if cpu else ' (no region)')


windows = {}
if a.routes and a.route:
    windows.update(json.load(open(a.routes))['routes'][a.route].get('dip_windows') or {})
for w in a.window:
    name, rng = w.split('=')
    lo, hi = rng.split('-')
    windows[name] = [int(lo), int(hi)]
last = max(frames)
windows['whole run'] = [min(frames), last]

out = {}


def split(rows):
    return {s: statistics.mean(ms(r[s]) for r in rows) for s in SECTIONS} if rows else {}


for name, (lo, hi) in windows.items():
    rows = [frames[f] for f in range(lo, hi + 1) if f in frames and f != last]
    if not rows:
        continue
    times = [ms(r['ticks']) for r in rows]
    slow = [r for r in rows if ms(r['ticks']) > a.slow_ms]
    median_t = statistics.median(times)
    typical = sorted(rows, key=lambda r: r['ticks'])[len(rows) // 2 - 2: len(rows) // 2 + 3]
    print('\n== %s (frames %d-%d): %d frames, median %.1f ms, worst %.1f ms, over 16.7/25/33 ms: %d/%d/%d' % (
        name, lo, hi, len(rows), median_t, max(times), sum(t > 16.7 for t in times), sum(t > 25 for t in times),
        sum(t > 33.3 for t in times)))
    worst = sorted(rows, key=lambda r: -r['ticks'])[:a.worst]
    print('  worst frames (ms): frame total | ' + ' '.join(SECTIONS) + ' | insns9 insns7 region%% turns9 turns7 slices9 slices7 irq9 irq7 dma9 validations')
    for r in worst:
        reg = 100.0 * r['region_insns'] / r['insns9'] if r['insns9'] else 0
        print('   %6d %6.1f | %s | %d %d %.0f%% %d %d %d %d %d %d %d %d' % (
            r['frame'], ms(r['ticks']), ' '.join('%.1f' % ms(r[s]) for s in SECTIONS), r['insns9'], r['insns7'], reg,
            r['turns9'], r['turns7'], r['slices9'], r['slices7'], r['irq9'], r['irq7'], r['dma9'], r['rb_validations']))
    s_slow, s_typ = split(slow), split(typical)
    if slow:
        print('  mean split, %d slow frames (> %.0f ms) vs 5 median frames:' % (len(slow), a.slow_ms))
        for s in SECTIONS:
            if s_slow[s] >= 0.05 or s_typ[s] >= 0.05:
                print('   %-10s %6.2f ms   vs %6.2f ms' % (s, s_slow[s], s_typ[s]))
        mean = lambda key, rs: statistics.mean(r[key] for r in rs)
        for key in ('insns9', 'insns7', 'turns9', 'turns7', 'slices9', 'slices7', 'region_insns', 'irq9', 'dma9'):
            print('   %-12s %12.0f   vs %12.0f' % (key, mean(key, slow), mean(key, typical)))
    pick = slow if slow else worst
    agg = collections.defaultdict(lambda: [0, 0, 0, 0])
    sel = recs[np.isin(recs[:, 0], np.array([r['frame'] for r in pick], dtype=np.uint64))]
    keys, inv = np.unique(sel[:, 1], return_inverse=True)
    sums = np.zeros((len(keys), 4), dtype=np.uint64)
    for c in range(4):
        np.add.at(sums[:, c], inv, sel[:, 2 + c])
    for key, (t, n, turns, insns) in zip(keys.tolist(), sums.tolist()):
        g = agg[label(int(key))]
        g[0] += t; g[1] += n; g[2] += turns; g[3] += insns
    total = sum(g[0] for g in agg.values())
    print('  code where the %s frames\' slices started (ms per frame; share of slice CPU time):' % ('slow' if slow else 'worst'))
    print('   %-46s %8s %6s %9s %11s %9s' % ('', 'ms/frame', 'share', 'slices/f', 'turns/slice', 'ns/insn'))
    for lab, (t, n, turns, insns) in sorted(agg.items(), key=lambda kv: -kv[1][0])[:a.top]:
        print('   %-46s %8.2f %5.1f%% %9.0f %11.1f %9.1f' % (lab, ms(t) / len(pick), 100.0 * t / total if total else 0,
              n / len(pick), turns / n if n else 0, ms(t) * 1e6 / insns if insns else 0))
    out[name] = dict(frames=len(rows), median_ms=median_t, worst_ms=max(times), slow=len(slow), slow_split=s_slow,
                     typical_split=s_typ, top=[(lab, ms(g[0]) / len(pick)) for lab, g in
                                               sorted(agg.items(), key=lambda kv: -kv[1][0])[:a.top]])
if a.json:
    Path(a.json).write_text(json.dumps(out, indent=1))
