"""Compile the game on a player's PC with the portable clang/MinGW compiler (no Visual Studio, CMake or Ninja).

Who calls it: tools/build_from_rom.py, as the last long step of the Windows Setup. Only Python's standard library is
used, because the Python inside the Windows package has nothing else.

What goes in
    --package    the folder build_from_rom.py wrote: C files made from the player's own game. They stay on this PC.
    --upstream   the ndsrecomp source folder (only the files named in the plan are read)
    --toolchain  the llvm-mingw folder (contains bin/clang.exe)
    --plan       every compiler and linker step as a list, release/build-plan-966.json unless another is named.
                 tools/export_build_plan.py writes it from the developers' CMake build.
    --jobs       how many compilers run at once
What comes out
    --build      a scratch folder for the object files. When it is still there next time, files whose command,
                 source and headers did not change are not compiled again.
    PACKAGE/native-build-01/    the finished game and build-portable.json, a receipt with its SHA-256

A first install publishes the game and its receipt together. Over an existing game they are two renames: if
the build is interrupted between them, run it again before trusting the receipt.
"""
import argparse
import concurrent.futures
import contextlib
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import sys
import time
import uuid

sys.path.insert(0, str(Path(__file__).resolve().parent))
from full_speed import run_at_full_speed  # noqa: E402
from python_command import python_command  # noqa: E402
from small_file_groups import group_small_files, members, write_groups  # noqa: E402

REPO = Path(__file__).resolve().parent.parent
DEFAULT_PLAN = REPO / 'release' / 'build-plan-966.json'
WINDOWS_VIEWER = '{repo}/runtime/dev_window_win32.cpp'
VIEWER_POSITION = 100  # Keep the hundred largest sources first.
RENAME_SECONDS = 30  # How long to wait for an antivirus program to let go of the new game program.


def compile_effort(source, size):
    """A file's size, in bytes of ordinary generated code that take about as long to compile.

    Measured on a 24-thread PC: 648 KB of generated code a second, 125 KB of the joined regions (long functions),
    6 KB of our C++ (which reads large system headers). Counted by size alone, the window's C++ file started last
    and the other threads waited for it."""
    if source.endswith('.cpp'):
        return 100 * size
    return 5 * size if '/regions_cpu' in source else size


def compile_order(sources, size, platform, workers):
    """Return a separate submission queue, largest sources first."""
    jobs = sorted(sources, key=size, reverse=True)
    # Only the 16-worker Windows queue showed the viewer finishing well after the other jobs.
    if platform != 'nt' or workers != 16 or len(jobs) <= VIEWER_POSITION + 1:
        return jobs
    for index, job in enumerate(jobs):
        if job['src'] == WINDOWS_VIEWER:
            if index > VIEWER_POSITION:
                jobs.insert(VIEWER_POSITION, jobs.pop(index))
            break
    return jobs


def say(*parts):
    print(time.strftime('%H:%M:%S'), *parts, flush=True)


ENV = dict(os.environ)


def without_launcher(argv):
    """The same command for the compiler itself.

    clang.exe and clang++.exe of the portable toolchain are small programs that only start clang-NN.exe beside them.
    The wish for full speed has to reach the program that does the work (see full_speed.py)."""
    launcher = Path(argv[0])
    if launcher.name not in ('clang.exe', 'clang++.exe'):
        return argv
    compilers = [path for path in launcher.parent.glob('clang-*.exe') if path.stem[len('clang-'):].isdigit()]
    if len(compilers) != 1:
        return argv
    language = ['--driver-mode=g++'] if launcher.name == 'clang++.exe' else []
    return [str(compilers[0])] + language + argv[1:]


def run(argv, cwd=None):
    return run_at_full_speed(without_launcher(argv), cwd=cwd, encoding='utf-8', errors='replace', env=ENV)


def dependencies(text):
    """The files named after the first colon-space of a compiler dependency file (-MMD -MF)."""
    text = text.replace('\\\r\n', ' ').replace('\\\n', ' ')
    text = text.split(': ', 1)[1] if ': ' in text else ''
    names, name, position = [], '', 0
    while position < len(text):
        character, following = text[position], text[position + 1:position + 2]
        if character == '\\' and following in (' ', '#'):  # an escaped space or hash belongs to the name
            name += following
            position += 1
        elif character == '$' and following == '$':
            name += '$'
            position += 1
        elif character in ' \t\r\n':  # Unicode spaces are literal characters in a makefile path.
            if name:
                names.append(name)
            name = ''
            if character == '\n':
                break
        else:
            name += character
        position += 1
    return names + ([name] if name else [])


def file_hash(path, known):
    """SHA-256 of a file, read once per build; None when it is missing."""
    if path not in known:
        try:
            known[path] = hashlib.sha256(Path(path).read_bytes()).hexdigest()
        except OSError:
            known[path] = None
    return known[path]


def is_current(stamp, out, key, generated, known):
    """Can this object file be kept? Its command, its source and every header it included must be the same.
    Stamps written before headers were recorded hold the key alone. They are trusted only for the
    generated game code, which includes no header of this repository."""
    if not (out.is_file() and stamp.is_file()):
        return False
    text = stamp.read_text(encoding='utf-8')
    if text == key:
        return generated
    try:
        old = json.loads(text)
        files = old['files']
        if old['key'] != key or not files:
            return False
        # A missing or unreadable dependency has no digest. Two failed reads are not a match.
        return all(value is not None and file_hash(name, known) == value for name, value in files.items())
    except (ValueError, KeyError, TypeError, AttributeError):
        return False


def check_wide_columns(plan):
    """The 16:9 pages of this source read the DS's true columns. They need the staged geometry engine
    (tools/prepare_dev_soft3d_source.py); on the upstream one they would read one column off."""
    names = [job['src'] for job in plan['compile'] if job['src'].endswith('/GPU3D.cpp')]
    if (REPO / 'runtime' / 'dev_wide_clip.hpp').is_file() and any(name.startswith('{upstream}') for name in names):
        raise SystemExit('The build plan is older than the source: it compiles the upstream GPU3D.cpp, but '
                         'runtime/dev_wide_clip.hpp needs the staged one. Take tools/ and release/ from the '
                         'same version as runtime/.')


def player_hash(path):
    digest = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(block)
    return digest.hexdigest()


def existing_output(folder):
    """Reject links and Windows junctions before writing into an existing output directory."""
    try:
        info = folder.lstat()
    except FileNotFoundError:
        return False
    if not stat.S_ISDIR(info.st_mode) or getattr(info, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
        raise SystemExit('Expected a direct output directory at ' + str(folder))
    return True


@contextlib.contextmanager
def staging_folder(parent):
    """A scratch folder with the same permissions as its parent.

    Folders from tempfile are private, and on Windows the finished game would stay private too: a player who ran Setup
    as administrator could then not start the game without being administrator.
    """
    folder = parent / ('.install-' + uuid.uuid4().hex)
    folder.mkdir()
    try:
        yield folder
    finally:
        shutil.rmtree(folder, ignore_errors=True)


def rename_when_free(source, target, seconds=RENAME_SECONDS):
    """Rename a folder that was written a moment ago.

    Windows refuses to rename a folder while any program has a file in it open, and antivirus programs open
    every new program to look at it. That takes a moment, so ask again instead of failing the whole Setup.
    """
    deadline = time.monotonic() + seconds
    while True:
        try:
            source.rename(target)
            return
        except PermissionError:
            if os.name != 'nt' or time.monotonic() >= deadline:
                raise
        time.sleep(0.2)


def install_player(exe, final, record, rebuilding):
    """Never let the launcher see a partial executable, even if the disk fills during the copy."""
    # Stage next to the destination so publishing is a rename, not another copy.
    with staging_folder(final.parent) as scratch:
        staged = scratch / 'ready'
        staged.mkdir()
        player = staged / exe.name
        receipt = staged / 'build-portable.json'
        shutil.copy2(exe, player)
        if player_hash(player) != record['executable_sha256']:
            raise OSError('The copied game program differs from the linked file.')
        receipt.write_text(json.dumps(record, indent=1) + '\n', encoding='utf-8')
        if existing_output(final) != rebuilding:
            raise SystemExit('The player output folder changed during the build. Check the folder before retrying.')
        if not rebuilding:
            rename_when_free(staged, final)  # Normal Setup publishes both files together.
        else:
            # A direct developer rebuild can already have a working player here.
            player.replace(final / player.name)
            try:
                receipt.replace(final / receipt.name)
            except OSError as exc:
                raise SystemExit('The rebuilt player was installed, but build-portable.json could not be '
                                 'updated. Rerun the build before relying on the receipt: ' + str(exc)) from exc


class Folders:
    """The folders of one build. The plan names them {repo}, {package}, {upstream}, {toolchain} and {build}."""

    def __init__(self, package, upstream, toolchain, build):
        self.package = package.resolve()
        self.build = build.resolve()
        self.places = {'repo': REPO, 'package': self.package, 'upstream': upstream.resolve(),
                       'toolchain': toolchain.resolve(), 'build': self.build}

    def fill(self, text):
        """The plan's text with the real folders in it."""
        for name, folder in self.places.items():
            text = text.replace('{' + name + '}', str(folder).replace('\\', '/'))
        return text

    def fill_all(self, texts):
        return [self.fill(text) for text in texts]

    def path(self, text):
        return Path(self.fill(text))

    def program(self, name):
        return self.fill('{toolchain}/bin/' + name + ('.exe' if os.name == 'nt' else ''))


def read_plan(path):
    """-> (the plan, the SHA-256 of its file)"""
    plan_bytes = path.read_bytes()
    plan = json.loads(plan_bytes.decode('utf-8'))
    if plan.get('format') != 1:
        raise SystemExit('unsupported build plan format')
    check_wide_columns(plan)
    return plan, hashlib.sha256(plan_bytes).hexdigest()


def prepare_build_folder(build):
    """The compiler and the linker need a writable folder of their own for temporary files."""
    build.mkdir(parents=True, exist_ok=True)
    temp = build / 'tmp'
    temp.mkdir(exist_ok=True)
    ENV.update(TMP=str(temp), TEMP=str(temp))


def stage_sources(steps, folders):
    """Write our edited copies of the renderer and sound sources into the build folder."""
    say('staging renderer and sound sources')
    for script, *arguments in steps:
        result = run(python_command(folders.fill('{repo}/' + script), *folders.fill_all(arguments)))
        if result.returncode:
            raise SystemExit('staging failed: %s\n%s%s' % (script, result.stdout[-2000:], result.stderr[-2000:]))


class Compiler:
    """Compiles the plan's files one at a time and remembers, in a stamp for each object file, what it was made of.

    Several threads call compile() at once. Each works on files of its own; only the hashes in `known` are shared."""

    def __init__(self, folders):
        self.folders = folders
        self.stamps = folders.build / 'stamps'
        self.stamps.mkdir(exist_ok=True)
        self.known = {}

    def compile(self, job):
        """-> the compiler's messages when it failed, or None"""
        command = self.folders.fill_all(job['argv'])
        object_file = self.folders.path(job['out'])
        source = self.folders.path(job['src'])
        key = hashlib.sha256(json.dumps(command).encode() + source.read_bytes()).hexdigest()
        stamp = self.stamps / (hashlib.sha256(job['out'].encode()).hexdigest()[:24] + '.txt')
        generated = not any('{repo}' in argument for argument in job['argv'])
        if is_current(stamp, object_file, key, generated, self.known):
            return None

        object_file.parent.mkdir(parents=True, exist_ok=True)
        stamp.unlink(missing_ok=True)
        header_list = stamp.with_suffix('.d')
        result = run(command + ['-MMD', '-MF', str(header_list)])  # the compiler lists the headers it read
        if result.returncode:
            return '%s\n%s%s' % (job['src'], result.stdout[-3000:], result.stderr[-3000:])
        names = dependencies(header_list.read_text(encoding='utf-8'))
        files = {name: file_hash(name, self.known) for name in names}
        stamp.write_text(json.dumps({'key': key, 'files': files}), encoding='utf-8')
        header_list.unlink()
        return None


def compile_all(planned, folders, workers):
    """Compile every file of the plan, several at once, and say how far it is."""
    # Biggest sources first: one generated file alone takes minutes, and starting it last left
    # every other thread idle at the end. The order does not change any object file.
    write_groups(planned, folders.path)

    def size(job):
        return sum(compile_effort(name, folders.path(name).stat().st_size) for name in members(job))
    jobs = compile_order(planned, size, os.name, workers)
    compiler = Compiler(folders)
    say('compiling %d files with %d jobs (this is the long part)' % (len(jobs), workers))

    # Progress is reported as files finish, with a share weighted by the expected work,
    # so a progress bar moves steadily instead of in jumps.
    sizes = {id(job): size(job) for job in jobs}
    total_bytes, done_bytes = max(1, sum(sizes.values())), 0
    with concurrent.futures.ThreadPoolExecutor(workers) as pool:
        futures = {pool.submit(compiler.compile, job): job for job in jobs}
        for done, future in enumerate(concurrent.futures.as_completed(futures), 1):
            error = future.result()
            done_bytes += sizes[id(futures[future])]
            if error:
                for waiting in futures:
                    waiting.cancel()
                raise SystemExit('compile failed: ' + error)
            if done % 10 == 0 or done == len(jobs):
                say('compiled %d/%d (%d%%)' % (done, len(jobs), 100 * done_bytes // total_bytes))


def make_archives(archives, folders):
    """Bundle object files into the libraries the linker expects."""
    for library in archives:
        out = folders.path(library['out'])
        if out.exists():
            out.unlink()
        add_members = [folders.program('llvm-ar'), 'qc', str(out)] + folders.fill_all(library['members'])
        write_index = [folders.program('llvm-ranlib'), str(out)]
        for command in (add_members, write_index):
            result = run(command)
            if result.returncode:
                raise SystemExit('archive failed: %s\n%s%s' % (out.name, result.stdout, result.stderr))


def windows_details(folders):
    """-> linker arguments that give the program an icon and version details (Properties > Details) and leave out
    the time of linking.

    Antivirus tools more often flag blank, never-seen programs by mistake. These are resources only: the game
    code and its behaviour are unchanged."""
    script = folders.path('{repo}/tools/launcher/ivalice_launcher.rc')
    if os.name != 'nt' or not script.is_file():
        return []
    if not (script.parent / 'ivalice.ico').is_file():  # drawn here; no image file is kept in the repo
        run(python_command(script.parent / 'make_icon.py'))
    resources = folders.build / 'ivalice_game.res'
    result = run([folders.program('windres'), '-DIVALICE_GAME', str(script), '-O', 'coff', '-o', str(resources)],
                 cwd=str(script.parent))
    if result.returncode:
        raise SystemExit('resource step failed:\n' + result.stdout[-3000:] + result.stderr[-3000:])
    return [str(resources), '-Wl,--no-insert-timestamp']


def link_program(link, folders):
    say('linking')
    # The list of object files is too long for a command line. The linker reads this file as UTF-8 in every folder.
    names = ['"%s"' % name if ' ' in name else name for name in folders.fill_all(link['rsp'])]
    (folders.build / 'link.rsp').write_text('\n'.join(names) + '\n', encoding='utf-8')
    command = folders.fill_all(link['argv'])
    command[-2:-2] = windows_details(folders)  # before the last two, "-o PROGRAM"
    result = run(command, cwd=str(folders.build))
    if result.returncode:
        raise SystemExit('link failed:\n' + result.stdout[-3000:] + result.stderr[-3000:])


def parse_arguments(argv):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--upstream', type=Path, required=True)
    parser.add_argument('--toolchain', type=Path, required=True)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--plan', type=Path, default=DEFAULT_PLAN)
    parser.add_argument('--jobs', type=int, default=os.cpu_count() or 2)
    return parser.parse_args(argv)


def main(argv=None):
    options = parse_arguments(argv)
    plan, plan_hash = read_plan(options.plan)
    folders = Folders(options.package, options.upstream, options.toolchain, options.build)
    final = folders.package / 'native-build-01'
    rebuilding = existing_output(final)
    prepare_build_folder(folders.build)
    clang = Path(folders.program('clang'))
    if not clang.is_file():
        raise SystemExit('clang not found in the toolchain folder: ' + str(clang))

    started = time.time()
    stage_sources(plan['stage'], folders)
    plan = group_small_files(plan, lambda source: folders.path(source).stat().st_size)
    compile_all(plan['compile'], folders, options.jobs)
    make_archives(plan['archive'], folders)
    link_program(plan['link'], folders)

    program = folders.build / plan['target']
    record = {'status': 'BUILT_PORTABLE_NOT_RUN', 'toolchain': plan['toolchain'],
              'plan_sha256': plan_hash,
              'executable_sha256': player_hash(program),
              'seconds': round(time.time() - started)}
    install_player(program, final, record, rebuilding)
    say('built', final / plan['target'], 'in', record['seconds'], 's')
    return 0


if __name__ == '__main__':
    sys.exit(main())
