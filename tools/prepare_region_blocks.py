"""Join the game's most used instructions into larger functions, so the native code runs faster.

Stage 2 of docs/DESIGN_STAGED_NATIVE_ARCHITECTURE_01.md; design and safety argument in
docs/DESIGN_REGION_BLOCKS_01.md. At run time the regions are used with IVALICE_DEV_BLOCKS=fast.

Who calls it: tools/build_from_rom.py during Setup, with the options stored in release/recipe-966; and developers
who try other options (tools/export_tester_recipe.py then puts their package into a recipe).

What goes in
    --package   a package folder: the C files the translator made from the game, one function for each instruction
    --counts    how often each instruction ran in recorded play (text files from IVALICE_DEV_ROW_COUNTS runs)
What comes out
    --out       a new package next to the first: a copy of its top-level files plus regions_cpuN_NN.c (the joined
                functions) and regions_cpuN_rows.c (their table). profile.cmake and private_main.c are switched
                from any milestone-1 block bank to the regions; region-bank.json is a receipt with hashes and
                counts. The copied files are unchanged, so the compiler has only the new files to do.

No translator is run. The pinned translator's range finder stops at the first unconditional branch
(DESIGN_BLOCK_RUN_LOOP_01.md), so this tool builds regions from the per-instruction functions the package already
compiles and byte-validates (authored_cpuN.c and the copy_cpuN_N banks):

* Which instructions: each counted row is identified in the package's dispatch tables by address, mode and its
  validation record (address, size, dependency count and a hash of the expected bytes). Rows that match no or
  several functions are skipped and counted.
* Regions: executed instructions of the same bank and mode, grouped by address (a new region starts after a gap
  larger than --gap bytes or at --max-rows). Regions are taken by execution weight until --coverage of all counted
  instructions is reached. Region address spans never overlap (heavier wins), so the runtime's block table has
  each region's rows contiguous.
* Code: tools/region_code.py copies the statements of each instruction. Its heading explains --lean, --tight,
  --tight2, --tight4, --cold and --flags.

--fill-holes (docs/DEV_LOG_SPEED_966_20261128.md): instructions found later live in extension banks (copy_cpu0_N),
so one guest function can have rows in two banks. Regions hold rows of one bank, and the hole left by the other
bank's rows costs a scheduler turn on every pass (a 13-instruction search loop at 0x02092CB4 left and re-entered
its region on every iteration). With this option regions are chosen exactly as by default, then the rows of other
banks that lie inside a chosen region are added to it. See fill_holes().

The runtime uses a region only after the ordinary selector has chosen, for every one of its instructions, exactly
the row its code was copied from (the ``verified`` table), and only while a code-write watch proves those bytes
are unchanged; see runtime/dev_region_blocks.inc.
"""
import argparse
import bisect
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys
from typing import NamedTuple

sys.path.insert(0, str(Path(__file__).resolve().parent))
from prepare_block_bank import CHECK, FUNC_START, LABEL, live_segments  # noqa: E402
import region_code  # noqa: E402
from side_by_side import SideBySide  # noqa: E402

DISPATCH_ROW = re.compile(r'^\s*\{0x([0-9A-F]{8})u, ([01])u, (\w+), &(g_validation_\w+)\},$')
VALIDATION = re.compile(r'^static const NdsStaticValidation (g_validation_\w+) = '
                        r'\{0x([0-9A-F]{8})u, (\d+)u, (g_validation_\w+_bytes), (\w+), (\d+)u\};$')
BYTES_START = re.compile(r'^static const uint8_t (g_validation_\w+_bytes)\[\] = \{$')
ROWS_IN_A_FILE = 4000  # a new regions_cpuN_NN.c starts after this many instructions


class CountedKey(NamedTuple):
    """What identifies an instruction in the row counts and in the dispatch tables."""
    address: int
    thumb: int
    data_address: int  # the bytes that must be in memory for the translated code to be valid
    data_size: int
    dependencies: int
    data_hash: int


class Row(NamedTuple):
    """One executed instruction and the function that holds its code."""
    address: int
    thumb: int
    bank: str
    function: str
    count: int
    key: CountedKey


class CpuRegions(NamedTuple):
    """The finished regions of one CPU."""
    files: list      # the lines of each regions_cpuN_NN.c
    rows_file: list  # the lines of regions_cpuN_rows.c
    receipt: dict


def fail(message):
    raise SystemExit('prepare_region_blocks: ' + message)


# ---- reading the package and the counts

def fnv(data):
    """The 32-bit FNV-1a hash the runtime writes into its row counts."""
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


def read_counts(paths, cpu=0):
    """{CountedKey: how often it ran} for the rows of one CPU."""
    counts = {}
    for path in paths:
        for line in Path(path).read_text().splitlines():
            fields = line.split()
            if len(fields) != 9 or fields[0] != str(cpu):
                continue
            key = CountedKey(int(fields[1], 16), int(fields[2]), int(fields[5], 16), int(fields[6]),
                             int(fields[7]), int(fields[8], 16))
            counts[key] = counts.get(key, 0) + int(fields[3])
    return counts


def read_dispatch(path, counted=None):
    """The (CountedKey, function) pairs of a bank's table, optionally limited to the (address, thumb) in counted."""
    lines = path.read_text().splitlines()
    byte_lines, validations, rows = {}, {}, []
    number = 0
    while number < len(lines):
        line = lines[number]
        if line.startswith('static const uint8_t ') and (match := BYTES_START.match(line)):
            end = lines.index('};', number)
            byte_lines[match.group(1)] = (number + 1, end)
            number = end + 1
            continue
        if line.startswith('static const NdsStaticValidation ') and (match := VALIDATION.match(line)):
            name, data_address, data_size, bytes_name, _, dependencies = match.groups()
            validations[name] = (int(data_address, 16), int(data_size), bytes_name, int(dependencies))
        elif '{0x' in line and (match := DISPATCH_ROW.match(line)):
            address, thumb = int(match[1], 16), int(match[2])
            if counted is None or (address, thumb) in counted:
                rows.append((address, thumb, match[3], match[4]))
        number += 1
    # Decode only byte arrays referenced by candidate rows. Several rows
    # can share one validation. The caller still checks the full key.
    pairs, hashes = [], {}
    for address, thumb, function, validation in rows:
        data_address, data_size, bytes_name, dependencies = validations[validation]
        if bytes_name not in hashes:
            first, end = byte_lines[bytes_name]
            octets = re.findall(r'0x([0-9A-F]{2})u', ' '.join(lines[first:end]))
            hashes[bytes_name] = fnv(bytes.fromhex(''.join(octets)))
        pairs.append((CountedKey(address, thumb, data_address, data_size, dependencies, hashes[bytes_name]), function))
    return pairs


def bank_names(package, cpu, profile):
    """Banks of one CPU: authored_cpuN plus every bank listed in dev_cpuN_extra_sources."""
    names = ['authored_cpu%d' % cpu]
    sources = re.search(r'set\(dev_cpu%d_extra_sources ([^\n]*)\)' % cpu, profile)
    for file in (re.findall(r'/([\w.]+)"', sources.group(1)) if sources else []):
        name = re.sub(r'(_dispatch|_identity)?\.c$', '', file)
        if name not in names:
            names.append(name)
    return [name for name in names
            if (package / (name + '_dispatch.c')).is_file() and (package / (name + '.c')).is_file()]


def match_rows(package, cpu, profile, counts, work):
    """Find the function of every counted instruction.
    -> (rows, instructions run without a match, instructions run with several matches)"""
    candidates = {}
    counted = {(key.address, key.thumb) for key in counts}
    banks = bank_names(package, cpu, profile)
    files = [package / (bank + '_dispatch.c') for bank in banks]
    tables = work.map(read_dispatch, files, [file.stat().st_size for file in files], counted)
    for bank, table in zip(banks, tables):
        for key, function in table:
            if key in counts:
                candidates.setdefault(key, []).append((function, bank))
    # One row per address and mode in the block table: keep the most executed version.
    best, unmatched, ambiguous = {}, 0, 0
    for key, count in counts.items():
        matches = candidates.get(key, [])
        if not matches:
            unmatched += count
        elif len(set(matches)) > 1:
            ambiguous += count
        else:
            function, bank = matches[0]
            place = (key.address, key.thumb)
            if place not in best or count > best[place].count:
                best[place] = Row(key.address, key.thumb, bank, function, count, key)
    return list(best.values()), unmatched, ambiguous


def acceptable(lines):
    """A live segment that can be copied into a region scope."""
    for line in lines:
        # Another label or a goto would refer to code that is not copied.
        if LABEL.match(line) or line.lstrip().startswith(('static ', '#')) or 'goto ' in line:
            return False
    return any(line.strip() == CHECK for line in lines)


def wanted_bodies(path, names):
    """Skip unused functions without iterating over every line of large banks."""
    found = {}
    if not names:
        return found
    # The generator puts each definition and its closing brace at column
    # zero. Keep partial lines across reads, and normalize CRLF as before.
    pending = ''
    fragments = []
    name = None
    with open(path, 'r') as source:
        while True:
            chunk = source.read(1024 * 1024)
            data = pending + chunk
            if not chunk:
                if not pending:
                    break
                data += '\n'
            start = 0
            while True:
                if name is not None:
                    end = data.find('\n}\n', start)
                    if end < 0:
                        # Only the last two characters can start a closing
                        # delimiter split across reads. Scan each chunk once.
                        keep = max(start, len(data) - 2)
                        fragments.append(data[start:keep])
                        start = keep
                        break
                    body = data[start:end]
                    if fragments:
                        fragments.append(body)
                        body = ''.join(fragments)
                        fragments.clear()
                    found[name] = body.split('\n')[1:]
                    if len(found) == len(names):
                        return found
                    name = None
                    start = end + 3
                if not data.startswith('void ', start):
                    pos = data.find('\nvoid ', start)
                    if pos < 0:
                        start = data.rfind('\n') + 1
                        break
                    start = pos + 1
                end = data.find('\n', start)
                if end < 0:
                    break
                match = FUNC_START.match(data[start:end])
                if match and match.group(1) in names:
                    name = match.group(1)
                    start = end
                else:
                    start = end + 1
            if not chunk:
                break
            pending = data[start:]
    return found


def bank_segments(bank_rows, single_only):
    """The segments of one bank file, for read_segments. bank_rows = (file, {function: addresses of its rows})"""
    path, addresses = bank_rows
    segments = {}
    for function, body in wanted_bodies(path, set(addresses)).items():
        if single_only and len(set(addresses[function])) > 1:
            continue
        address = addresses[function][-1]
        statements = live_segments(body).get(address)
        if statements is not None and acceptable(statements):
            segments[function] = ['L_%08X:' % address] + statements
    return segments


def read_segments(package, rows, single_only, work):
    """{function: [its label, then the statements it can execute]}; each bank file is read once.

    A bank function can hold several instructions. By default the segment of one of them is kept for the function;
    a region holding another of its rows stops the tool (none of the packages so far had one). --fill-holes can put
    such rows into regions, so it leaves these functions out (single_only)."""
    banks = {}
    for row in rows:
        # The address comes from the tables, not from the function name.
        banks.setdefault(row.bank, {}).setdefault(row.function, []).append(row.address)
    tasks = [(package / (bank + '.c'), addresses) for bank, addresses in sorted(banks.items())]
    segments = {}
    for found in work.map(bank_segments, tasks, [path.stat().st_size for path, _ in tasks], single_only):
        segments.update(found)
    return segments


# ---- choosing the regions

def form_regions(rows, gap, max_rows):
    """Group rows of the same bank and mode that are neighbours in memory. -> a list of lists"""
    groups = {}
    for row in rows:
        groups.setdefault((row.bank, row.thumb), []).append(row)
    regions = []
    for group in groups.values():
        group.sort()
        current = []
        for row in group:
            if current and (row.address - current[-1].address > gap or len(current) >= max_rows):
                regions.append(current)
                current = []
            current.append(row)
        regions.append(current)
    return regions


def executed(rows):
    return sum(row.count for row in rows)


def choose(regions, coverage, total):
    """Heaviest regions first, with pairwise disjoint address spans.
    -> (the regions in address order, how many executed instructions they cover)"""
    taken, spans, covered = [], [], 0
    for region in sorted(regions, key=executed, reverse=True):
        if covered >= coverage * total:
            break
        first, last = region[0].address, region[-1].address
        if any(first <= other_last and last >= other_first for other_first, other_last in spans):
            continue
        taken.append(region)
        spans.append((first, last))
        covered += executed(region)
    taken.sort(key=lambda region: region[0].address)
    return taken, covered


def snapshot_check(package, rows):
    """-> compatible(row, bank): could the row's code be in memory together with this bank?

    Every bank has a snapshot of the memory it was translated from (BANK.bin, loaded at the load_address in
    BANK.toml). Overlays hold different code at the same address, and a region runs only when all its rows are
    valid. True when the bank has no snapshot or it does not cover the row's bytes (nothing known)."""
    snapshots = {}
    for bank in {row.bank for row in rows}:
        image, settings = package / (bank + '.bin'), package / (bank + '.toml')
        if settings.is_file() and image.is_file():
            load_address = re.search(r'^load_address=(\d+)$', settings.read_text(), re.M)
            if load_address:
                snapshots[bank] = (int(load_address.group(1)), image.read_bytes())

    def compatible(row, bank):
        if bank == row.bank or bank not in snapshots:
            return True
        load_address, image = snapshots[bank]
        start = row.key.data_address - load_address
        end = start + row.key.data_size
        if start < 0 or end > len(image):
            return True
        return fnv(image[start:end]) == row.key.data_hash
    return compatible


def fill_holes(regions, rows, compatible):
    """--fill-holes: add every row that was not chosen, lies strictly inside the address span of a chosen region of
    the same mode, and is compatible with all banks of that region (both ways).

    Spans do not change, so the regions stay disjoint; only holes left by rows of other banks are closed.
    -> (regions, executed instructions added)"""
    taken = {(row.address, row.thumb) for region in regions for row in region}
    spans = sorted((region[0].thumb, region[0].address, region[-1].address, number)
                   for number, region in enumerate(regions))
    starts = [(thumb, first) for thumb, first, _, _ in spans]
    filled = [list(region) for region in regions]
    added = 0
    for row in sorted(rows):
        if (row.address, row.thumb) in taken:
            continue
        nearest = bisect.bisect_right(starts, (row.thumb, row.address)) - 1  # the last region that starts before it
        if nearest < 0:
            continue
        thumb, first, last, number = spans[nearest]
        if thumb != row.thumb or not first < row.address < last:
            continue
        region = filled[number]
        if all(compatible(row, bank) for bank in {other.bank for other in region}) and \
                all(compatible(other, row.bank) for other in region):
            region.append(row)
            region.sort()
            added += row.count
    return filled, added


# ---- writing the new package

def write_code_files(regions, segments, prefix, options):
    """-> (the lines of each file, the statistics for the receipt)"""
    statistics = region_code.new_statistics()
    heading = region_code.file_heading(options)
    files, lines, rows_in_file = [], [], 0
    for index, region in enumerate(regions):
        lines += region_code.write_region(index, region, segments, '%s_%d' % (prefix, index), options, statistics)
        rows_in_file += len(region)
        if rows_in_file >= ROWS_IN_A_FILE or index == len(regions) - 1:
            files.append(heading + lines)
            lines, rows_in_file = [], 0
    return files, statistics


def write_rows_file(regions, prefix):
    """The runtime's table: each instruction, the region that holds it and the function its code was copied from."""
    rows = sorted(((row.address, row.thumb, '%s_%d' % (prefix, index), row.function)
                   for index, region in enumerate(regions) for row in region), key=lambda entry: entry[:2])
    lines = ['/* Derived by tools/prepare_region_blocks.py. */', '#include "runtime_arm.h"']
    lines += ['void %s_%d(void);' % (prefix, index) for index in range(len(regions))]
    lines += ['void %s(void);' % function for function in sorted({function for _, _, _, function in rows})]
    lines += ['const NdsDispatchEntry g_dispatch_%s[] = {' % prefix]
    lines += ['    {0x%08Xu, %du, %s, 0},' % (address, thumb, name) for address, thumb, name, _ in rows]
    lines += ['};', 'const unsigned g_dispatch_%s_len = %du;' % (prefix, len(rows)),
              '/* Per row: the per-instruction function whose code the region copied. */',
              'void (*const g_block_verified_%s[])(void) = {' % prefix]
    return lines + ['    %s,' % function for _, _, _, function in rows] + ['};', '']


def code_receipt(options, statistics):
    """The counters of the options that are on."""
    receipt = {}
    if options.lean:
        receipt['lean'] = {name: statistics[name] for name in ('lean_boundaries', 'full_boundaries')}
    if options.tight:
        receipt['tight'] = {name: statistics[name]
                            for name in ('tight_prologues', 'lean_prologues', 'tight_boundaries')}
    if options.tight2:
        receipt['tight2_calls'] = dict(sorted(statistics['tight2_calls'].items()))
    if options.tight4:
        receipt['tight4_stores'] = dict(sorted(statistics['tight4_stores'].items()))
    if options.cold:
        receipt['cold'] = {name: statistics[name] for name in ('cold_prologues', 'cold_boundaries')}
    if options.flags:
        receipt['flag_calls'] = dict(sorted(statistics['flag_calls'].items()))
    return receipt


def build_cpu(package, cpu, profile, arguments, options, work):
    """CpuRegions of one CPU, or a string saying why there are none."""
    counts = read_counts(arguments.counts, cpu)
    total = sum(counts.values())
    if not total:
        return 'no row counts'
    rows, unmatched, ambiguous = match_rows(package, cpu, profile, counts, work)
    segments = read_segments(package, rows, arguments.fill_holes, work)
    usable = [row for row in rows if row.function in segments]
    regions, covered = choose(form_regions(usable, arguments.gap, arguments.max_rows), arguments.coverage, total)
    filled = 0
    if arguments.fill_holes:
        regions, filled = fill_holes(regions, usable, snapshot_check(package, rows))
        covered += filled
    if not regions:
        return 'no regions chosen'

    prefix = 'regions_cpu%d' % cpu
    files, statistics = write_code_files(regions, segments, prefix, options)
    receipt = dict(counted_instructions=total, covered_instructions=covered, covered_fraction=covered / total,
                   unmatched_instructions=unmatched, ambiguous_instructions=ambiguous,
                   rejected_instructions=executed(rows) - executed(usable),
                   regions=len(regions), rows=sum(len(region) for region in regions),
                   jumps={name: statistics[name] for name in ('direct', 'dispatched')})
    if arguments.fill_holes:
        receipt['filled_instructions'] = filled
    receipt.update(code_receipt(options, statistics))
    return CpuRegions(files, write_rows_file(regions, prefix), receipt)


def copy_package(package, out):
    out.mkdir()
    for file in package.iterdir():
        if file.is_file():
            shutil.copy2(file, out / file.name)


def write_region_files(out, prefix, built):
    """-> the names of the new files of one CPU"""
    names = []
    for number, lines in enumerate(built.files):
        names.append('%s_%02d.c' % (prefix, number))
        (out / names[-1]).write_text('\n'.join(lines) + '\n')
    names.append(prefix + '_rows.c')
    (out / names[-1]).write_text('\n'.join(built.rows_file) + '\n')
    return names


def switch_to_regions(out, built):
    """Write the region files and make the build list and the start-up code of the new package use them.
    -> the names of the new files"""
    profile = (out / 'profile.cmake').read_text()
    for old in ('blocks_cpu0.c', 'blocks_cpu0_rows.c'):
        profile = profile.replace(' "${CMAKE_CURRENT_LIST_DIR}/%s"' % old, '')
    main_code = (out / 'private_main.c').read_text()
    main_code = re.sub(r'p\.blocks\[[01]\]=\(DevBlockBank\)\{[^}]*\};', '', main_code)
    include, bind = '#include "extra_banks.inc"\n', 'private_bind_banks(&p);'
    if main_code.count(include) != 1 or main_code.count(bind) != 1:
        fail('private_main.c layout not recognized')
    all_names = []
    for cpu, regions in sorted(built.items()):
        prefix = 'regions_cpu%d' % cpu
        names = write_region_files(out, prefix, regions)
        sources = re.search(r'set\(dev_cpu%d_extra_sources ([^\n]*)\)' % cpu, profile)
        if not sources:
            fail('profile.cmake lacks dev_cpu%d_extra_sources' % cpu)
        added = ''.join(' "${CMAKE_CURRENT_LIST_DIR}/%s"' % name for name in names)
        profile = profile[:sources.end(1)] + added + profile[sources.end(1):]
        main_code = main_code.replace(
            include, include + 'extern const NdsDispatchEntry g_dispatch_%s[];extern const unsigned g_dispatch_%s_len;'
                               'extern void (*const g_block_verified_%s[])(void);\n' % (prefix, prefix, prefix))
        main_code = main_code.replace(
            bind, bind + 'p.blocks[%d]=(DevBlockBank){g_dispatch_%s,g_block_verified_%s,g_dispatch_%s_len};'
                         % (cpu, prefix, prefix, prefix))
        all_names += names
    (out / 'profile.cmake').write_text(profile)
    (out / 'private_main.c').write_text(main_code)
    return all_names


def write_receipt(package, out, arguments, options, built, reasons, names):
    """region-bank.json, and the same in preparation.json."""
    per_cpu = {str(cpu): regions.receipt for cpu, regions in sorted(built.items())}
    files = {name: hashlib.sha256((out / name).read_bytes()).hexdigest()
             for name in names + ['profile.cmake', 'private_main.c']}
    receipt = dict(tool='tools/prepare_region_blocks.py', source_package=str(package),
                   counts=[str(path) for path in arguments.counts], coverage_target=arguments.coverage,
                   gap=arguments.gap, max_rows=arguments.max_rows,
                   codegen=options.name() + ('+fill' if arguments.fill_holes else ''),
                   cpus=per_cpu, skipped_cpus={str(cpu): reason for cpu, reason in reasons.items()}, files=files)
    # Top-level summary of the first CPU built (ARM9 when present), for older readers.
    receipt.update(per_cpu[str(min(built))])
    preparation = json.loads((out / 'preparation.json').read_text())
    preparation.pop('block_bank', None)
    preparation['region_bank'] = receipt
    (out / 'preparation.json').write_text(json.dumps(preparation, indent=2))
    (out / 'region-bank.json').write_text(json.dumps(receipt, indent=2))
    print(json.dumps({name: receipt[name] for name in receipt if name != 'files'}, indent=1))


# ---- the command line

def parse_arguments(argv):
    """-> (arguments, region_code.CodeOptions)"""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--counts', type=Path, action='append', required=True)
    parser.add_argument('--coverage', type=float, default=0.98)
    parser.add_argument('--gap', type=int, default=64)
    parser.add_argument('--max-rows', type=int, default=256)
    parser.add_argument('--cpus', default='0,1', help='CPUs to build regions for (0 = ARM9, 1 = ARM7)')
    parser.add_argument('--lean', action='store_true',
                        help='inline instruction boundaries (runtime IVALICE_DEV_BLOCKS=lean)')
    parser.add_argument('--tight', action='store_true', help='--lean with one-test prologues and fused tick+continue')
    parser.add_argument('--tight2', action='store_true',
                        help='--tight with the inline RAM path and folded constant timing')
    parser.add_argument('--tight4', action='store_true',
                        help='--tight2 with the inline RAM store for single-store instructions')
    parser.add_argument('--cold', action='store_true',
                        help='with --tight*: the slow prologue/boundary branches as out-of-line calls')
    parser.add_argument('--flags', action='store_true',
                        help='with --tight*: the flag updaters inline (the header functions the runtime uses)')
    parser.add_argument('--fill-holes', action='store_true',
                        help='add rows of other banks that lie inside a chosen region span '
                             '(regions otherwise unchanged)')
    parser.add_argument('--jobs', type=int, default=1, help='processes that read the bank files at the same time')
    arguments = parser.parse_args(argv)
    tight2 = arguments.tight2 or arguments.tight4
    tight = arguments.tight or tight2
    if (arguments.cold or arguments.flags) and not tight:
        fail('--cold and --flags need --tight, --tight2 or --tight4')
    return arguments, region_code.CodeOptions(lean=arguments.lean or tight, tight=tight, tight2=tight2,
                                              tight4=arguments.tight4, cold=arguments.cold, flags=arguments.flags)


def check_folders(package, out):
    if not (package / 'preparation.json').is_file() or not (package / 'profile.cmake').is_file():
        fail('source package lacks preparation.json/profile.cmake')
    if out.exists():
        fail('output package already exists: ' + str(out))
    if out.parent != package.parent:
        fail('derived package must sit next to the source package')


def main(argv=None):
    arguments, options = parse_arguments(argv)
    package, out = arguments.package.resolve(), arguments.out.resolve()
    check_folders(package, out)

    profile = (package / 'profile.cmake').read_text()
    built, reasons = {}, {}
    with SideBySide(arguments.jobs) as work:
        for cpu in [int(number) for number in arguments.cpus.split(',')]:
            result = build_cpu(package, cpu, profile, arguments, options, work)
            if isinstance(result, str):
                reasons[cpu] = result
            else:
                built[cpu] = result
    if not built:
        fail('no regions chosen: ' + '; '.join('cpu%d: %s' % item for item in reasons.items()))

    copy_package(package, out)
    names = switch_to_regions(out, built)
    write_receipt(package, out, arguments, options, built, reasons, names)


if __name__ == '__main__':
    main()
