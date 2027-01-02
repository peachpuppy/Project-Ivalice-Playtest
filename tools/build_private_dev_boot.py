"""Incrementally compile a prepared private native profile; never execute it.

Only this helper's marked private workspace is updated. Prepared inputs remain
untouched. CMake/compiler dependency tracking rebuilds changed source, headers
and options; no hand-picked old objects or compiler outputs are substituted.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

from retain_private_dev_boot import activity
from native_bank_observation import OBSERVATION_MIGRATION, observe_bank
from prepare_dev_audio_source import mixer_identity
from prepare_dev_video_source import video_identity
from prepare_dev_soft3d_source import soft3d_identity
from private_dev_build_inputs import verify_build_inputs
from private_dev_cpu0_shards import stage_shards, validate_count, verify_selection
from private_dev_host_compat import REPORTER_MIGRATION, migrate_success_reporter

from private_dev_rom_binding import ROM_PATH_MIGRATION, migrate_rom_binding, verify_rom_source
import ivalice_paths

MARKER = b'Project Ivalice managed incremental native build v1\n'


def build_environment():
    # Scope this to our children; never change user/global build settings.
    env = os.environ.copy()
    if os.name == 'nt':
        env['MSBUILDDISABLENODEREUSE'] = '1'
    return env


def digest(data):
    return hashlib.sha256(data).hexdigest()


def source_configuration_changed(build, repo):
    """Refresh only a recognized build's configuration when its source moved."""
    cache = build / 'CMakeCache.txt'
    if not cache.is_file():
        return False
    prefix = 'CMAKE_HOME_DIRECTORY:INTERNAL='
    sources = [line[len(prefix):] for line in cache.read_text(encoding='utf-8').splitlines()
               if line.startswith(prefix)]
    if len(sources) != 1 or not sources[0] or not Path(sources[0]).is_absolute():
        raise ValueError('managed CMake cache lacks one absolute source directory')
    return Path(sources[0]).resolve() != repo.resolve()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--private-root', type=Path, default=ivalice_paths.DEVBOOT)
    parser.add_argument('--label', default='native-build-01')
    parser.add_argument('--configuration', choices=('Debug','Release'), default='Debug',
                        help='separate managed workspace per configuration; explicit runtime checks stay enabled')
    parser.add_argument('--cmake', type=Path)
    parser.add_argument('--software-3d', action='store_true', help='opt in to the local GPL3+ graphics device; not a distribution license decision')
    parser.add_argument('--runtime-ipo', action='store_true',
                        help='opt in to link-time optimization of the development executable in Release')
    parser.add_argument('--rom-source', type=Path, help='explicit relocated original cartridge file; verify full identity and adapt compiler mirror only')
    parser.add_argument('--sdl-window', action='store_true', help='build the optional SDL2 display/input/audio backend on Linux; SDL2 development files must already exist')
    parser.add_argument('--observe-native-bank', action='extend', nargs='+', metavar='BANK',
                        help='diagnostic build only: identify first dispatch of each exact bank/version; repeatable')
    parser.add_argument('--cpu0-shards', type=int, default=1, metavar='N',
                        help='compile N stable resident ARM9 body shards (2..32), with exact emission verification; 1 uses the monolith')
    parser.add_argument('--cpu0-parts', type=int, default=0, metavar='N',
                        help='compile authored_cpu0_part_00..N-1.c (tools/split_cpu0_body.py, already in the package) '
                             'instead of the one 172 MB authored_cpu0.c, so the ARM9 body compiles in parallel; 0 = off')
    parser.add_argument('--split-bank', action='append', default=[], metavar='BANK=N',
                        help='compile copy bank BANK as BANK_part_00..N-1.c (tools/split_cpu0_body.py, already in '
                             'the package) instead of BANK.c; repeatable')
    parser.add_argument('--light-rows', action='store_true',
                        help='compile the single instructions with called helpers (tools/prepare_dev_row_header.py)')
    parser.add_argument('--generated-opt', default='', choices=('', '-O0', '-O1', '-O2', '-O3', '-Os', '-Og'),
                        help='optimisation level for the generated guest code only (dev_cpu0/dev_cpu1), GCC/Clang '
                             'Release builds; default: the configuration level')
    parser.add_argument('--workspace', type=Path,
                        help='keep the managed CMake workspace (source mirror + objects) here instead of inside the '
                             'private root, so a later build of a new version reuses every unchanged object')
    parser.add_argument('--jobs', type=int, default=2, metavar='N',
                        help='compiler processes at once (cmake --build --parallel N); default 2')
    args = parser.parse_args()
    if args.cpu0_parts and not 2 <= args.cpu0_parts <= 64:
        parser.error('--cpu0-parts must be 0 (off) or 2..64')
    if args.cpu0_parts and args.cpu0_shards > 1:
        parser.error('--cpu0-parts and --cpu0-shards cannot be combined')
    if args.jobs < 1:
        parser.error('--jobs must be at least 1')
    banks = [entry.partition('=')[0] for entry in args.split_bank]
    if any(not re.fullmatch(r'copy_cpu[01]_[0-9]+=([2-9]|[1-5][0-9]|6[0-4])', entry) for entry in args.split_bank)             or len(set(banks)) != len(banks):
        parser.error('--split-bank must be copy_cpuN_M=2..64, each bank once')
    if args.runtime_ipo and args.configuration != 'Release':
        parser.error('--runtime-ipo requires --configuration Release')
    with activity(args.private_root, 'build'):
        return build(args)


def build(args):
    shard_count = validate_count(getattr(args, 'cpu0_shards', 1))
    root, package = args.private_root.resolve(), args.package.resolve()
    if package.parent != root or not re.fullmatch(r'native-build-[0-9]{2}', args.label):
        raise ValueError('bounded private package and fresh build label required')
    if not (package / 'preparation.json').is_file() or not (package / 'profile.cmake').is_file():
        raise ValueError('existing prepared native package required')
    observed_banks = getattr(args, 'observe_native_bank', None) or []
    if isinstance(observed_banks, str):
        observed_banks = [observed_banks]
    if len(observed_banks) != len(set(observed_banks)):
        raise ValueError('duplicate native bank observation requested')
    preparation_data = (package / 'preparation.json').read_bytes()
    prepared = {f.name: f.read_bytes() for f in package.iterdir()
                if f.is_file() and (f.suffix in ('.c', '.h', '.inc', '.toml', '.bin') or f.name == 'profile.cmake')}
    observations = {}
    if observed_banks:
        manifest = json.loads(preparation_data)
        for bank in observed_banks:
            observations[bank] = observe_bank(prepared, manifest, bank)
    workspace = root / ('incremental-native-01' if args.configuration=='Debug' else 'incremental-native-release-01')
    if getattr(args, 'workspace', None):
        workspace = Path(os.path.abspath(args.workspace))
    marker = workspace / 'MANAGED_BY_IVALICE'
    if workspace.exists():
        if workspace.resolve() != workspace or not marker.is_file() or marker.read_bytes() != MARKER:
            raise ValueError('refusing to update an unrecognized workspace')
    else:
        workspace.mkdir()
        marker.write_bytes(MARKER)
    output = package / args.label
    output.mkdir()  # Fresh record/executable only; never replace a prior build.
    cmake = args.cmake or shutil.which('cmake')
    if not cmake and os.name == 'nt':
        cmake = Path('C:/Program Files/Microsoft Visual Studio/18/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe')
    if not cmake or not Path(cmake).is_file():
        raise ValueError('existing CMake required; nothing is downloaded')
    lock_path = workspace / 'BUILD_IN_PROGRESS'
    with lock_path.open('xb'):
        pass
    try:
        mirror = workspace / 'source'
        build = workspace / 'build'
        if mirror.resolve() != mirror or build.resolve() != build:
            raise ValueError('managed source/build paths must stay inside the workspace')
        mirror.mkdir(exist_ok=True)
        if any((mirror / name).is_symlink() for name in prepared):
            raise ValueError('refusing a symbolic-link source destination')
        # Adapt only the compiler mirror; the prepared package stays immutable.
        compiled = dict(prepared)
        if 'private_main.c' in compiled:
            compiled['private_main.c'] = migrate_success_reporter(compiled['private_main.c'])
        migrations = {name: REPORTER_MIGRATION for name in compiled if compiled[name] != prepared[name]}
        rom_binding = None
        rom_source = getattr(args, 'rom_source', None)
        if rom_source is not None:
            prior = compiled.get('private_main.c', b'')
            compiled['private_main.c'], rom_binding = migrate_rom_binding(
                prior, prepared, json.loads(preparation_data), rom_source)
            if compiled['private_main.c'] != prior:
                previous = migrations.get('private_main.c')
                migrations['private_main.c'] = (previous + '+' if previous else '') + ROM_PATH_MIGRATION
        for bank, (dispatch, _) in observations.items():
            name = bank + '_dispatch.c'
            compiled[name] = dispatch
            migrations[name] = OBSERVATION_MIGRATION
        repo = Path(__file__).resolve().parent.parent
        verify_build_inputs(compiled, mirror, repo, args.source.resolve())
        part_count = getattr(args, 'cpu0_parts', 0) or 0
        if part_count:
            # Same functions as authored_cpu0.c, cut between functions (tools/split_cpu0_body.py);
            # the parts must already be in the package, checked against the recipe by build_from_rom.py.
            import split_cpu0_body
            missing = [name for name in split_cpu0_body.part_names(part_count) if name not in prepared]
            if missing:
                raise ValueError('CPU0 parts missing from the package: ' + ', '.join(missing))
        split_banks = list(getattr(args, 'split_bank', None) or [])
        for entry in split_banks:
            import split_cpu0_body
            bank, count = entry.split('=')
            missing = [name for name in split_cpu0_body.part_names(int(count), bank) if name not in prepared]
            if bank + '.c' not in prepared or missing:
                raise ValueError('copy bank parts missing from the package: ' + (', '.join(missing) or bank + '.c'))
        shard_receipt = None
        if shard_count > 1:
            shard_receipt = stage_shards(package, prepared, mirror, workspace, args.source, shard_count)
        for name, data in compiled.items():
            target = mirror / name
            if not target.exists() or target.read_bytes() != data:
                target.write_bytes(data)
        runtime_ipo = getattr(args, 'runtime_ipo', False)
        configure = [str(cmake), '-S', str(repo), '-B', str(build), '-DBUILD_TESTING=OFF',
                     '-DIVALICE_BUILD_DEV_BOOT=ON', '-DIVALICE_UPSTREAM_SOURCE_DIR=' + str(args.source.resolve()),
                     '-DIVALICE_DEV_BOOT_PROFILE_DIR=' + str(mirror),
                     '-DIVALICE_DEV_BOOT_CPU0_SHARDS:STRING=' + str(shard_count),
                     # Always explicit, so a reused CMake cache never keeps an earlier run's choice.
                     '-DIVALICE_DEV_BOOT_CPU0_PARTS:STRING=' + str(part_count),
                     '-DIVALICE_DEV_BOOT_SPLIT_BANKS:STRING=' + ';'.join(split_banks),
                     '-DIVALICE_DEV_BOOT_LIGHT_ROWS=' + ('ON' if getattr(args, 'light_rows', False) else 'OFF'),
                     '-DIVALICE_DEV_BOOT_GENERATED_OPT:STRING=' + (getattr(args, 'generated_opt', '') or ''),
                     '-DIVALICE_DEV_SOFTWARE_3D=' + ('ON' if args.software_3d else 'OFF'),
                     '-DIVALICE_DEV_RUNTIME_IPO=' + ('ON' if runtime_ipo else 'OFF'),
                     '-DIVALICE_DEV_SDL_WINDOW=' + ('ON' if getattr(args, 'sdl_window', False) else 'OFF')]
        # CMake owns removal/recreation of its cache and configuration files.
        # This stays inside the marked, locked workspace; prepared inputs and
        # retained executables are untouched. Same-source builds stay incremental.
        if source_configuration_changed(build, repo):
            configure.append('--fresh')
        if os.name == 'nt':
            configure += ['-G', 'Visual Studio 18 2026', '-A', 'x64']
        else:
            configure += ['-DCMAKE_BUILD_TYPE='+args.configuration]
        if args.configuration=='Release':
            # Optimize without compiling away any inherited assert checks.
            optimized='/O2 /Ob2 /UNDEBUG' if os.name=='nt' else '-O2 -UNDEBUG'
            configure += ['-DCMAKE_C_FLAGS_RELEASE='+optimized,'-DCMAKE_CXX_FLAGS_RELEASE='+optimized]
        compile_command = [str(cmake), '--build', str(build), '--config', args.configuration, '--target', 'ivalice_dev_boot', '--parallel', str(getattr(args, 'jobs', 2) or 2)]
        for name, command in [('configure.log', configure), ('build.log', compile_command)]:
            if shard_receipt is not None:
                verify_selection(mirror, args.source, shard_receipt)
            with (output / name).open('xb') as log:
                result = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, env=build_environment())
            if result.returncode:
                print('Private native build failed. See ' + name + ' in the build folder.')
                return result.returncode
            if name == 'configure.log':
                audio_backend = mixer_identity(args.source, build)
                video_backend = video_identity(args.source, build)
                soft3d_backend = soft3d_identity(args.source, build) if args.software_3d else None
            elif mixer_identity(args.source, build) != audio_backend:
                raise ValueError('mixer source changed during compilation')
            elif video_identity(args.source, build) != video_backend:
                raise ValueError('2D renderer source changed during compilation')
            elif args.software_3d and soft3d_identity(args.source, build) != soft3d_backend:
                raise ValueError('software 3D renderer source changed during compilation')
        for name, data in prepared.items():
            if (package / name).read_bytes() != data:
                raise ValueError('prepared source changed during compilation')
            if (mirror / name).read_bytes() != compiled[name]:
                raise ValueError('compiler source changed during compilation')
        if (package / 'preparation.json').read_bytes() != preparation_data:
            raise ValueError('preparation metadata changed during compilation')
        if rom_binding is not None:
            verified = verify_rom_source(prepared, json.loads(preparation_data), rom_source)
            if any(rom_binding[key] != value for key, value in verified.items()):
                raise ValueError('relocated cartridge binding changed during compilation')
        if shard_receipt is not None:
            verify_selection(mirror, args.source, shard_receipt)
        executable = build / (args.configuration+'/ivalice_dev_boot.exe' if os.name == 'nt' else 'ivalice_dev_boot')
        snapshot = output / executable.name
        shutil.copy2(executable, snapshot)
        # Linux: the launcher's message window stands beside the game (tools/linux_launcher.py).
        message = build / 'ivalice_message'
        if getattr(args, 'sdl_window', False) and message.is_file():
            shutil.copy2(message, output / message.name)
        prepared_hashes = {name: digest(data) for name, data in sorted(prepared.items())}
        source_hashes = dict(prepared_hashes)
        for name in migrations:source_hashes[name] = digest(compiled[name])
        if shard_receipt is not None:
            source_hashes.update(shard_receipt['body_sha256'])
        record = {'status': 'COMPILED_NOT_RUN', 'package': str(package), 'managed_workspace': str(workspace),
                  'configuration': args.configuration,
                  'runtime_ipo': runtime_ipo,
                  'audio_backend': audio_backend,
                  'video_backend': video_backend,
                  'source_sha256': source_hashes,
                  'prepared_source_sha256': prepared_hashes,
                  'source_migrations': migrations,
                  'preparation_sha256': digest(preparation_data),
                  'executable_sha256': digest(snapshot.read_bytes()), 'configure': configure, 'build': compile_command}
        if len(observations) == 1:
            record['native_bank_observation'] = next(iter(observations.values()))[1]
        elif observations:
            record['native_bank_observations'] = {bank: details for bank, (_, details) in observations.items()}
        if rom_binding is not None:record['rom_source_binding'] = rom_binding
        if soft3d_backend is not None:
            record['soft3d_backend'] = soft3d_backend
        if shard_receipt is not None:record['cpu0_shards'] = shard_receipt
        if part_count:record['cpu0_parts'] = part_count
        if split_banks:record['split_banks'] = split_banks
        if getattr(args, 'light_rows', False):record['light_rows'] = True
        if getattr(args, 'generated_opt', ''):record['generated_opt'] = args.generated_opt
        (output / 'build.json').write_text(json.dumps(record, indent=2))
        print('Private native profile compiled with standard dependency tracking; %d source/data files verified, %d compatibility edits recorded. NOT RUN.' % (len(source_hashes), len(migrations)))
        return 0
    finally:
        lock_path.unlink()


if __name__ == '__main__':
    sys.exit(main())
