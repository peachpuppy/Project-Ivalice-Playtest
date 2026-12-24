"""Every tests/*_test.c and *_test.cpp must be named in CMakeLists.txt or cmake/*.cmake.

A test file that no list names is never compiled and never run, and nothing says so. Names in a
foreach(x IN ITEMS a b) block are filled in. Reads files only: the same on Windows and Linux.
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent

# Left out on purpose. File name: why.
EXCEPTIONS = {
}

FILE = re.compile(r'tests/([A-Za-z0-9_]+_test\.c(?:pp)?)\b')
BLOCK = re.compile(r'foreach\s*\(\s*(\w+)\s+(?:IN\s+ITEMS\s+)?([^)]*)\)(.*?)endforeach', re.S)


def named(text):
    """The test files that this CMake text names."""
    text = re.sub(r'#[^\n]*', '', text)
    found = set(FILE.findall(text))
    for variable, items, body in BLOCK.findall(text):
        for item in items.split():
            found.update(FILE.findall(body.replace('${' + variable + '}', item)))
    return found


class AllTestsListed(unittest.TestCase):
    def test_every_file_is_named(self):
        lists = [ROOT / 'CMakeLists.txt', *sorted((ROOT / 'cmake').glob('*.cmake'))]
        known = set().union(*(named(p.read_text(encoding='utf-8')) for p in lists))
        files = {p.name for pattern in ('*_test.c', '*_test.cpp') for p in (ROOT / 'tests').glob(pattern)}
        self.assertTrue(files)
        missing = sorted(files - known - set(EXCEPTIONS))
        self.assertFalse(missing, 'in no CMake list, so never run: ' + ', '.join(missing))
        stale = sorted(n for n in EXCEPTIONS if n not in files or n in known)
        self.assertFalse(stale, 'no longer an exception: ' + ', '.join(stale))

    def test_reader(self):
        text = ('add_executable(a tests/one_test.c) # tests/comment_test.c\n'
                'foreach(k IN ITEMS two\n three)\n add_executable(x_${k} tests/x_${k}_test.cpp)\nendforeach()\n')
        self.assertEqual(named(text), {'one_test.c', 'x_two_test.cpp', 'x_three_test.cpp'})


if __name__ == '__main__':
    unittest.main()
