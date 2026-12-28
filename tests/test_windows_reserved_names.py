"""No code in runtime/ may use a word that the Windows headers define as a macro.

<windows.h> defines `near` and `far` as nothing, so `int near = 1;` is an error there. Linux compiles it without a
word, and the mistake shows only at the next Windows build. Reads files only: the same on Windows and Linux.
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
SUFFIXES = {'.c', '.cpp', '.h', '.hpp', '.inc'}
RESERVED = re.compile(r'\b(near|far|pascal|cdecl)\b')
COMMENT_OR_TEXT = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"', re.S)


def reserved_words(code):
    """(line, word) for each reserved word outside comments and texts."""
    code = COMMENT_OR_TEXT.sub(lambda match: '\n' * match.group().count('\n'), code)
    return [(code.count('\n', 0, match.start()) + 1, match.group()) for match in RESERVED.finditer(code)]


class WindowsReservedNames(unittest.TestCase):
    def test_runtime(self):
        files = [path for path in sorted((ROOT / 'runtime').rglob('*')) if path.suffix in SUFFIXES]
        self.assertTrue(files)
        found = [f'{path.relative_to(ROOT).as_posix()}:{line}: {word}'
                 for path in files for line, word in reserved_words(path.read_text(encoding='utf-8'))]
        self.assertFalse(found, 'taken by the Windows headers: ' + ', '.join(found))

    def test_reader(self):
        code = '// near\n/* far\nfar */ int near = 1;\nconst char* text = "far \\" near";\nint nearest, is_far;\n'
        self.assertEqual(reserved_words(code), [(3, 'near')])


if __name__ == '__main__':
    unittest.main()
