"""Generate bounded ARM9 resident banks from a completed native missing-code stop."""
import argparse
from collections import deque
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

import extend_private_dev_boot as ext
from retain_private_dev_boot import BANK, DEFAULT_ROOT, activity, checked

MAX_NEW = 65536
MAX_CHUNK = 8192
from private_preparation_limits import MAX_PACKAGE_BANKS
MAX_BANKS = MAX_PACKAGE_BANKS  # Includes the two initial CPU banks.
MAX_CALLS = 128
MAX_SPLIT_DEPTH = 4
MAX_FILTER_RETRIES = 2
REGION_ALIGNMENT = 524288
REGION_BYTES = 557056
WIDTH = {'arm': 4, 'thumb': 2}
BANK_FILES = ('.bin', '.toml', '.c', '_dispatch.c', '.h', '_identity.c')
PIN_HEAD = '54967a4e26bcd6ad46445d51bab3214decc3fd59'
PIN_SHA256 = 'b64d41cf1ef73fafe322d9df63dbdb9df7de27415986d1f2b6a77ec29b9c2055'
# The same pinned source built with the portable clang: the translator of the player package, which
# regenerates every recipe bank byte for byte (docs/DEV_LOG.md, 2026-11-30).
PLAYER_PIN_SHA256 = 'd7b072ba54babcd73029de2c420f0e7a70f355764ec085cf1311656e0d11426a'


def plan_region(known, load, size, pc, alignment, region_bytes, maximum, mode='arm', allow_mode_overlap=False):
    width = WIDTH[mode]
    if alignment < width or alignment & (alignment - 1) or not alignment <= region_bytes <= REGION_BYTES or region_bytes % width:
        raise ValueError('region must cover a power-of-two aligned window of at most %d bytes' % REGION_BYTES)
    if not 1 <= maximum <= MAX_NEW:
        raise ValueError('new-entry budget outside the supported range')
    budget = min(maximum, ext.MAX_BANK_ENTRIES - len(known))
    if budget < 1 or pc % width or not load <= pc <= load + size - width or (pc, mode) in known:
        raise ValueError('missing aligned resident frontier in the stopped mode and available resident entry capacity required')
    anchor = pc & ~(alignment - 1)
    low = max((load + width - 1) & ~(width - 1), anchor)
    high = min(load + size, anchor + region_bytes)
    # Both Thumb halfwords share one potential ARM instruction. Only an
    # explicit overlap request relaxes this fence for speculative entries.
    fenced_words = set() if allow_mode_overlap else {a & ~3 for a, m in known if m != mode}
    entries = [pc]
    existing = fenced = eligible = 0
    for address in range(low, high - width + 1, width):
        if (address, mode) in known:
            existing += 1
        elif address != pc and (address & ~3) in fenced_words:
            fenced += 1
        else:
            eligible += 1
            if address != pc and len(entries) < budget:
                entries.append(address)
    stats = dict(start=low, end_exclusive=high, alignment=alignment, requested_bytes=region_bytes,
                 allow_mode_overlap=allow_mode_overlap, entry_bytes=width, existing_entries=existing,
                 opposite_mode_fenced_entries=fenced, eligible_entries=eligible, planned_entries=len(entries),
                 deferred_by_entry_budget=eligible-len(entries))
    if mode == 'arm':
        stats.update(existing_arm_words=existing, thumb_fenced_words=fenced, eligible_words=eligible)
    return entries, stats


ENTRY = re.compile(r'\[\[entry_point\]\]\naddr=(\d+)\nmode="(arm|thumb)"\nname="[^"\n]+"\nsize=(\d+)')


def existing_keys(pkg, images, extra, cpu):
    image = images[cpu]
    raw = (pkg / f'image{cpu}.bin').read_bytes()
    load, size = image['load'], image['bytes']
    if len(raw) != size or load < 0 or load + size > 0x100000000 or image.get('cpu', cpu) != cpu:
        raise ValueError('initial CPU image bounds or identity differ')
    sha256, sha1 = hashlib.sha256(raw).hexdigest(), hashlib.sha1(raw).hexdigest()
    banks = [(f'authored_cpu{cpu}', f'cpu{cpu}.toml', None)]
    for bank in extra:
        if bank['cpu'] != cpu or bank.get('source_kind') != 'resident_initial_image':
            continue
        if (bank.get('source_image'), bank.get('source_sha256'), bank.get('source_start'),
                bank['runtime_start'], bank['size']) != (cpu, sha256, load, load, size):
            raise ValueError('resident bank source identity differs')
        if (pkg / (bank['id'] + '.bin')).read_bytes() != raw:
            raise ValueError('resident bank bytes differ from initial image')
        banks.append((bank['id'], bank['id'] + '.toml', bank['entry_count']))
    known = set()
    for name, file, count in banks:
        config = (pkg / file).read_text()
        header = config.partition('[[entry_point]]')[0].splitlines()
        for field in (f'id="{name}"', 'cpu="arm%d"' % (7 if cpu else 9), f'load_address={load}',
                      f'size={size}', 'authoritative_entry_points=true', f'sha1="{sha1}"'):
            if [line for line in header if line.startswith(field.split('=')[0]+'=')] != [field]:
                raise ValueError('resident compiler config identity differs for ' + name)
        configured = set()
        for addr, mode, span in ENTRY.findall(config):
            address, length = int(addr), int(span)
            width = 2 if mode == 'thumb' else 4
            if address % width or length < width or not load <= address <= load + size - length:
                raise ValueError('resident compiler entry bounds or mode differ')
            configured.add((address, mode))
        if not configured or len(configured) != config.count('[[entry_point]]') or (count is not None and count != len(configured)):
            raise ValueError('resident compiler entry list differs')
        dispatch = (pkg / (name + '_dispatch.c')).read_text()
        emitted = ext.dispatch_keys(dispatch)
        declared = re.findall(r'const unsigned g_dispatch_' + re.escape(name) + r'_len = (\d+)u;', dispatch)
        if declared != [str(len(emitted))] or not configured <= emitted or known & emitted:
            raise ValueError('resident dispatch entries missing, duplicated or overlapping')
        for address, mode in emitted:
            width = 2 if mode == 'thumb' else 4
            if address % width or not load <= address <= load + size - width:
                raise ValueError('resident dispatch bounds or mode differ')
        known.update(emitted)
    if len(known) > ext.MAX_BANK_ENTRIES:
        raise ValueError('parent resident entry limit exceeded')
    return known, raw


def parent_files(meta):
    names = ['abi_globals.inc', 'private_main.c']
    for cpu in range(2):
        names.extend((f'image{cpu}.bin', f'image{cpu}.inc', f'cpu{cpu}_identity.c', f'cpu{cpu}.toml',
                      f'authored_cpu{cpu}.c', f'authored_cpu{cpu}.h', f'authored_cpu{cpu}_dispatch.c'))
    for flag, stem in [('logo_reference', 'logo_reference'), ('boot_header', 'boot_header'), ('card_source', 'card_boot')]:
        if meta.get(flag):
            names.extend((stem + '.bin', stem + '.inc'))
    for bank in meta.get('extra_banks', []):
        name, cpu = bank['id'], bank['cpu']
        if not BANK.fullmatch(name) or cpu not in (0, 1) or f'_cpu{cpu}_' not in name:
            raise ValueError('invalid bank identifier or CPU')
        names.extend(name + suffix for suffix in BANK_FILES)
    if len(set(names)) != len(names):
        raise ValueError('duplicate bank identifier')
    return names


def pinned_translator(source):
    exe = source.resolve() / 'recompiler/build-ivalice/nds_recompile.exe'
    if not (source / '.git').exists():
        # The player package's file subset: every source file is checked against its recorded hash.
        from build_from_rom import check_upstream_subset
        check_upstream_subset(source)
        if hashlib.sha256(exe.read_bytes()).hexdigest() != PLAYER_PIN_SHA256:
            raise ValueError('player package translator executable differs')
        return exe
    head = subprocess.check_output(['git', '-C', str(source), 'rev-parse', 'HEAD'], text=True).strip()
    if head != PIN_HEAD or hashlib.sha256(exe.read_bytes()).hexdigest() != PIN_SHA256:
        raise ValueError('pinned translator checkout or executable differs')
    return exe


def write_config(path, name, entries, load, raw, mode):
    header = (f'[program]\nname="resident {mode.upper()} region"\n' + f'id="{name}"\ncpu="arm9"\nload_address={load}\n'
              + f'size={len(raw)}\nentry_pc={entries[0]}\nauthoritative_entry_points=true\n'
              + f'[identity]\nsha1="{hashlib.sha1(raw).hexdigest()}"\n')
    with path.open('x') as file:
        file.write(header)
        for address in entries:
            file.write(f'[[entry_point]]\naddr={address}\nmode="{mode}"\nname="dev_{address:x}_{mode}"\nsize={WIDTH[mode]}\n')


def rejected_rows(source, entries, mode='arm'):
    # Implicit rows may share validation with an earlier instruction. Inspect
    # the descriptor actually referenced by each row in the stopped mode.
    definitions = {name: (int(start, 16), int(size), pointer.strip())
                   for name, start, size, pointer in re.findall(
                       r'NdsStaticValidation\s+(g_validation_\w+)\s*=\s*\{0x([0-9a-fA-F]+)u,\s*(\d+)u,\s*([^,}]+),', source)}
    rows = re.findall(r'\{0x([0-9a-fA-F]+)u,\s*([01])u,\s*\w+,\s*&(g_validation_\w+)\}', source)
    accepted = set()
    for addr, thumb, name in rows:
        address = int(addr, 16)
        if address not in entries or (thumb == '1') != (mode == 'thumb'):
            continue
        if name not in definitions:
            raise ValueError('unrecognized native validation descriptor')
        start, size, pointer = definitions[name]
        if start <= address <= start + size - WIDTH[mode] and pointer not in ('NULL', '0', '0u'):
            accepted.add(address)
    return entries - accepted


def generate(out, translator, extra, raw, load, entries, chunk_size, mode,
             *, require_frontier=True, log_name='region-translation'):
    frontier = entries[0]
    required = {frontier} if require_frontier else set()
    pending = deque((entries[i:i+chunk_size], 0, 0) for i in range(0, len(entries), chunk_size))
    attempts, chunks, dropped = [], [], []
    published = set()
    removed_rows = 0
    if not re.fullmatch(r'[a-z][a-z0-9-]*', log_name):
        raise ValueError('simple translation log directory name required')
    log_dir = out / log_name
    log_dir.mkdir()
    source_hash = hashlib.sha256(raw).hexdigest()

    def drop(batch, reason):
        if required.intersection(batch):
            raise ValueError(f'actual resident {mode.upper()} frontier could not be generated ({reason})')
        if batch:
            dropped.append(dict(reason=reason, addresses=sorted(batch)))

    while pending:
        batch, depth, retries = pending.popleft()
        if len(attempts) >= MAX_CALLS or 2 + len(extra) >= MAX_BANKS:
            drop(batch, 'translator call limit' if len(attempts) >= MAX_CALLS else 'package bank limit')
            continue
        name = f'copy_cpu0_{len(extra)}'
        if (out / (name + '.bin')).exists():
            raise ValueError('new bank identifier collides with an existing bank')
        record = dict(number=len(attempts)+1, bank=name, requested=len(batch), split_depth=depth,
                      filter_retry=retries, first_address=batch[0], contains_frontier=bool(required.intersection(batch)))
        attempts.append(record)
        log_path = log_dir / ('attempt-%03d.log' % record['number'])
        with tempfile.TemporaryDirectory(prefix='work-', dir=log_dir) as staging:
            stage = Path(staging)
            config = stage / (name + '.toml')
            write_config(config, name, batch, load, raw, mode)
            with log_path.open('xb') as log:
                command = [str(translator), '--config', str(config), '--bin', str(out / 'image0.bin'),
                           '--out', str(stage), '--bank', name, '--validate-live-bytes', '--inline-leaf-max-insns', '0']
                try:
                    subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=90,
                                   env=dict(os.environ, NDSRECOMP_NO_RELOC_SCAN='1'))
                except (subprocess.CalledProcessError, subprocess.TimeoutExpired) as error:
                    record['result'] = 'translator failure'
                    record['detail'] = str(error)
            if 'result' not in record:
                dispatch = stage / (name + '_dispatch.c')
                text = dispatch.read_text()
                bad = rejected_rows(text, set(batch), mode)
                if not bad:
                    keys = {(address, mode) for address in batch}
                    restricted, removed = ext.restrict_dispatch(text, name, keys)
                    if published.intersection(batch) or len(keys) != len(batch) or not 1 <= len(keys) <= MAX_CHUNK:
                        raise ValueError('new resident bank overlaps or exceeds its entry limit')
                    dispatch.write_text(restricted)
                    (stage / (name + '.bin')).write_bytes(raw)
                    (stage / (name + '_identity.c')).write_text(
                        f'#include "runtime_arm.h"\nunsigned {name}_static(void){{return NDS_STATIC_CPU;}}\n')
                    for suffix in BANK_FILES:
                        if not (stage / (name + suffix)).is_file() or (out / (name + suffix)).exists():
                            raise ValueError('missing native output or immutable bank name collision')
                    for suffix in BANK_FILES:
                        (stage / (name + suffix)).rename(out / (name + suffix))
                    extra.append(dict(id=name, cpu=0, runtime_start=load, source_start=load, size=len(raw),
                                      entry_count=len(batch), source_kind='resident_initial_image',
                                      source_image=0, source_sha256=source_hash))
                    chunks.append(dict(id=name, mode=mode, entries=len(batch), attempt=record['number']))
                    published.update(batch)
                    removed_rows += removed
                    record.update(result='generated', filtered_dispatch_rows=removed)
                    continue
                record.update(result='missing or invalid validation', rejected_count=len(bad))
                if not required.intersection(bad):
                    drop(bad, 'missing or invalid validation')
                    batch = [address for address in batch if address not in bad]
                    if not batch:
                        continue
                    if retries < MAX_FILTER_RETRIES:
                        pending.appendleft((batch, depth, retries+1))
                        continue
        # A failed mixed batch must never lose the observed PC. Isolate it
        # immediately and keep the remaining speculative work in the queue.
        if required.intersection(batch) and len(batch) > 1:
            rest = [address for address in batch if address != frontier]
            pending.appendleft((rest, depth+1, 0))
            pending.appendleft(([frontier], depth+1, 0))
        elif len(batch) > 1 and depth < MAX_SPLIT_DEPTH:
            mid = len(batch)//2
            pending.appendleft((batch[mid:], depth+1, 0))
            pending.appendleft((batch[:mid], depth+1, 0))
        else:
            drop(batch, record['result'])
    missing = [address for group in dropped for address in group['addresses']]
    if not required <= published or len(missing) + len(published) != len(entries) or set(missing) != set(entries) - published:
        raise ValueError('incomplete resident region accounting')
    return dict(added_instructions=len(published), dropped_speculative_entries=len(missing), dropped=dropped,
                filtered_unrequested_dispatch_entries=removed_rows, chunks=chunks, translator_calls=len(attempts),
                attempts=attempts)


def bind_banks(out, extra):
    include = ['#include <stdlib.h>', '#include <stdio.h>', 'static NdsDispatchEntry* private_bank_storage[2];']
    profile = ['set(dev_dir "${CMAKE_CURRENT_LIST_DIR}")', 'set(dev_cli "${CMAKE_CURRENT_LIST_DIR}/private_main.c")']
    for bank in extra:
        name = bank['id']
        include.extend((f'extern const NdsDispatchEntry g_dispatch_{name}[];',
                        f'extern const unsigned g_dispatch_{name}_len;', f'extern unsigned {name}_static(void);'))
    include.append('static void private_bind_banks(DevBootProfile* p){')
    for bank in extra:
        name, cpu = bank['id'], bank['cpu']
        include.extend((
            f' {{DevNativeBank bank={{g_dispatch_{name},g_dispatch_{name}_len,{name}_static}};',
            f'  size_t count=(size_t)p->banks[{cpu}].count+bank.count;',
            '  NdsDispatchEntry* storage=(NdsDispatchEntry*)calloc(count,sizeof(*storage));',
            f'  if(!storage || !dev_boot_merge_bank(&p->banks[{cpu}],&bank,storage,count))',
            '   {fprintf(stderr,"Private bank merge failed\\n");exit(86);}',
            f'  free(private_bank_storage[{cpu}]);private_bank_storage[{cpu}]=storage;}}'))
    include.extend(('}', 'static void private_release_banks(void){free(private_bank_storage[0]);free(private_bank_storage[1]);}'))
    for cpu in range(2):
        files = ['"${CMAKE_CURRENT_LIST_DIR}/' + bank['id'] + suffix + '"' for bank in extra
                 if bank['cpu'] == cpu for suffix in ('.c', '_dispatch.c', '_identity.c')]
        profile.append(f'set(dev_cpu{cpu}_extra_sources ' + ' '.join(files) + ')')
    (out / 'extra_banks.inc').write_text('\n'.join(include) + '\n')
    (out / 'profile.cmake').write_text('\n'.join(profile) + '\n')


def prepare(args):
    root = checked(DEFAULT_ROOT)
    package, run, out = [checked(path, root) for path in (args.package, args.run, args.out)]
    if package.parent != root or run.parent != package or out.parent != root or out.exists():
        raise ValueError('direct private parent package/run and fresh sibling output required')
    if not 1 <= args.chunk_entries <= MAX_CHUNK:
        raise ValueError('chunk size must be 1..8192')
    manifest = checked(package / 'preparation.json', root)
    meta = json.loads(manifest.read_text())
    process = json.loads(checked(run / 'process.json', root).read_text())
    diagnostic = checked(run / 'stderr.log', root).read_text()
    stops = re.findall(r'^DEV_BOOT_STOP[^\n]*', diagnostic, re.M)
    stop = re.match(r'DEV_BOOT_STOP reason=missing native code cpu=0 pc=([0-9A-Fa-f]{1,8}) mode=(ARM|Thumb)\b', stops[0]) if len(stops)==1 else None
    if process.get('status') != 'RETURNED' or process.get('exit') != 86 or not stop:
        raise ValueError('completed missing-native-code CPU0 ARM or Thumb stop required')
    pc = int(stop[1], 16)
    mode = stop[2].lower()
    names = parent_files(meta)
    for name in names:
        if not checked(package / name, root).is_file():
            raise ValueError('prepared parent input missing: ' + name)
    main = (package / 'private_main.c').read_text()
    if not all(hook in main for hook in ('#include "extra_banks.inc"', 'private_bind_banks(&p);', 'private_release_banks();')):
        raise ValueError('prepared parent with immutable bank registration hooks required')
    extra = list(meta.get('extra_banks', []))
    known, raw = existing_keys(package, meta['images'], extra, 0)
    existing_keys(package, meta['images'], extra, 1)
    load = meta['images'][0]['load']
    entries, stats = plan_region(known, load, len(raw), pc, args.region_alignment, args.region_bytes, args.max_new_entries,
                                 mode, getattr(args, 'allow_mode_overlap', False))
    prior_banks = len(extra)
    if 2 + prior_banks + (len(entries)+args.chunk_entries-1)//args.chunk_entries > MAX_BANKS:
        raise ValueError('insufficient package bank slots for planned chunks')
    exe = pinned_translator(args.source)
    out.mkdir()
    for name in names:
        shutil.copyfile(package / name, out / name)
    report = generate(out, exe, extra, raw, load, entries, args.chunk_entries, mode)
    bind_banks(out, extra)
    report.update(cpu=0, mode=mode, pc=pc, region=stats, parent=str(package), run=str(run),
                  parent_preparation_sha256=hashlib.sha256(manifest.read_bytes()).hexdigest(),
                  resident_keys_before=len(known), resident_keys_after=len(known)+report['added_instructions'],
                  total_banks_before=prior_banks+2, total_banks_after=len(extra)+2,
                  limits=dict(new_entries=args.max_new_entries, chunk_entries=args.chunk_entries,
                              resident_entries_per_cpu=ext.MAX_BANK_ENTRIES, banks=MAX_BANKS, translator_calls=MAX_CALLS,
                              split_depth=MAX_SPLIT_DEPTH, filter_retries=MAX_FILTER_RETRIES,
                              maximum_region_bytes=REGION_BYTES))
    meta.update(extra_banks=extra, status='RESIDENT_REGION_GENERATED_NOT_RUN', resident_region=report)
    (out / 'preparation.json').write_text(json.dumps(meta, indent=2))
    print('Generated %d resident %s entries in %d immutable banks. Compilation and execution pending.' %
          (report['added_instructions'], mode.upper(), len(report['chunks'])))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('package', 'run', 'out', 'source'):
        parser.add_argument('--'+name, required=True, type=Path)
    parser.add_argument('--region-alignment', type=int, default=REGION_ALIGNMENT)
    parser.add_argument('--region-bytes', type=int, default=REGION_BYTES)
    parser.add_argument('--max-new-entries', type=int, default=MAX_NEW)
    parser.add_argument('--chunk-entries', type=int, default=MAX_CHUNK)
    parser.add_argument('--allow-mode-overlap', action='store_true',
                        help='allow speculative entries in the stopped mode over existing opposite-mode entries')
    args = parser.parse_args()
    with activity(DEFAULT_ROOT, 'prepare'):
        prepare(args)


if __name__ == '__main__':
    main()
