"""v0.4.7: quest texts in three languages (tools/make_clan_quest_catalog.py). Authored words only (no cartridge)."""
import struct
import sys
import types
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools'))
import make_clan_quest_catalog as c  # noqa: E402

LETTERS = ' abcdefgh!'  # a made-up character list: "a" is code 2
BOOKS = {6: 'JH_questtext', 10: 'JH_freepapermes', 8: 'JH_uwasatext'}


def encode(text):
    return bytes(LETTERS.index(letter) + 1 for letter in text)


def group(lines):
    out, texts, offset = struct.pack('<H', len(lines)), b'', 2 + 10 * len(lines)
    for line in lines:
        out += struct.pack('<IIH', len(line) + 1, offset + len(texts), 0)
        texts += line + b'\0'
    return out + texts


def font():
    """Every letter has one row of its own pixels. The space has none."""
    records = [bytes((4, 0, 0, 0))]
    records += [bytes((8, 0x50, 0, 0)) + struct.pack('<I', 3 | 3 << 2 * n) for n in range(1, len(LETTERS))]
    image, at = struct.pack('<H', len(LETTERS)), 2 + 4 * len(LETTERS)
    for record in records:
        image += struct.pack('<I', at)
        at += len(record)
    widths = struct.pack('<H', len(LETTERS)) + bytes([12] * len(LETTERS))
    return image + b''.join(records), LETTERS.encode('utf-8'), widths


def member(data):
    return types.SimpleNamespace(data=data, empty=not data)


def make(quests, notices=(), rumors=()):
    """The catalogue of a made-up cartridge. quests: {language: [(title, raw text)]}; the others are English."""
    files = dict(zip(c.FONT_FILES, font()))
    archives = {}
    for language in quests:
        names = [member(b'')] * 11
        for number, book in BOOKS.items():
            others = {10: notices, 8: rumors} if language == 0 else {}
            mine = quests[language] if number == 6 else others.get(number, [])
            names[number] = member(group([encode(title) for title, _ in mine]))
            archives['system/rom/%s_%d.pak' % (book, language)] = [member(b'\0\0' + group([text])) for _, text in mine]
        archives['system/rom/JD_message_%d.pak' % language] = names
    pak = types.SimpleNamespace(from_files=lambda index, name: types.SimpleNamespace(members=archives[name]))
    with mock.patch.object(c, 'Pak', pak):
        return c.catalogue(lambda name: files.get(name, name))[0]


def entries(data):
    out, at = [], 8
    for _ in range(struct.unpack_from('<H', data, 6)[0]):
        flags, key, number, title, body = struct.unpack_from('<BQHHH', data, at)
        at += 15
        out.append((flags, key, data[at:at + title], data[at + title:at + title + body], number))
        at += title + body
    assert at == len(data)
    return out


class Catalogue(unittest.TestCase):
    def test_all_three_languages(self):
        data = make({0: [('ab', encode('a b'))], 2: [('cd', encode('c d'))], 3: [('ef', encode('e f'))]})
        found = entries(data)
        self.assertEqual(data[:6], b'IVQC\x04\x00')
        self.assertEqual([entry[2] for entry in found], [encode('ab'), encode('cd'), encode('ef')])
        self.assertEqual([entry[3] for entry in found], [encode('a b'), encode('c d'), encode('e f')])
        self.assertEqual(len({entry[1] for entry in found}), 3)

    def test_same_entry_is_written_once(self):
        data = make({0: [('ab', b''), ('cd', encode('a'))], 2: [('ab', b''), ('ef', encode('b'))], 3: [('ab', b'')]})
        self.assertEqual([entry[2] for entry in entries(data)], [encode('ab'), encode('cd'), encode('ef')])

    def test_numbers_and_kinds(self):
        same_title = [('ab', encode('a')), ('cd', encode('c')), ('ab', encode('b'))]
        found = entries(make({0: same_title, 2: [], 3: []}))
        self.assertEqual([entry[4] for entry in found], [0, 1, 2])
        self.assertEqual(found[0][1], found[2][1])
        found = entries(make({0: [('ab', encode('a'))], 2: [], 3: []}, notices=[('cd', encode('c'))],
                             rumors=[('ef', encode('e'))]))
        self.assertEqual([(entry[0], entry[4]) for entry in found],
                         [(0, 0), (c.PRIMER, 0), (c.PRIMER | c.RUMOR, 0)])

    def test_clan_name(self):
        name = bytes([c.CLAN_NAME])
        body, complete = c.paragraphs(encode('a ') + c.CLAN_NAME_CODE + encode(' b') + b'\xc1')
        self.assertEqual((body, complete), (encode('a ') + name + encode(' b'), True))
        for other in (b'\xca\x02', b'\xcb\x01', b'\xca'):  # any other instruction still ends the text
            self.assertEqual(c.paragraphs(encode('a ') + other + encode('b')), (encode('a'), False))
        body = entries(make({0: [], 2: [], 3: [('ab', c.CLAN_NAME_CODE + encode(' !'))]}))[0][3]
        self.assertEqual(body, name + bytes([c.KEPT_SPACE]) + encode('!'))

    def test_mark_stays_with_its_word(self):
        kept = bytes([c.KEPT_SPACE])
        closing = encode('!')
        self.assertEqual(c.keep_marks(encode('a b ! c'), closing), encode('a b') + kept + encode('! c'))
        self.assertEqual(c.keep_marks(encode('a !'), closing), encode('a') + kept + encode('!'))
        self.assertEqual(c.keep_marks(encode('a !') + b'\0' + encode('b'), closing),
                         encode('a') + kept + encode('!') + b'\0' + encode('b'))
        for unchanged in ('a b! c', 'a !b c', 'a b'):
            self.assertEqual(c.keep_marks(encode(unchanged), closing), encode(unchanged))
        body = entries(make({0: [], 2: [], 3: [('ab', encode('a !'))]}))[0][3]
        self.assertEqual(body, encode('a') + kept + encode('!'))


if __name__ == '__main__':
    unittest.main()
