"""Resolve the debugger's stop and last instructions without guessing overlay identity."""
import json
from pathlib import Path
import re

import lookup_arm9_symbol as symbols
from private_overlay_source import observed_prefix


ADDRESS = r'cpu=([01]) pc=([0-9A-Fa-f]{8}) mode=(ARM|Thumb)'
STOP = re.compile(r'^DEV_BOOT_STOP reason=(.+?) '+ADDRESS+r'\b', re.M)
RECENT = re.compile(r'^  recent '+ADDRESS+r'\s*$', re.M)


def resolve(records, cpu, pc, mode, identity=None):
    address = int(pc,16)
    row = dict(cpu=int(cpu), pc=f'0x{address:08x}', mode=mode)
    if cpu != '0' or mode != 'ARM':
        return row
    try:
        hit = symbols.lookup(records, pc=address, overlay_sha256=identity['overlay_sha256'] if identity else None)
    except symbols.UnnamedAddress:
        return row
    except symbols.OverlayIdentityRequired:
        row['requires_overlay_identity'] = True
        return row
    record = hit['record']
    if identity and (record['overlay_id'], record['overlay_runtime_start'], record['overlay_size']) != (
            identity['overlay_id'], identity['runtime_start'], identity['size']):
        raise ValueError('overlay coordinates in the symbol map differ from the stop evidence')
    row['symbol'] = (record.get('aliases') or [record['name']])[0]
    row['offset'] = address - record['runtime_address']
    row['generated_name'] = record['name']
    return row


def stop_identity(run, path, cpu, pc, mode):
    evidence = json.loads(path.read_bytes())
    if (not isinstance(evidence, dict) or evidence.get('schema') != 'ivalice-owned-rom-overlay-frontier-v1'
            or cpu != '0' or evidence.get('cpu') != 0 or evidence.get('matched_window_unique') is not True
            or not isinstance(evidence.get('origin_run'), str) or Path(evidence['origin_run']).resolve() != run
            or not symbols.full_sha256(evidence.get('overlay_sha256'))):
        raise ValueError('unique overlay evidence from this exact run is required')
    prefix = observed_prefix(run.parent,run)
    address = int(pc,16)
    base, size = evidence.get('runtime_start'), evidence.get('size')
    if (prefix != evidence.get('frontier_prefix') or prefix['pc'] != address or prefix['thumb'] != int(mode=='Thumb')
            or type(base) is not int or type(size) is not int or type(evidence.get('overlay_id')) is not int
            or not 0 <= base <= address < address+prefix['size'] <= base+size <= 2**32
            or evidence.get('matched_window_runtime_start') != address or evidence.get('matched_window_size') != prefix['size']
            or evidence.get('matched_prefix_hashes') != prefix['hashes']):
        raise ValueError('overlay receipt differs from the live stop prefix')
    return evidence


def explain(records, run, overlay_evidence=None):
    run = run.resolve()
    process = json.loads((run/'process.json').read_bytes())
    if not isinstance(process, dict) or process.get('status') != 'RETURNED' or process.get('exit') != 86:
        raise ValueError('a completed diagnostic native stop is required')
    stderr = (run/'stderr.log').read_text(encoding='utf-8', errors='replace')
    stops = list(STOP.finditer(stderr))
    if len(stops) != 1:
        raise ValueError('expected exactly one DEV_BOOT_STOP in this run')
    stop = stops[0]
    reason, cpu, pc, mode = stop.groups()
    evidence = stop_identity(run,overlay_evidence,cpu,pc,mode) if overlay_evidence is not None else None
    stopped = resolve(records,cpu,pc,mode,evidence)
    if evidence:
        stopped.update(overlay_id=evidence['overlay_id'], overlay_sha256=evidence['overlay_sha256'])
    # Recent entries have no per-instruction overlay identity. Even two
    # identical addresses can refer to code from different overlay loads.
    recent = [resolve(records,*match.groups()) for match in RECENT.finditer(stderr,stop.end())]
    return dict(reason=reason,stop=stopped,recent=recent)
