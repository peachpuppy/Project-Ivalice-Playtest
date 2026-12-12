"""Build the native game from your own cartridge dump (docs/PLAYTESTING.md).

usage: build_from_rom.py --rom PATH --ndsrecomp PATH [--out DIR] [--recipe DIR]
                         [--translator EXE] [--no-build] [--jobs N]

Steps, each checked before the next:
1. the ROM is the supported FFTA2 USA dump (size and sha256);
2. the ndsrecomp checkout is the pinned commit (source check, not a binary hash);
3. every package input is regenerated from the ROM, the translator and the recipe,
   and each file's sha256 is compared with the recipe manifest;
4. the region blocks are stitched with tools/prepare_region_blocks.py and checked;
   the 172 MB ARM9 body is then cut into equal parts (tools/split_cpu0_body.py) so it
   compiles in parallel, and each part is checked;
5. the executable is compiled with tools/build_private_dev_boot.py (Release,
   software 3D, runtime IPO), from this checkout as it is.

Nothing is downloaded and the ROM is only read. Output goes to --out (default
./ivalice-build next to this checkout's parent), never into the repository.
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
import tester_recipe as R  # noqa: E402

REPO = Path(__file__).resolve().parent.parent
DEFAULT_RECIPE = REPO / 'release' / 'recipe-966'
EXE = 'nds_recompile.exe' if os.name == 'nt' else 'nds_recompile'


def say(*parts):
    print(time.strftime('%H:%M:%S'), *parts, flush=True)


def low_priority():
    if os.name == 'nt':
        return {'creationflags': 0x00004000}  # BELOW_NORMAL_PRIORITY_CLASS
    return {'preexec_fn': lambda: os.nice(5)}


def git(path, *args):
    return subprocess.run(['git', '-C', str(path), *args], capture_output=True, text=True, check=True).stdout.strip()


UPSTREAM_FILES = 'IVALICE_UPSTREAM_FILES.json'


def check_upstream_subset(path):
    """Playtest package: a file subset of the pinned ndsrecomp source, checked by SHA-256 (no git)."""
    record = json.loads((path / UPSTREAM_FILES).read_text(encoding='utf-8'))
    if record.get('commit') != R.NDSRECOMP_COMMIT:
        raise SystemExit('bundled ndsrecomp files are for commit %s; the recipe needs %s'
                         % (record.get('commit'), R.NDSRECOMP_COMMIT))
    for name, want in record['files'].items():
        f = path / name
        if not f.is_file() or hashlib.sha256(f.read_bytes()).hexdigest() != want:
            raise SystemExit('bundled ndsrecomp file missing or changed: ' + name)


def check_ndsrecomp(path):
    """Pinned commit by source. The only tolerated local edit is the documented MSVC shim."""
    if not (path / '.git').exists() and (path / UPSTREAM_FILES).is_file():
        return check_upstream_subset(path)
    try:
        head = git(path, 'rev-parse', 'HEAD')
    except (OSError, subprocess.CalledProcessError):
        raise SystemExit('ndsrecomp at %s is not a git clone; clone %s and check out %s'
                         % (path, R.NDSRECOMP_URL, R.NDSRECOMP_COMMIT))
    if head != R.NDSRECOMP_COMMIT:
        raise SystemExit('ndsrecomp is at %s; the recipe needs commit %s (git checkout %s; '
                         'git submodule update --init --recursive)' % (head, R.NDSRECOMP_COMMIT, R.NDSRECOMP_COMMIT[:7]))
    for line in git(path, 'submodule', 'status', '--recursive').splitlines():
        if line[:1] in ('-', '+', 'U'):
            raise SystemExit('ndsrecomp submodule not at its pinned revision: ' + line.strip()
                             + ' (run git submodule update --init --recursive)')
    dirty = [l for l in git(path, 'status', '--porcelain', '--untracked-files=no', '--ignore-submodules=all').splitlines()]
    if dirty:
        raise SystemExit('ndsrecomp has local source edits; the recipe needs a clean checkout: ' + '; '.join(dirty))


def find_translator(ndsrecomp, explicit):
    if explicit:
        return Path(explicit)
    default = ndsrecomp / 'recompiler' / 'build-ivalice' / EXE
    if default.is_file():
        return default
    found = sorted((ndsrecomp / 'recompiler').glob('build*/' + EXE))
    if found:
        return found[0]
    raise SystemExit('translator %s not found; build it first (docs/PLAYTESTING.md, step 3)' % EXE)


def translate(translator, work, entry, rom_files, patches):
    """Run the pinned translator for one bank in its own folder; return {name: bytes}."""
    bank = entry['bank']
    folder = Path(tempfile.mkdtemp(prefix='tr-', dir=work))
    try:
        config, binary = folder / 'bank.toml', folder / 'bank.bin'
        config.write_bytes(rom_files[entry['config']])
        binary.write_bytes(rom_files[entry['bin']])
        out = folder / 'out'
        out.mkdir()
        result = subprocess.run([str(translator), '--config', str(config), '--bin', str(binary), '--out', str(out),
                                 '--bank', bank, *R.TRANSLATOR_FLAGS], capture_output=True, timeout=600,
                                env=dict(os.environ, **R.TRANSLATOR_ENV), **low_priority())
        if result.returncode:
            raise RuntimeError('translator failed for %s: %s' % (bank, result.stdout[-400:] + result.stderr[-400:]))
        made = {}
        entries = None
        for name, rule in entry['files'].items():
            data = (out / name).read_bytes().replace(b'\r\n', b'\n')
            if rule.get('restrict'):
                if entries is None:
                    entries = R.toml_entries(rom_files[entry['config']].decode('utf-8'))
                text, _ = restrict_dispatch(data.decode('utf-8'), bank, entries)
                data = text.encode('utf-8')
            if rule.get('patch'):
                data = R.apply_line_patch(data, json.loads(patches[rule['patch']]))
            made[name] = R.apply_newlines(data, rule['newline'])
        return made
    finally:
        shutil.rmtree(folder, ignore_errors=True)


def restrict_dispatch(source, bank, entries):
    from extend_private_dev_boot import restrict_dispatch as restrict
    keyed = {(address, mode) for address, mode in entries}
    return restrict(source, bank, keyed)


def checked_write(path, data, entry, values, name):
    if entry.get('template_sha256'):
        got = R.sha256(R.scrub(data, values))
        want = entry['template_sha256']
        if R.template_matches(data, values, want):
            got = want  # Linux: one spelling per path, token form chosen by the exact hash
    else:
        got, want = R.sha256(data), entry['sha256']
    if got != want:
        raise SystemExit('MISMATCH %s: regenerated sha256 %s, recipe expects %s. Stopping; nothing will be built.'
                         % (name, got, want))
    path.write_bytes(data)


def regenerate(recipe, rom, ndsrecomp, translator, out, jobs):
    manifest = R.load_manifest(recipe)
    stored = R.read_tar((recipe / manifest['archive']).read_bytes())
    if R.sha256((recipe / manifest['archive']).read_bytes()) != manifest['archive_sha256']:
        raise SystemExit('recipe archive differs from its manifest')
    header = R.verify_rom(rom)
    say('ROM verified (FFTA2 USA, sha256 ok)')
    devboot = out / 'DevBoot'
    pre, final = devboot / manifest['pre_package'], devboot / manifest['package']
    for folder in (pre, final):
        if folder.exists():
            raise SystemExit('output already exists: %s (choose a new --out or delete it)' % folder)
    devboot.mkdir(parents=True, exist_ok=True)
    roms = out / 'ROMs'
    roms.mkdir(exist_ok=True)
    rom_copy = roms / 'FFTA2_USA.nds'
    if not rom_copy.exists():
        try:
            os.link(rom, rom_copy)
        except OSError:
            shutil.copyfile(rom, rom_copy)
    R.verify_rom(rom_copy)
    values = {'@IVALICE_PRIVATE@': out.resolve(), '@IVALICE_NDSRECOMP@': ndsrecomp.resolve(),
              '@IVALICE_HOME@': (out / 'home').resolve()}
    pre.mkdir()
    files = manifest['files']
    made = {}
    with rom_copy.open('rb') as f:
        for name, entry in files.items():
            kind = entry['kind']
            if kind == 'rom':
                f.seek(entry['offset'])
                made[name] = f.read(entry['length'])
            elif kind == 'card_boot':
                made[name] = R.card_boot(header, R.ROM_SIZE)
            elif kind == 'text':
                made[name] = R.unscrub(stored[name], values)
            elif kind != 'translate' and kind != 'render':
                raise SystemExit('unknown recipe file kind %s for %s' % (kind, name))
    for name, entry in files.items():
        if entry['kind'] == 'render':
            made[name] = R.apply_newlines(R.render_inc(entry['array'], made[entry['source']], entry['style']),
                                          entry['newline'])
    for name, data in made.items():
        checked_write(pre / name, data, files[name], values, name)
    say('wrote %d ROM-derived and recipe files' % len(made))
    banks = manifest['banks']
    work = out / 'tmp-translate'
    work.mkdir(exist_ok=True)
    done = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = {pool.submit(translate, translator, work, entry, made, stored): entry for entry in banks}
        for future in concurrent.futures.as_completed(futures):
            for name, data in future.result().items():
                checked_write(pre / name, data, files[name], values, name)
            done += 1
            if done % 50 == 0 or done == len(banks):
                say('translated %d/%d banks' % (done, len(banks)))
    shutil.rmtree(work, ignore_errors=True)
    stitch = manifest['stitch']
    command = [sys.executable, '-B', str(REPO / 'tools' / 'prepare_region_blocks.py'), '--package', str(pre),
               '--out', str(final)]
    for counts in stitch['counts']:
        command += ['--counts', str(pre / counts)]
    command += stitch['options']
    say('stitching region blocks')
    result = subprocess.run(command, capture_output=True, text=True, **low_priority())
    if result.returncode:
        raise SystemExit('region stitcher failed:\n' + result.stdout[-2000:] + result.stderr[-2000:])
    present = {p.name for p in final.iterdir() if p.is_file()}
    notes = crlf_files = 0
    for name, entry in manifest['stitched'].items():
        if name not in present:
            raise SystemExit('stitcher did not write ' + name)
        data = (final / name).read_bytes()
        got = R.sha256(R.scrub(data, values)) if entry.get('template_sha256') else R.sha256(data)
        want = entry.get('template_sha256') or entry['sha256']
        if got != want and os.name != 'nt' and b'\r' not in data:
            # The stitcher writes text files with the platform's line ends; the recipe records the Windows
            # (CRLF) bytes. Give the file the Windows line ends so the package is byte-identical, then check.
            crlf = R.apply_newlines(data, 'crlf')
            ok = (R.template_matches(crlf, values, want) if entry.get('template_sha256')
                  else R.sha256(crlf) == want)
            if ok:
                (final / name).write_bytes(crlf)
                data, got, crlf_files = crlf, want, crlf_files + 1
        if got != want and entry.get('template_sha256') and R.template_matches(data, values, want):
            got = want  # Linux: one spelling per path, token form chosen by the exact hash
        if got != want:
            if entry.get('metadata'):
                say('note: %s (metadata, not compiled) differs from the reference: %s' % (name, got))
                notes += 1
                continue
            raise SystemExit('MISMATCH %s after stitching: %s, recipe expects %s' % (name, got, want))
    if crlf_files:
        say('%d stitched text file(s) given Windows line ends (CRLF) to match the recipe bytes' % crlf_files)
    say('all %d compiled package files match the recipe; %d metadata note(s)'
        % (len(files) + len(manifest['stitched']) - notes, notes))
    split = manifest.get('split')
    if split:
        split_body(final, split)
    return devboot, final


def split_body(final, split):
    """Cut the 172 MB ARM9 body into equal parts so they compile in parallel (tools/split_cpu0_body.py).

    The parts are the same functions, byte for byte; each part's sha256 is checked against the recipe."""
    import split_cpu0_body as S
    if split.get('bank') != S.BANK:
        raise SystemExit('recipe split section names an unknown bank: %s' % split.get('bank'))
    hashes = S.write_parts(final, split['parts'])
    for name, want in split['files'].items():
        if hashes.get(name) != want['sha256']:
            raise SystemExit('MISMATCH %s after splitting: %s, recipe expects %s' % (name, hashes.get(name), want['sha256']))
    if set(hashes) != set(split['files']):
        raise SystemExit('split parts differ from the recipe list')
    say('split %s into %d parts; all match the recipe' % (S.BODY, len(hashes)))


def compile_package(devboot, final, ndsrecomp):
    command = [sys.executable, '-B', str(REPO / 'tools' / 'build_private_dev_boot.py'), '--package', str(final),
               '--private-root', str(devboot), '--source', str(ndsrecomp), '--configuration', 'Release',
               '--software-3d', '--runtime-ipo', '--label', 'native-build-01']
    if os.name != 'nt':
        # Linux/SteamOS: the game window, sound and gamepads come from SDL2 (runtime/dev_window_sdl.cpp).
        # Without it the game builds but can only run headless. SDL2 development files must be installed.
        command.append('--sdl-window')
    say('compiling (this takes a while)')
    result = subprocess.run(command, **low_priority())
    if result.returncode:
        raise SystemExit('compile failed; see %s' % (final / 'native-build-01' / 'build.log'))
    exe = final / 'native-build-01' / ('ivalice_dev_boot.exe' if os.name == 'nt' else 'ivalice_dev_boot')
    say('built', exe)
    return exe


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--rom', type=Path, required=True)
    ap.add_argument('--ndsrecomp', type=Path, required=True)
    ap.add_argument('--out', type=Path, default=REPO.parent / 'ivalice-build')
    ap.add_argument('--recipe', type=Path, default=DEFAULT_RECIPE)
    ap.add_argument('--translator', type=Path)
    ap.add_argument('--no-build', action='store_true', help='regenerate and check the package only')
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('--portable-toolchain', type=Path,
                    help='compile with this llvm-mingw folder (tools/build_game_portable.py) instead of CMake/MSVC')
    a = ap.parse_args(argv)
    out = a.out.resolve()
    if out == REPO or REPO in out.parents:
        raise SystemExit('--out must be outside the repository (game-derived files never go into git)')
    started = time.time()
    ndsrecomp = a.ndsrecomp.resolve()
    check_ndsrecomp(ndsrecomp)
    translator = find_translator(ndsrecomp, a.translator)
    say('ndsrecomp checkout ok; translator', translator)
    devboot, final = regenerate(a.recipe.resolve(), a.rom.resolve(), ndsrecomp, translator, out, max(1, a.jobs))
    say('package ready in %.0f s: %s' % (time.time() - started, final))
    if a.no_build:
        return
    if a.portable_toolchain:
        command = [sys.executable, '-B', str(REPO / 'tools' / 'build_game_portable.py'), '--package', str(final),
                   '--upstream', str(ndsrecomp), '--toolchain', str(a.portable_toolchain.resolve()),
                   '--build', str(out / 'portable-build'), '--jobs', str(max(1, a.jobs))]
        result = subprocess.run(command, **low_priority())
        if result.returncode:
            raise SystemExit('portable compile failed (exit %d)' % result.returncode)
    else:
        compile_package(devboot, final, ndsrecomp)
    # Widescreen panels: names the game does not keep in memory (the battle laws), read from this cartridge dump
    # into a private file beside the game (tools/make_widescreen_assets.py). Optional: without it the viewer keeps
    # its previous panels, so a failure here never fails the build.
    assets = subprocess.run([sys.executable, '-B', str(REPO / 'tools' / 'make_widescreen_assets.py'), '--rom',
                             str(a.rom.resolve()), '--out', str(final / 'wide-assets.ivwa')], **low_priority())
    say('widescreen assets', 'written' if assets.returncode == 0 else 'skipped (exit %d)' % assets.returncode)
    catalog = subprocess.run([sys.executable, '-B', str(REPO / 'tools' / 'make_clan_quest_catalog.py'), '--rom',
                              str(a.rom.resolve()), '--out', str(final / 'clan-quests.bin')], **low_priority())
    say('Clan quest previews', 'written' if catalog.returncode == 0 else 'skipped')
    say('total %.0f s' % (time.time() - started))


if __name__ == '__main__':
    main()
