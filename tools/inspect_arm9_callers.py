"""Bounded read-only caller inspection; instruction-level output stays private.

This is a conservative ARM encoding classifier, not an execution engine or a
proof of code ownership. No automatic function search or out-of-window reads.
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import struct

from probe_arm9_translation import ROM_SHA256, digest, inside

BASE, END = 0x02000000, 0x02121678
CONDITIONS = ('eq ne cs cc mi pl vs vc hi ls ge lt gt le al nv').split()


def classify(word, pc):
    """Return encoding clues only; never label a raw word proven executable."""
    cond = word >> 28
    row = {'address': pc, 'word': word, 'condition': CONDITIONS[cond],
           'category': 'unclassified', 'pc_write': False}
    # The cond=15 extension space is deliberately not decoded as ordinary ARM.
    if cond == 15:
        return row
    if word & 0x0ffffff0 in (0x012fff10, 0x012fff30):
        call = word & 0x0ffffff0 == 0x012fff30
        row.update(category='indirect_call' if call else 'indirect_branch',
                   target_register=word & 15, pc_write=True)
        row['return_like'] = not call and (word & 15) == 14
    elif word & 0x0e000000 == 0x0a000000:
        displacement = word & 0xffffff
        if displacement & 0x800000:
            displacement -= 0x1000000
        row.update(category='direct_call' if word & 0x01000000 else 'direct_branch',
                   target=(pc + 8 + 4 * displacement) & 0xffffffff, pc_write=True)
    elif word & 0x0e000000 == 0x08000000:
        load, rn, mask = bool(word & (1 << 20)), (word >> 16) & 15, word & 0xffff
        row.update(category='block_load' if load else 'block_store', base_register=rn,
                   registers=[i for i in range(16) if mask & (1 << i)],
                   writeback=bool(word & (1 << 21)),
                   user_or_psr=bool(word & (1 << 22)),
                   pre_index=bool(word & (1 << 24)), up=bool(word & (1 << 23)),
                   pc_write=load and bool(mask & 0x8000))
        row['save_lr_stack_like'] = (cond == 14 and not load and rn == 13 and
                                    bool(mask & 0x4000) and word & 0x01f00000 == 0x01200000)
        row['return_like'] = load and rn == 13 and bool(mask & 0x8000)
    elif word & 0x0c000000 == 0x04000000 and not (word & (1 << 25) and word & (1 << 4)):
        load, rn, rd = bool(word & (1 << 20)), (word >> 16) & 15, (word >> 12) & 15
        row.update(category='load' if load else 'store', base_register=rn,
                   data_register=rd, width=1 if word & (1 << 22) else 4,
                   register_offset=bool(word & (1 << 25)),
                   writeback=bool(word & (1 << 21)) or not bool(word & (1 << 24)),
                   pc_write=load and rd == 15)
        if rn == 15 and not word & (1 << 25) and word & (1 << 24):
            offset = word & 4095
            row['literal_address'] = (pc + 8 + (offset if word & (1 << 23) else -offset)) & 0xffffffff
    elif word & 0x0f000000 == 0x0f000000:
        row.update(category='software_interrupt')
    elif word & 0x0c000000 == 0x0c000000:
        row.update(category='coprocessor')
    elif word & 0x0c000000 == 0 and not (word & 0x90 == 0x90):
        # Reject miscellaneous/PSR encodings in the test-opcode S=0 space.
        opcode = (word >> 21) & 15
        if opcode in (8, 9, 10, 11) and not word & (1 << 20):
            return row
        rd = (word >> 12) & 15
        row.update(category='data_processing', opcode=opcode,
                   source_register=(word >> 16) & 15, destination_register=rd,
                   changes_flags=bool(word & (1 << 20)),
                   pc_write=opcode not in (8, 9, 10, 11) and rd == 15)
        row['return_like'] = (word & 0x0fffffff) == 0x01a0f00e
    return row


def inspect_window(blob, start, site, leaf):
    rows = [classify(w[0], start + i * 4) for i, w in enumerate(struct.iter_unpack('<I', blob))]
    indexed = {row['address']: row for row in rows}
    clues = [row['address'] for row in rows if row['address'] <= site and row.get('save_lr_stack_like')]
    # This is a hypothesis only. No backwards decoding beyond this window.
    candidate = max(clues) if clues else None
    visited, pending, exits, calls = set(), [candidate] if candidate is not None else [], [], []
    while pending:
        pc = pending.pop()
        if pc in visited:
            continue
        if pc not in indexed:
            exits.append({'kind': 'window_boundary', 'address': pc})
            continue
        visited.add(pc)
        row = indexed[pc]
        category = row['category']
        if category in ('unclassified', 'coprocessor', 'software_interrupt'):
            exits.append({'kind': category, 'address': pc})
            continue
        conditional = row['condition'] != 'al'
        if category in ('direct_call', 'indirect_call'):
            calls.append(row)
            # Resumption is a structural assumption, not callee verification.
            pending.append(pc + 4)
        elif row.get('return_like'):
            exits.append({'kind': 'return_like', 'address': pc})
            if conditional:
                pending.append(pc + 4)
        elif category == 'direct_branch':
            pending.append(row['target'])
            if conditional:
                pending.append(pc + 4)
        elif row['pc_write']:
            exits.append({'kind': 'unresolved_pc_write', 'address': pc})
            if conditional:
                pending.append(pc + 4)
        else:
            pending.append(pc + 4)
    reached = [indexed[pc] for pc in sorted(visited)]
    return {'start': start, 'size': len(blob), 'site': site, 'sha256': hashlib.sha256(blob).hexdigest(),
            'words': rows, 'hypothesized_entry': candidate,
            'hypothesis_reaches_site': site in visited,
            'visited_addresses': sorted(visited), 'exits': exits, 'calls': calls,
            'reachable_categories': sorted({r['category'] for r in reached}),
            'leaf_call_reached': any(r['category'] == 'direct_call' and r['target'] == leaf for r in reached),
            'ownership': 'unproven; nearest stack-save clue and local ARM decode only',
            'literal_targets_in_window': [r['literal_address'] for r in reached
                                          if 'literal_address' in r and start <= r['literal_address'] < start + len(blob)],
            'literal_targets_outside_window': [r['literal_address'] for r in reached
                                               if 'literal_address' in r and not start <= r['literal_address'] < start + len(blob)]}


def encoding_observations(windows):
    """Whole-window clues, kept separate from entry-rooted reachability."""
    counts = Counter()
    words = [r for w in windows for r in w['words']]
    for w in windows:
        rows = w['words']
        before = [r for r in rows if r['address'] < w['site'] and r['condition'] == 'al']
        after = [r for r in rows if r['address'] > w['site'] and r['condition'] == 'al']
        counts['windows_with_prior_single_lr_stack_save'] += any(r['word'] & 0x0ffff000 == 0x052de000 for r in before)
        counts['windows_with_prior_mov_lr_to_other_register'] += any(
            r['word'] & 0x0fff0fff == 0x01a0000e and r.get('destination_register') not in (14, 15) for r in before)
        counts['windows_with_prior_stack_adjustment'] += any(
            r['category'] == 'data_processing' and r.get('destination_register') == 13
            and r.get('source_register') == 13 and r.get('opcode') in (2, 4) for r in before)
        counts['windows_with_following_return_like'] += any(r.get('return_like') for r in after)
        counts['windows_with_literal_targets_outside_window'] += any(
            'literal_address' in r and not w['start'] <= r['literal_address'] < w['start'] + w['size'] for r in rows)
        counts['windows_with_stack_access'] += any(r.get('base_register') == 13 for r in rows)
        counts['windows_with_nonstack_nonliteral_memory'] += any(
            'base_register' in r and r['base_register'] not in (13, 15) for r in rows)
    return {'windows': len(windows), 'words_reviewed': len(words),
            'window_category_counts': dict(Counter(r['category'] for r in words)),
            'recorded_calls_unconditional': sum(next(r for r in w['words'] if r['address'] == w['site'])['condition'] == 'al' for w in windows),
            'window_observations': dict(counts),
            'confidence': 'Raw encoding clues only, not proven code paths or execution dependencies.',
            'entry_rooted_counts': 'If no hypothesized entry was found, zero reachable dependencies means unassessed, not absent.'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('private-root', 'public-repo'):
        parser.add_argument('--' + name, type=Path, required=True)
    for name in ('candidate', 'rom', 'out', 'review-windows'):
        parser.add_argument('--' + name, type=Path)
    args = parser.parse_args()
    # A private root can contain the repository. Validate every supplied data
    # path against the resolved repository independently, before either mode
    # reads data, hashes a ROM or creates output (including unused arguments).
    repo = args.public_repo.resolve()
    private_paths = (args.candidate, args.rom, args.out, args.review_windows)
    if any(inside(path.resolve(), repo) for path in private_paths if path is not None):
        raise RuntimeError('Private input, output and review paths must resolve outside the public repository')
    if args.review_windows:
        root, repo, report = (p.resolve() for p in (args.private_root, args.public_repo, args.review_windows))
        if inside(root, repo) or not inside(report, root):
            raise RuntimeError('Saved instruction-level evidence must stay private')
        windows = json.loads(report.read_text(encoding='utf-8'))
        if not isinstance(windows, list) or len(windows) > 12 or any(w['size'] != 256 or len(w['words']) != 64 for w in windows):
            raise RuntimeError('Saved report exceeds the bounded window contract')
        print(json.dumps(encoding_observations(windows), indent=2))
        return
    if not all((args.candidate, args.rom, args.out)):
        parser.error('Fresh inspection requires --candidate, --rom and --out')
    candidate, rom, root, repo, out = (p.resolve() for p in
        (args.candidate, args.rom, args.private_root, args.public_repo, args.out))
    if inside(root, repo) or not all(inside(p, root) for p in (candidate, rom, out)) or out == root or out.exists():
        raise RuntimeError('Require approved private inputs and a fresh private output directory')
    if rom.stat().st_size != 134217728 or digest(rom) != ROM_SHA256:
        raise RuntimeError('ROM identity mismatch')
    description = json.loads(candidate.read_text(encoding='utf-8'))
    address, size = description['address'], description['bytes']
    sites = description['direct_call_sites']
    if (address != 0x0204AA4C or size != 12 or description['rom_sha256'] != ROM_SHA256
            or len(sites) != 12 or len(set(sites)) != 12
            or any(not isinstance(s, int) or s % 4 or not BASE+128 <= s <= END-128 for s in sites)):
        raise RuntimeError('Metadata exceeds approved leaf/caller-window scope')
    windows = []
    with rom.open('rb') as stream:
        header = stream.read(0x40)
        if struct.unpack_from('<4I', header, 0x20) != (0x4000, 0x02000800, BASE, END-BASE):
            raise RuntimeError('ARM9 layout mismatch')
        stream.seek(0x4000 + address - BASE)
        leaf = stream.read(size)
        if (len(leaf) != size or hashlib.sha256(leaf).hexdigest() != description['sha256']
                or list(struct.unpack('<3I', leaf))[:-1] != description['words']
                or struct.unpack('<3I', leaf)[-1] != 0xE12FFF1E
                or description['rom_offset'] != 0x4000 + address - BASE):
            raise RuntimeError('Leaf provenance mismatch')
        for site in sites:
            start = site - 128
            stream.seek(0x4000 + start - BASE)
            blob = stream.read(256)
            if len(blob) != 256:
                raise RuntimeError('Truncated approved window')
            call = classify(struct.unpack_from('<I', blob, 128)[0], site)
            if call['category'] != 'direct_call' or call['target'] != address:
                raise RuntimeError('Recorded caller provenance mismatch')
            windows.append(inspect_window(blob, start, site, address))
    out.mkdir(parents=True, exist_ok=False)
    # All instruction-level information remains in this private file.
    (out / 'caller-windows-private.json').write_text(json.dumps(windows, indent=2)+'\n', encoding='utf-8')
    summary = {'rom_identity': 'PASS', 'header_identity': 'PASS', 'leaf_provenance': 'PASS',
               'call_site_provenance': 'PASS', 'windows': len(windows), 'window_bytes_read': 256*len(windows),
               'windows_with_stack_save_clue': sum(w['hypothesized_entry'] is not None for w in windows),
               'hypotheses_reaching_recorded_site': sum(w['hypothesis_reaches_site'] for w in windows),
               'hypotheses_reaching_leaf_call': sum(w['leaf_call_reached'] for w in windows),
               'hypotheses_with_only_return_exits': sum(bool(w['exits']) and all(e['kind']=='return_like' for e in w['exits']) for w in windows),
               'reachable_categories': sorted({c for w in windows for c in w['reachable_categories']}),
               'reachable_extra_direct_calls': sum(r['category']=='direct_call' and r['target'] != address for w in windows for r in w['calls']),
               'reachable_indirect_calls': sum(r['category']=='indirect_call' for w in windows for r in w['calls']),
               'outside_window_literal_references': sum(len(w['literal_targets_outside_window']) for w in windows),
               'exit_categories': sorted({e['kind'] for w in windows for e in w['exits']}),
               'proven_parent_functions': 0, 'execution_attempted': False,
               'limitations': 'Encoding clues only; no ARM code ownership, startup reachability, callee behavior or memory contents proven.',
               'evidence_directory': str(out)}
    summary['encoding_observations'] = encoding_observations(windows)
    (out / 'summary.json').write_text(json.dumps(summary, indent=2)+'\n', encoding='utf-8')
    print(json.dumps(summary, indent=2))


if __name__ == '__main__':
    main()
