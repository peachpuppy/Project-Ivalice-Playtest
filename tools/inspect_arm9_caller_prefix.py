"""One approved 1024-byte caller prefix. Static clues only; no execution/codegen."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import struct

from inspect_arm9_callers import BASE, END, classify
from probe_arm9_translation import ROM_SHA256, digest, inside

PREFIX_BYTES = 1024
LEAF = 0x0204AA4C


def validate_paths(root, repo, report, rom, out):
    root, repo, report, rom, out = (p.resolve() for p in (root, repo, report, rom, out))
    if inside(root, repo) or any(inside(p, repo) for p in (report, rom, out)):
        raise RuntimeError('Private paths must resolve outside the public repository')
    if not all(inside(p, root) for p in (report, rom, out)) or out == root or out.exists():
        raise RuntimeError('Use private inputs and a fresh private child output directory')
    return root, repo, report, rom, out


def load_saved_windows(report):
    saved = json.loads(report.read_text(encoding='utf-8'))
    if not isinstance(saved, list) or len(saved) != 12:
        raise RuntimeError('Expected the twelve approved saved windows')
    windows = []
    for w in saved:
        start, site = w['start'], w['site']
        if (w['size'] != 256 or len(w['words']) != 64 or start % 4
                or not BASE <= start < start + 256 <= END or site != start + 128
                or [r['address'] for r in w['words']] != list(range(start, start + 256, 4))):
            raise RuntimeError('Saved window bounds mismatch')
        blob = struct.pack('<64I', *(r['word'] for r in w['words']))
        if hashlib.sha256(blob).hexdigest() != w['sha256']:
            raise RuntimeError('Saved window hash mismatch')
        # Reclassify saved words rather than trusting earlier derived fields.
        rows = [classify(r['word'], r['address']) for r in w['words']]
        call = rows[32]
        if call['category'] != 'direct_call' or call['target'] != LEAF:
            raise RuntimeError('Saved call-target mismatch')
        windows.append({'start': start, 'site': site, 'rows': rows, 'sha256': w['sha256']})
    if len({w['site'] for w in windows}) != 12:
        raise RuntimeError('Duplicate saved sites')
    return windows


def selection_score(w):
    after = [r for r in w['rows'] if r['address'] > w['site']]
    returns = [r['address'] for r in after if r.get('return_like') and r['condition'] == 'al']
    end = min(returns) if returns else w['start'] + 256
    tail = [r for r in after if r['address'] <= end]
    # Prefer a return visible in existing evidence, then the simplest suffix.
    # This ranks inspection usefulness; it does not assert a real parent entry.
    return (not bool(returns),
            sum(r['category'] in ('unclassified', 'coprocessor', 'software_interrupt', 'indirect_call') for r in tail),
            sum(r['category'] == 'direct_call' for r in tail),
            sum('base_register' in r for r in tail), end - w['site'], w['site'])


def read_prefix(stream, window_start):
    start = window_start - PREFIX_BYTES
    if window_start % 4 or start < BASE or window_start + 256 > END:
        raise RuntimeError('Approved prefix would exceed main-image bounds')
    stream.seek(0x4000 + start - BASE)
    blob = stream.read(PREFIX_BYTES)
    if len(blob) != PREFIX_BYTES:
        raise RuntimeError('Truncated caller prefix')
    return start, blob


def walk_local(rows, entry, site):
    indexed = {r['address']: r for r in rows}
    pending, seen, exits, calls, memory = [entry], set(), [], [], []
    while pending:
        pc = pending.pop()
        if pc in seen:
            continue
        if pc not in indexed:
            exits.append({'kind': 'range_boundary', 'address': pc})
            continue
        seen.add(pc)
        r = indexed[pc]
        category, conditional = r['category'], r['condition'] != 'al'
        if 'base_register' in r:
            memory.append(r)
        if category in ('unclassified', 'coprocessor', 'software_interrupt'):
            exits.append({'kind': category, 'address': pc})
            # Unknown semantics: stop even if conditional rather than guessing.
        elif category in ('direct_call', 'indirect_call'):
            calls.append(r)
            pending.append(pc + 4)  # possible continuation; callee return unverified
        elif r.get('return_like'):
            exits.append({'kind': 'return_like', 'address': pc})
            if conditional:
                pending.append(pc + 4)
        elif category == 'direct_branch':
            pending.append(r['target'])
            if conditional:
                pending.append(pc + 4)
        elif r['pc_write']:
            exits.append({'kind': 'unresolved_pc_write', 'address': pc})
            if conditional:
                pending.append(pc + 4)
        else:
            pending.append(pc + 4)
    return {'entry': entry, 'reaches_recorded_site': site in seen,
            'visited': sorted(seen), 'exits': exits, 'calls': calls, 'memory': memory,
            'code_ownership': 'unproven; static local encoding walk with assumed call resumption'}


def analyze(rows, site):
    seeds = {}
    for i, r in enumerate(rows):
        if r['address'] > site:
            continue
        if r.get('save_lr_stack_like'):
            seeds.setdefault(r['address'], []).append('stack_save_lr_clue')
        if r['word'] >> 28 == 14 and r['word'] & 0x0ffff000 == 0x052de000:
            seeds.setdefault(r['address'], []).append('single_lr_stack_save_clue')
        if i and rows[i-1].get('return_like') and rows[i-1]['condition'] == 'al':
            seeds.setdefault(r['address'], []).append('following_return_boundary_clue')
    addresses = {r['address'] for r in rows}
    for r in rows:
        if r['category'] == 'direct_call' and r['target'] in addresses and r['target'] <= site:
            seeds.setdefault(r['target'], []).append('local_incoming_call_encoding')
    hypotheses = []
    for entry, reasons in sorted(seeds.items()):
        result = walk_local(rows, entry, site)
        result['entry_clues'] = sorted(set(reasons))
        hypotheses.append(result)
    # Do not disguise absence of a recognized seed as absence of dependencies.
    return {'hypotheses': hypotheses,
            'site_forward_only': walk_local(rows, site, site),
            'words': rows, 'entry_justified': False,
            'limits': 'Partial ARM classifier, no external incoming-edge evidence, no runtime path or memory/callee verification.'}


def sanitized_summary(analysis):
    reaching = [h for h in analysis['hypotheses'] if h['reaches_recorded_site']]
    forward = analysis['site_forward_only']
    rows = analysis['words']
    return {'new_rom_bytes_inspected': PREFIX_BYTES, 'saved_context_bytes': 256,
            'entry_hypotheses': len(analysis['hypotheses']), 'hypotheses_reaching_site': len(reaching),
            'all_hypothesis_exit_categories': sorted({e['kind'] for h in analysis['hypotheses'] for e in h['exits']}),
            'entry_clue_categories': sorted({c for h in analysis['hypotheses'] for c in h['entry_clues']}),
            'reaching_hypotheses_with_only_return_exits': sum(bool(h['exits']) and all(e['kind'] == 'return_like' for e in h['exits']) for h in reaching),
            'entry_justified': False, 'startup_reachability_verified': False,
            'hypothesis_exit_categories': sorted({e['kind'] for h in reaching for e in h['exits']}),
            'forward_only_exit_categories': sorted({e['kind'] for e in forward['exits']}),
            'forward_only_unresolved_calls': len(forward['calls']),
            'forward_only_memory_operands': len(forward['memory']),
            'forward_only_memory_base_categories': dict(Counter('stack' if r['base_register']==13 else 'pc' if r['base_register']==15 else 'other_register' for r in forward['memory'])),
            'whole_range_categories': dict(Counter(r['category'] for r in rows)),
            'missing_evidence': ['proven entry/code ownership', 'callee behavior and return guarantees',
                                 'actual memory addresses/contents and input state', 'path from ARM9 startup',
                                 'complete decoder coverage for unclassified words'],
            'generated_game_code': False, 'execution_attempted': False,
            'interpretation': 'Static encoding hypotheses only; forward-only analysis starts at call site, not a function entry.'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('private-root', 'public-repo', 'windows', 'rom', 'out'):
        parser.add_argument('--'+name, type=Path, required=True)
    args = parser.parse_args()
    _, _, report, rom, out = validate_paths(args.private_root, args.public_repo, args.windows, args.rom, args.out)
    windows = load_saved_windows(report)
    selected = min(windows, key=selection_score)
    # Hash-only pass for identity is explicitly authorized; no image-wide analysis.
    if rom.stat().st_size != 134217728 or digest(rom) != ROM_SHA256:
        raise RuntimeError('ROM identity mismatch')
    with rom.open('rb') as stream:
        start, blob = read_prefix(stream, selected['start'])
    rows = [classify(w[0], start+i*4) for i,w in enumerate(struct.iter_unpack('<I', blob))] + selected['rows']
    analysis = analyze(rows, selected['site'])
    summary = sanitized_summary(analysis)
    summary.update(rom_identity='PASS', saved_window_hashes='PASS', evidence_directory=str(out))
    out.mkdir(parents=True, exist_ok=False)
    private = {'source_report_sha256': digest(report), 'rom_sha256': ROM_SHA256,
               'prefix_start': start, 'prefix_size': len(blob),
               'prefix_sha256': hashlib.sha256(blob).hexdigest(),
               'selected_window': selected, 'selection_scores': [selection_score(w) for w in windows],
               'analysis': analysis, 'tool_sha256': digest(Path(__file__))}
    (out/'prefix-analysis-private.json').write_text(json.dumps(private, indent=2)+'\n', encoding='utf-8')
    (out/'summary.json').write_text(json.dumps(summary, indent=2)+'\n', encoding='utf-8')
    print(json.dumps(summary, indent=2))


if __name__ == '__main__':
    main()
