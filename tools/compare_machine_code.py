"""Proves that a change is only about layout or names: the compiler must still make the same machine code.

    python tools/compare_machine_code.py OLD_TREE NEW_TREE FILE... [--compiler clang++] [--objdump llvm-objdump]

OLD_TREE and NEW_TREE are two copies of this repository, one before and one after the change. For the old one, use
`git worktree add ../before COMMIT`. FILE is a source file that uses the changed code, such as
runtime/dev_window_win32.cpp. A header is compared through the files that include it.

Each FILE is compiled in both trees, and the results are compared piece by piece: instructions, constants, and which
piece uses which. Names do not count. Use GCC or Clang and the objdump that belongs to it; Visual Studio writes names in
another way. The exit code is 0 if every file gives the same machine code, and 1 if not.
"""
import argparse
import dataclasses
import pathlib
import re
import subprocess
import sys
import tempfile

COMPILER_OPTIONS = ['-std=c++20', '-O1', '-w', '-ffunction-sections', '-fdata-sections', '-Iruntime']
WINDOWS_10 = '-D_WIN32_WINNT=0x0A00'  # as in CMakeLists.txt; it changes nothing on Linux

# Lists of names and notes for the linker and the debugger. No instruction and no constant is in them.
IGNORED_SECTIONS = re.compile(r'\.(debug|symtab|strtab|shstrtab|rela|group|drectve|comment|note|llvm)')

CONTENTS_HEADING = re.compile(r"^Contents of section (\S*):$")
RELOCATIONS_HEADING = re.compile(r'^RELOCATION RECORDS FOR \[(\S*)\]:$')
CONTENTS_LINE = re.compile(r'^\s*[0-9a-f]+ ((?:[0-9a-f]{2,8} )+)')
CPP_NAME = re.compile(r'_Z[\w$.]+')


@dataclasses.dataclass
class Section:
    """One function or one constant, as the compiler has written it."""
    name: str
    contents: str = ''
    uses: list = dataclasses.field(default_factory=list)  # what it calls or reads, and at which place


def read_sections(dump):
    """The sections in the text of `objdump -s -r`, in the order of the object file."""
    contents = []
    uses = {}
    target = None
    for line in dump.splitlines():
        if heading := CONTENTS_HEADING.match(line):
            target = Section(heading[1])
            contents.append(target)
        elif heading := RELOCATIONS_HEADING.match(line):
            target = uses.setdefault(heading[1], [])
        elif isinstance(target, Section):
            if values := CONTENTS_LINE.match(line):
                target.contents += values[1].replace(' ', '')
        elif target is not None and re.match(r'^[0-9a-f]+\s', line):
            target.append(' '.join(line.split()))
    for section in contents:
        section.uses = uses.get(section.name, [])
    return [section for section in contents if not IGNORED_SECTIONS.match(section.name)]


def without_names(sections):
    """The same sections with a number for each C++ name: 1 for the first one that is mentioned, then 2, and so on."""
    numbers = {}

    def number(name):
        return f'<{numbers.setdefault(name[0], len(numbers) + 1)}>'

    return [Section(CPP_NAME.sub(number, section.name), section.contents,
                    [CPP_NAME.sub(number, use) for use in section.uses])
            for section in sections]


def differences(old, new):
    """Names of the sections, in the new file, that are not the same as in the old one."""
    if len(old) != len(new):
        old_names = {section.name for section in old}
        new_names = {section.name for section in new}
        return ([f'only before: {name}' for name in sorted(old_names - new_names)] +
                [f'only after: {name}' for name in sorted(new_names - old_names)] or
                [f'{len(old)} pieces before, {len(new)} after'])
    pairs = zip(new, without_names(old), without_names(new))
    return [section.name for section, before, after in pairs if before != after]


def compile_and_dump(tree, source, compiler, objdump):
    with tempfile.TemporaryDirectory() as folder:
        program = pathlib.Path(folder) / 'compiled.o'
        compiled = subprocess.run([compiler, *COMPILER_OPTIONS, WINDOWS_10, '-c', source, '-o', str(program)], cwd=tree)
        if compiled.returncode:
            sys.exit(f'{source} does not compile in {tree}')
        dump = subprocess.run([objdump, '-s', '-r', str(program)], check=True, capture_output=True,
                              encoding='utf-8', errors='replace')
    return dump.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('old_tree', type=pathlib.Path)
    parser.add_argument('new_tree', type=pathlib.Path)
    parser.add_argument('files', nargs='+', metavar='FILE')
    parser.add_argument('--compiler', default='clang++')
    parser.add_argument('--objdump', default='llvm-objdump')
    options = parser.parse_args()

    all_same = True
    for source in options.files:
        old, new = (read_sections(compile_and_dump(tree, source, options.compiler, options.objdump))
                    for tree in (options.old_tree, options.new_tree))
        if not old or not new:
            sys.exit(f'{source}: nothing to compare, objdump has shown no section')
        found = differences(old, new)
        all_same = all_same and not found
        print(f'{source}: {len(new)} pieces, ' + (f'{len(found)} differ' if found else 'the same machine code'))
        for name in found[:20]:
            print('   ', name)
    return 0 if all_same else 1


if __name__ == '__main__':
    sys.exit(main())
