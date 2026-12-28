"""How tools/find_unused_functions.py reads the compiler's output and the source. Authored text only: nothing is
compiled, no private file is read."""
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import find_unused_functions as F  # noqa: E402


def function(name, number, line, text_label):
    """A function as clang writes it: it calls draw with a text, and jumps to a numbered label."""
    return f"""{name}:                              # @{name}
.Lfunc_begin{number}:
\t.loc\t3 {line} 0                          # runtime/card.hpp:{line}:0
\tjmp\t.LBB{number}_1
.LBB{number}_1:
\tleaq\t{text_label}(%rip), %rcx
\tcallq\tdraw                     # a note of the compiler
\t.loc\t3 {line + 1} 5
\tretq
                                        # -- End function
"""


def texts(**by_label):
    return ''.join(f'.L.{label}:\n\t.asciz\t"{text}"\n\n' for label, text in by_label.items())


FILES = '\t.file\t3 "C:\\\\kit" "runtime/card.hpp"\n'


class ReadsAssembly(unittest.TestCase):
    def read(self, text):
        return F.read_assembly(text.splitlines(keepends=True))

    def test_place_is_the_first_line_of_the_function(self):
        read = self.read(FILES + function('title', 4, 20, '.L.str') + texts(str='Shop'))
        self.assertEqual(read['title'][1:], ('C:/kit/runtime/card.hpp', 20))

    def test_same_code_with_other_numbers_is_the_same(self):
        before = self.read(FILES + function('title', 4, 20, '.L.str.7') + texts(**{'str.7': 'Shop'}))
        after = self.read(FILES + function('title', 2, 11, '.L.str.3') + texts(**{'str.3': 'Shop'}))
        self.assertEqual(before['title'][0], after['title'][0])
        self.assertEqual(F.compare(F.fingerprints(before), F.fingerprints(after)), ([], [], []))

    def test_another_text_or_call_is_a_change(self):
        before = self.read(function('title', 4, 20, '.L.str') + texts(str='Shop'))
        other_text = self.read(function('title', 4, 20, '.L.str') + texts(str='Pub'))
        other_call = self.read(function('title', 4, 20, '.L.str').replace('draw', 'erase') + texts(str='Shop'))
        for after in (other_text, other_call):
            self.assertEqual(F.compare(F.fingerprints(before), F.fingerprints(after))[2], ['title'])

    def test_variables_and_texts_with_a_note_are_no_functions(self):
        def noted(number):
            label = f'.L.str.{number}'
            variable = 'names:                                  # @names\n\t.quad\t.L.str\n\n'
            text = f'{label}:                               # @.str.{number}\n\t.asciz\t"Shop"\n\n'
            return self.read(function('title', number, 20, label) + variable + text + function('last', 9, 40, label))
        self.assertEqual(sorted(noted(3)), ['last', 'title'])
        self.assertIn('Shop', noted(3)['title'][0])
        self.assertEqual(noted(3), noted(7))

    def test_gone_and_new(self):
        before = self.read(function('title', 1, 20, '.L.str') + function('old', 2, 30, '.L.str') + texts(str='Shop'))
        after = self.read(function('title', 1, 20, '.L.str') + function('young', 2, 30, '.L.str') + texts(str='Shop'))
        self.assertEqual(F.compare(F.fingerprints(before), F.fingerprints(after)), (['old'], ['young'], []))


class ReadsSource(unittest.TestCase):
    card = Path('runtime/card.hpp')

    def test_comments_and_texts_do_not_count(self):
        text = 'int a; // width\n/* width\n   width */ const char* b = "width";\nint width;'
        self.assertEqual(F.without_comments(text).split('\n')[3], 'int width;')
        self.assertEqual(F.count_words({self.card: F.without_comments(text)})['width'], 1)

    def test_constants_nothing_reads(self):
        constants = 'constexpr int left = 3, right = 9;\nconstexpr int rows[2]{4, 5};\n'
        runtime = {self.card: constants + 'int x() { return left; }'}
        tests = {Path('tests/card_test.cpp'): 'CHECK(right == 9);'}
        self.assertEqual(F.unread_constants(runtime, tests),
                         [('card.hpp:1', 'right', 'in tests: 1'), ('card.hpp:2', 'rows', '')])

    def test_functions_nothing_calls(self):
        runtime = {self.card: 'inline void old_title() {}\nconstexpr int half(int x) { return x / 2; }\n',
                   Path('runtime/linux.cpp'): 'void start() { half(4); }'}
        functions = {'old': ('', 'C:/kit/runtime/card.hpp', 1), 'half': ('', 'C:/kit/runtime/card.hpp', 2),
                     'used': ('', 'C:/kit/runtime/card.hpp', 1), 'strange': ('', 'C:/compiler/card.hpp', 1)}
        names = {'old': 'cards::old_title()', 'half': 'cards::half(int)', 'used': 'used()', 'strange': 'strange()'}
        found = F.unused_functions({'used': None}, functions, names, runtime, {}, {'card.hpp'})
        self.assertEqual(found, [
            ('card.hpp:1', 'cards::old_title', ''),
            ('card.hpp:2', 'cards::half', 'may be used while compiling; the name is also in linux.cpp')])

    def test_short_names(self):
        self.assertEqual(F.short_name('viewer_hud::plan(int, int)'), 'plan')
        self.assertEqual(F.short_name('bool numbers::different<15ull>(std::array<int, 15ull> const&)'), 'different')
        self.assertEqual(F.short_name('cards::State::is_open() const'), 'is_open')


if __name__ == '__main__':
    unittest.main()
