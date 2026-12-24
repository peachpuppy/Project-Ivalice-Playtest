"""v0.4.7: the Spanish and French lines in tools/make_widescreen_assets.py. Authored words only (no cartridge)."""
import re
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools'))
import make_widescreen_assets as w  # noqa: E402

# A made-up character list in the game's form: byte-order mark, space, A-Z, a-z, one accented letter (code 54).
TABLE = b'\xef\xbb\xbf' + (w.HEAD + '\u00e8').encode('utf-8')


def group(lines):
    out, texts, offset = struct.pack('<H', len(lines)), b'', 2 + 10 * len(lines)
    for line in lines:
        out += struct.pack('<IIH', len(line) + 1, offset + len(texts), 0)
        texts += line + b'\0'
    return out + texts


def fake_groups(word, label=b'', plural=b''):
    names = lambda n: [w.encode(word) for _ in range(n)]
    groups = [b''] * 19
    groups[9], groups[17] = names(157), names(77)
    groups[9][156], groups[17][76] = label or w.encode('Nein'), plural or w.encode('Rechtes')
    groups[9], groups[17] = group(groups[9]), group(groups[17])
    groups[14], groups[15], groups[18] = group(names(72)), group(names(65)), group(names(200))
    return groups


ENGLISH = [[w.encode('Word')] * n for n in (72, 65, 83)]


class Languages(unittest.TestCase):
    def test_same_entries_and_labels(self):
        accented = w.encode('R') + bytes([54]) + w.encode('gles')
        laws, grants, lines, labels = w.translated_lists(fake_groups('Wort', plural=accented), TABLE, *ENGLISH)
        self.assertEqual((len(laws), len(grants), len(lines)), (72, 65, 83))
        self.assertEqual(laws[10], w.encode('Wort'))
        self.assertEqual(labels, [b'NEIN', b'R\xc8GLE'])  # capitals, the plural S gone, the accent kept

    def test_unexpected_data_is_left_out(self):
        broken = [fake_groups('Word'),                                  # the English lines again
                  fake_groups('Wort', plural=w.encode('Recht')),        # no plural to take the S from
                  fake_groups('Wort', label=b'\xcb\x11')]               # a control code in a label
        short, empty = fake_groups('Wort'), fake_groups('Wort')
        short[14] = group([w.encode('Wort')] * 71)
        empty[15] = group([w.encode('Wort')] * 64 + [b''])
        for groups in broken + [short, empty]:
            with self.assertRaises(ValueError):
                w.translated_lists(groups, TABLE, *ENGLISH)
            self.assertIsNone(w.optional('test lines', lambda g=groups: w.translated_lists(g, TABLE, *ENGLISH)))

    def test_without_english_effect_lines(self):
        lists = w.translated_lists(fake_groups('Wort'), TABLE, ENGLISH[0], ENGLISH[1], None)
        self.assertEqual(len(lists[2]), 83)

    def test_fixed_words(self):
        size = {number: 1 + max(k for g, k in w.PAGE_WORD_PLACES if g == number) for number, _ in w.PAGE_WORD_PLACES}
        texts = {number: [w.encode('Wort')] * count for number, count in size.items()}
        texts[9][171] = b'\xcb\x46' + w.encode('Weg')       # the button's picture in front
        texts[7][133] = w.encode('M ') + b'\xcb\x4b'        # a coin's picture behind it
        texts[9][28] = w.encode('S') + bytes([54])
        texts[9][29] = w.encode('S') + b'\xc0\x00' + w.encode('S')  # two lines: not a word
        texts[9][30] = w.encode('W' * 40)                     # longer than the viewer's room
        groups = [group(texts.get(number, [])) for number in range(25)]
        words = {struct.unpack('<HH', entry[:4]): entry[4:] for entry in w.fixed_words(groups, TABLE)}
        self.assertEqual(words[9, 171], b'Weg')
        self.assertEqual(words[7, 133], b'M')
        self.assertEqual(words[9, 28], b'S\xe8')
        self.assertEqual(set(w.PAGE_WORD_PLACES) - set(words), {(9, 29), (9, 30)})

    def test_fixed_words_are_the_ones_the_pages_use(self):
        header = (Path(w.HERE).parent / 'runtime' / 'dev_game_words.hpp').read_text(encoding='utf-8')
        table = header.split('constexpr Place places[count]={')[1].split('}};')[0]
        used = {(int(g), int(k)) for g, k in re.findall(r'\{(\d+),(\d+),"', table)} - {(0, 0)}
        self.assertEqual(used, set(w.PAGE_WORD_PLACES))


if __name__ == '__main__':
    unittest.main()
