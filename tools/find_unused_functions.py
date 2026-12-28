"""Lists the functions of the game window that nothing calls, and the constants that nothing reads.

How to run it (no private files are needed, only a clang++ and its llvm-cxxfilt):
    python tools/find_unused_functions.py --compiler C:/llvm-mingw/bin/clang++.exe
On Linux add: --source runtime/dev_window_sdl.cpp --option=-I/usr/include/SDL2

The compiler does the searching. It compiles the window twice: once as always, where it leaves out every inline function
that nobody calls, and once with all of them. What is only in the second list has no caller, also when its only caller
has none itself. The list is a question, not an answer: before removing a function, look at the notes behind it.

To prove that a removal changed nothing else:
    before:  python tools/find_unused_functions.py --compiler ... --save before.json
    after:   python tools/find_unused_functions.py --compiler ... --compare before.json
This names every function that is gone, new or no longer the same machine code.
"""
import argparse
import collections
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
ALWAYS = ['-std=c++20', '-O0', '-w', '-gline-tables-only', '-S']
SOURCE_ENDINGS = ('.hpp', '.cpp', '.h', '.c', '.inc')

FUNCTION_START = re.compile(r'^"?([^\s"]+)"?:\s+(?:#|//) @')
FUNCTION_END = re.compile(r'(?:#|//) -- End function')
DATA_LABEL = re.compile(r'^\.L(?:\.str|constinit|__const)[\w.$]*:')
PRIVATE_LABEL = re.compile(r'^(\.L[\w.$]+):')
FILE_LINE = re.compile(r'^\s*\.file\s+(\d+)\s+"((?:[^"\\]|\\.)*)"(?:\s+"((?:[^"\\]|\\.)*)")?')
PLACE_LINE = re.compile(r'^\s*\.loc\s+(\d+)\s+(\d+)')
# Names that the compiler numbers through: the number changes when another function goes.
NUMBERED = re.compile(r'(\.L[A-Za-z_]+?|GCC_except_table|\$_|,unique,)\d+')


def without_comments(text):
    """The source text without comments and strings; the line numbers stay."""
    def only_line_ends(match):
        return ' ' + '\n' * match[0].count('\n')
    pattern = r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"'
    return re.sub(pattern, only_line_ends, text, flags=re.S)


def read_assembly(lines):
    """{name: (machine code as text, file, line)} of each function in the compiler's assembly output."""
    files, data, functions = {}, {}, {}
    name, code, place, label = None, [], None, None
    for line in lines:
        line = line.rstrip()
        start = FUNCTION_START.match(line)
        # Variables and texts look like the start of a function, but they have no end of one.
        if DATA_LABEL.match(line):
            start = name = None
        elif start:
            name = None
        if name is None:
            private = PRIVATE_LABEL.match(line)
            file_line = FILE_LINE.match(line)
            if start:
                name, code, place, label = start[1], [], None, None
            elif file_line:
                files[file_line[1]] = '/'.join(part for part in file_line.group(2, 3) if part).replace('\\\\', '/')
            elif private:
                label = private[1]
                data[label] = ''
            elif label and re.match(r'\s+\.(?:asci[iz]|string|quad|long|short|byte|zero|p2align)', line):
                data[label] += line.split('\t', 1)[-1] + '\n'
            else:
                label = None
            continue
        if FUNCTION_END.search(line):
            functions[name] = (code, *(place or ('', 0)))
            name = None
            continue
        where = PLACE_LINE.match(line)
        if where:
            place = place or (where[1], int(where[2]))
            continue
        file_line = FILE_LINE.match(line)
        if file_line:
            files[file_line[1]] = '/'.join(part for part in file_line.group(2, 3) if part).replace('\\\\', '/')
            continue
        line = re.sub(r'\s+(?:#|//).*$', '', line).strip()
        if line:
            code.append(line)
    return {name: (same_text(code, data), files.get(number, ''), line)
            for name, (code, number, line) in functions.items()}


def same_text(code, data):
    """The code with the texts and numbers it uses in place of their labels, and without numbered names."""
    joined = '\n'.join(code)
    for _ in range(2):  # the second time for the texts that a table names
        joined = re.sub(r'\.L[\w.$]+', lambda match: '{' + data[match[0]] + '}' if data.get(match[0]) else match[0], joined)
    return NUMBERED.sub(r'\1', joined)


def compile_window(compiler, source, options, extra, folder):
    output = Path(folder) / 'window.s'
    command = [compiler, *ALWAYS, *extra, *options, '-I', str(source.parent), str(source), '-o', str(output)]
    result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
    if result.returncode:
        raise SystemExit('The compiler stopped:\n' + result.stderr[:2000])
    with output.open(encoding='utf-8', errors='replace') as lines:
        return read_assembly(lines)


def readable(compiler, names):
    """The names as they are written in the source, by the tool beside the compiler."""
    tool = Path(compiler).with_name('llvm-cxxfilt' + Path(compiler).suffix)
    result = subprocess.run([str(tool)], input='\n'.join(names) + '\n', capture_output=True, text=True, check=True)
    return dict(zip(names, result.stdout.splitlines()))


def short_name(readable_name):
    """viewer_hud::plan(int, int) -> plan"""
    name = re.sub(r'\[abi:\w+\]', '', readable_name)
    name = re.split(r'\((?!anonymous)', name, maxsplit=1)[0]
    while '<' in name and 'operator' not in name:
        shorter = re.sub(r'<[^<>]*>', '', name)
        if shorter == name:
            break
        name = shorter
    return name.split('::')[-1].split(' ')[-1]


def read_sources(folder):
    paths = sorted(path for path in folder.rglob('*') if path.suffix in SOURCE_ENDINGS)
    return {path: without_comments(path.read_text(encoding='utf-8', errors='replace')) for path in paths}


def count_words(sources):
    words = collections.Counter()
    for text in sources.values():
        words.update(re.findall(r'[A-Za-z_]\w*', text))
    return words


def unused_functions(used, all_functions, names, runtime, tests, compiled_files):
    """(place, name, notes) of the project's own functions that only the second list has."""
    by_name = {path.name: path for path in runtime}
    test_words = count_words(tests)
    found = []
    for mangled in all_functions.keys() - used.keys():
        _, file, line = all_functions[mangled]
        path = by_name.get(Path(file).name)
        if not path or 'runtime' not in Path(file).parts:
            continue
        name = short_name(names[mangled])
        source_line = runtime[path].splitlines()[line - 1] if line else ''
        # The compiler writes constructors and the like by itself; they have no line with their name.
        if not re.search(r'\b' + re.escape(name) + r'\b', source_line):
            continue
        notes = []
        if re.search(r'\bconst(?:expr|eval)\b', source_line):
            notes.append('may be used while compiling')
        others = [other.name for other, text in runtime.items()
                  if other.name not in compiled_files and re.search(r'\b' + re.escape(name) + r'\s*\(', text)]
        if others:
            notes.append('the name is also in ' + ', '.join(others))
        if test_words[name]:
            notes.append(f'in tests: {test_words[name]}')
        found.append((f'{path.name}:{line}', names[mangled].split('(')[0].split(' ')[-1], '; '.join(notes)))
    return sorted(set(found))


def unread_constants(runtime, tests):
    """(place, name, notes) of the constants whose name stands only once in all of runtime/."""
    words, test_words = count_words(runtime), count_words(tests)
    found = []
    for path, text in runtime.items():
        for constant in re.finditer(r'\bconstexpr\b[^;(]*?[;(]', text):
            for name in re.finditer(r'[\s,&*]([A-Za-z_]\w*)\s*(?:\[[^\]]*\]\s*)*[={]', constant[0]):
                if words[name[1]] == 1:
                    line = text.count('\n', 0, constant.start() + name.start(1)) + 1
                    note = f'in tests: {test_words[name[1]]}' if test_words[name[1]] else ''
                    found.append((f'{path.name}:{line}', name[1], note))
    return found


def fingerprints(functions):
    return {name: hashlib.sha256(code.encode()).hexdigest() for name, (code, _, _) in functions.items()}


def compare(before, after):
    """Names that are gone, new, and changed."""
    changed = sorted(name for name in before.keys() & after.keys() if before[name] != after[name])
    return sorted(before.keys() - after.keys()), sorted(after.keys() - before.keys()), changed


def print_list(title, rows):
    print(f'\n{title}: {len(rows)}')
    for row in rows:
        print('  ' + '  '.join(part for part in row if part))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--compiler', required=True, help='path of clang++')
    parser.add_argument('--source', type=Path, default=ROOT / 'runtime/dev_window_win32.cpp')
    parser.add_argument('--option', action='append', default=[], help='one more option for the compiler')
    parser.add_argument('--save', type=Path, help='write what the compiler emits to this file, for --compare')
    parser.add_argument('--compare', type=Path, help='a file written by --save')
    arguments = parser.parse_args()
    source = arguments.source.resolve()
    options = ['-DUNICODE', '-D_UNICODE', *arguments.option]
    with tempfile.TemporaryDirectory() as folder:
        used = compile_window(arguments.compiler, source, options, [], folder)
        if arguments.save:
            arguments.save.write_text(json.dumps(fingerprints(used), indent=0), encoding='utf-8')
            print(f'{len(used)} functions written to {arguments.save}')
            return
        if arguments.compare:
            before = json.loads(arguments.compare.read_text(encoding='utf-8'))
            lists = compare(before, fingerprints(used))
            names = readable(arguments.compiler, [name for part in lists for name in part] or ['none'])
            print(f'{len(before)} functions before, {len(used)} now')
            for title, part in zip(('Gone', 'New', 'Changed'), lists):
                print_list(title, [(names[name],) for name in part])
            return
        all_functions = compile_window(arguments.compiler, source, options, ['-femit-all-decls'], folder)
    runtime, tests = read_sources(ROOT / 'runtime'), read_sources(ROOT / 'tests')
    names = readable(arguments.compiler, list(all_functions))
    compiled = {Path(file).name for _, file, _ in all_functions.values()} | {source.name}
    print(f'{len(used)} functions in use, {len(all_functions)} in all')
    print_list('Functions nothing calls', unused_functions(used, all_functions, names, runtime, tests, compiled))
    print_list('Constants nothing reads', unread_constants(runtime, tests))


if __name__ == '__main__':
    main()
