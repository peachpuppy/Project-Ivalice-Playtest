"""The list of words that are missing in 16:9: the allow list hides a known gap on its own page and nowhere else.
Authored words only."""
import contextlib
import gzip
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / 'tools/word_check'))
import list_findings  # noqa: E402
import play_jobs  # noqa: E402

LETTER_A, LETTER_B = '.#./###/#.#', '##./###/##.'

INN = 'SAMPLE {0}\nTEXT top 10 8 1 tall ffffff The Golden Inn\nTEXT top 10 90 1 tall ffffff Rooms 12\n'
MILL = 'SAMPLE {0}\nTEXT top 10 8 1 tall ffffff The Old Mill\nTEXT top 10 90 1 tall ffffff Rooms 12\n'

ALLOWED = """
[Rooms at the inn]
page = Golden (Inn|Hut)
screen = top
missing = Rooms \\d+
reason = They stand behind a button.
"""


def rooms_missing(first, last):
    return (f'MISSING {first + 60} missing-{first + 60} top 10 90 rooms | Rooms 12\n'
            f'GONE {first} {last} top rooms | Rooms 12\n')


class Findings(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.folder = Path(temporary.name)
        self.allowed = self.folder / 'allowed.txt'
        self.allowed.write_text(ALLOWED, encoding='utf-8')

    def run_list(self, words, *more):
        with gzip.open(self.folder / 'route.txt.gz', 'wt', encoding='utf-8') as packed:
            packed.write(words)
        printed = io.StringIO()
        with patch.object(sys, 'argv', ['list_findings.py', str(self.folder), '--allowed', str(self.allowed), *more]):
            with contextlib.redirect_stdout(printed):
                code = list_findings.main()
        return code, printed.getvalue()

    def test_same_key_on_different_screens_and_lines_keeps_its_own_picture(self):
        words = ('MISSING 160 first top 77 0 foes | Find the foes.\n'
                 'MISSING 180 second low 12 40 foes | Find the foes.\n'
                 'MISSING 200 third top 17 60 foes | Magic slows foes.\n'
                 'GONE 100 160 top foes | Find the foes.\n'
                 'GONE 140 240 top foes | Magic slows foes.\n'
                 'GONE 120 260 low foes | Find the foes.\n')
        path = self.folder / 'route.txt.gz'
        with gzip.open(path, 'wt', encoding='utf-8') as packed:
            packed.write(words)
        _, findings = list_findings.read_route(path, {})
        self.assertEqual([(f.saved_picture, f.x, f.y) for f in findings],
                         [('first', 77, 0), ('third', 17, 60), ('second', 12, 40)])

    def test_comparison_plate_keeps_its_picture_when_the_key_is_reused(self):
        self.allowed = REPO / 'tools/word_check/allowed.txt'
        for plate in ('MVP', 'AS'):
            with self.subTest(plate=plate):
                key = plate.lower()
                words = ('SAMPLE 100\nTEXT top 10 20 1 tall ffffff Item Info\n'
                         'TEXT top 10 40 1 tall ffffff Edged Weapons\n'
                         f'TEXT top 100 177 1 tall ffffff {plate}\n'
                         f'MISSING 160 plate top 100 177 {key} | {plate}\n'
                         f'MISSING 180 other low 42 20 {key} | {plate} 12\n'
                         f'GONE 100 200 top {key} | {plate}\n'
                         f'GONE 120 180 low {key} | {plate} 12\n')
                code, printed = self.run_list(words)
                self.assertEqual(code, 1, printed)
                self.assertIn('route-plate.png', printed)
                self.assertIn(f'top  {plate}  (100 pictures, 1 route)', printed)

    def test_an_allowed_word_is_not_listed_on_its_page(self):
        code, printed = self.run_list(INN.format(100) + rooms_missing(100, 400))
        self.assertEqual(code, 0, printed)
        self.assertIn('0 new words or lines, 1 explained', printed)

    def test_the_same_word_is_listed_on_another_page(self):
        code, printed = self.run_list(MILL.format(100) + rooms_missing(100, 400))
        self.assertEqual(code, 1)
        self.assertIn('Rooms 12  (300 pictures, 1 route)', printed)

    def test_a_word_that_stays_missing_on_the_next_page_is_listed_for_that_page(self):
        code, printed = self.run_list(INN.format(100) + MILL.format(300) + rooms_missing(100, 400))
        self.assertEqual(code, 1)
        self.assertIn('Rooms 12  (100 pictures, 1 route)', printed)

    def test_an_entry_holds_only_in_its_area(self):
        self.allowed.write_text(ALLOWED + 'area = 0 0 255 60\n', encoding='utf-8')
        self.assertEqual(self.run_list(INN.format(100) + rooms_missing(100, 400))[0], 1)

    def test_an_entry_does_not_hold_beside_the_words_it_excludes(self):
        self.allowed.write_text(ALLOWED + 'without = Closed\n', encoding='utf-8')
        words = INN.format(100) + rooms_missing(100, 400)
        self.assertEqual(self.run_list(words)[0], 0)
        self.assertEqual(self.run_list(words.replace('The Golden Inn', 'The Golden Inn: Closed'))[0], 1)

    def test_last_position_cannot_hide_an_earlier_gap_on_the_other_screen(self):
        first = INN.format(100).replace('TEXT top 10 90', 'TEXT low 10 90')
        words = first + INN.format(300) + rooms_missing(100, 400)
        code, printed = self.run_list(words)
        self.assertEqual(code, 1)
        self.assertIn('Rooms 12  (200 pictures, 1 route)', printed)

    def test_all_current_positions_must_fit_an_exception(self):
        self.allowed.write_text(ALLOWED + 'area = 0 0 50 120\n', encoding='utf-8')
        other = 'TEXT top 80 90 1 tall ffffff Rooms 12\n'
        code, printed = self.run_list(INN.format(100) + other + rooms_missing(100, 400))
        self.assertEqual(code, 1)
        self.assertIn('Rooms 12  (300 pictures, 1 route)', printed)

    def test_without_current_coordinates_use_the_saved_position(self):
        words = 'SAMPLE 100\nTEXT top 10 8 1 tall ffffff The Golden Inn\n' + rooms_missing(100, 400)
        code, printed = self.run_list(words)
        self.assertEqual(code, 0, printed)

    def test_the_place_at_each_moment_counts_not_only_the_last_one(self):
        rooms = 'TEXT {} 10 90 5 ffffff game Rooms 12\n'
        words = (INN.format(100) + rooms.format('top') + INN.format(380) + rooms.format('low')
                 + rooms_missing(100, 400).replace('top', 'low'))
        code, printed = self.run_list(words)
        self.assertEqual(code, 0, printed)  # only the last 20 pictures are not explained
        self.assertEqual(self.run_list(words.replace(rooms.format('top'), rooms.format('low')))[0], 1)

    def test_a_long_pattern_may_go_on_in_the_next_line(self):
        entry = '[Rooms]\npage = Mill\n    |Golden\nmissing = Tables\n    |Rooms \\d+\nreason = Behind a button.\n'
        self.allowed.write_text(entry, encoding='utf-8')
        code, printed = self.run_list(INN.format(100) + rooms_missing(100, 400))
        self.assertEqual(code, 0, printed)

    def test_an_open_gap_is_named_each_time(self):
        self.allowed.write_text(ALLOWED + 'open = yes\n', encoding='utf-8')
        code, printed = self.run_list(INN.format(100) + rooms_missing(100, 400))
        self.assertEqual(code, 0, printed)
        self.assertIn('STILL OPEN  Rooms at the inn', printed)

    def test_a_heading_is_listed_as_a_word_and_parts_of_pictures_are_not(self):
        letters = self.folder / 'lettering.txt'
        letters.write_text(f'A {LETTER_A}\nB {LETTER_B}\n', encoding='utf-8')
        words = MILL.format(100)
        for key in (f'{LETTER_B}/|{LETTER_A}/|{LETTER_B}/|', '#.#/.#./#.#/|###/###/###/|'):
            words += f'MISSING 160 missing-160 top 10 40 {key} | (lettering, 3 letters)\n'
            words += f'GONE 100 400 top {key} | (lettering, 3 letters)\n'
        code, printed = self.run_list(words, '--lettering', str(letters))
        self.assertEqual(code, 1)
        self.assertIn('top  BAB  (300 pictures, 1 route)', printed)
        self.assertIn('1 new words or lines, 0 explained by the allow list, 1 pieces of pictures left out', printed)

    def test_a_page_can_be_recognised_by_its_heading(self):
        letters = self.folder / 'lettering.txt'
        letters.write_text(f'A {LETTER_A}\nB {LETTER_B}\n', encoding='utf-8')
        self.allowed.write_text(ALLOWED.replace('Golden (Inn|Hut)', 'BAB'), encoding='utf-8')
        words = MILL.format(100) + rooms_missing(100, 400)
        heading = f'HEADING top {LETTER_B}/|{LETTER_A}/|{LETTER_B}/|\n'
        self.assertEqual(self.run_list(words, '--lettering', str(letters))[0], 1)
        words = MILL.format(100) + heading + rooms_missing(100, 400)
        self.assertEqual(self.run_list(words, '--lettering', str(letters))[0], 0)

    def test_questions_and_answer_choices_are_not_the_covered_page(self):
        self.allowed = REPO / 'tools/word_check/allowed.txt'
        for line in ('Proceed?', 'Yes', 'No', 'Quick Save?', 'Send these items to the bazaar',
                     'interrompre la partie', 'interrumpes el juego', 'Oui', 'Non', 'Sí'):
            with self.subTest(line=line):
                # The question itself can supply the page match. A choice needs the question in view.
                words = 'SAMPLE 100\n'
                if line in ('Yes', 'No', 'Oui', 'Non', 'Sí'):
                    words += 'TEXT low 20 60 1 tall ffffff Proceed?\n'
                words += (f'TEXT low 30 85 1 tall ffffff {line}\n'
                          f'MISSING 160 prompt low 30 85 label | {line}\n'
                          f'GONE 100 200 low label | {line}\n')
                code, printed = self.run_list(words)
                self.assertEqual(code, 1, printed)
                self.assertIn(f'low  {line}  (100 pictures, 1 route)', printed)

    def test_hint_is_reported_but_the_covered_description_remains_open(self):
        self.allowed = REPO / 'tools/word_check/allowed.txt'
        words = ('SAMPLE 100\nTEXT low 10 30 1 tall ffffff Press Y to sort items by type.\n'
                 'TEXT low 10 98 1 tall ffffff A blue cloak\n'
                 'MISSING 160 hint low 20 30 sort | Press Y to sort items by type.\n'
                 'MISSING 160 hint low 20 98 blue | A blue cloak\n'
                 'GONE 100 200 low sort | Press Y to sort items by type.\n'
                 'GONE 100 200 low blue | A blue cloak\n')
        code, printed = self.run_list(words)
        self.assertEqual(code, 1, printed)
        self.assertIn('low  Press Y to sort items by type.', printed)
        self.assertIn('STILL OPEN  Hint over the description in the Item List', printed)
        self.assertNotIn('low  A blue cloak', printed)

    def test_only_the_page_below_the_question_is_explained(self):
        self.allowed = REPO / 'tools/word_check/allowed.txt'
        words = INN.format(100) + 'TEXT low 32 78 1 tall ffffff Proceed?\n' + rooms_missing(100, 400)
        code, printed = self.run_list(words)
        self.assertEqual(code, 0, printed)
        self.assertIn('1 explained by the allow list', printed)

    def test_missing_without_gone_is_not_a_clean_route(self):
        (self.folder / 'route.json').write_text(
            '{"language":"English","last":230,"end":200,"missing":1}', encoding='utf-8')
        words = MILL.format(100) + 'MISSING 160 lost top 10 90 rooms | Rooms 12\n'
        code, printed = self.run_list(words)
        self.assertEqual(code, 1, printed)
        self.assertIn('NOT CHECKED  route: 1 MISSING record(s) without GONE', printed)

    def test_duplicate_start_is_not_overwritten_even_on_an_allowed_page(self):
        words = (INN.format(100) + 'MISSING 160 first top 10 90 rooms | Rooms 12\n'
                 'MISSING 170 second top 15 90 rooms | Rooms 12\n'
                 'GONE 100 240 top rooms | Rooms 12\n')
        code, printed = self.run_list(words)
        self.assertEqual(code, 1, printed)
        self.assertIn('NOT CHECKED  route: 1 duplicate outstanding MISSING', printed)
        self.assertIn('0 explained by the allow list', printed)
        with self.assertRaisesRegex(ValueError, 'duplicate outstanding MISSING'):
            list_findings.read_route(self.folder / 'route.txt.gz', {})

    def test_orphan_completion_cannot_be_explained_by_an_allowed_page(self):
        code, printed = self.run_list(INN.format(100) + 'GONE 100 220 top rooms | Rooms 12\n')
        self.assertEqual(code, 1, printed)
        self.assertIn('NOT CHECKED  route: 1 GONE without matching MISSING', printed)
        self.assertIn('0 explained by the allow list', printed)

    def test_unpaired_rows_do_not_hide_other_complete_findings(self):
        words = (MILL.format(100) + rooms_missing(100, 220)
                 + 'GONE 100 220 low rooms | Rooms 12\n')
        code, printed = self.run_list(words)
        self.assertEqual(code, 1, printed)
        self.assertIn('NOT CHECKED  route: 1 GONE without matching MISSING', printed)
        self.assertIn('route-missing-160.png', printed)
        self.assertNotIn('route--.png', printed)

    def test_legacy_key_only_screen_or_line_move_needs_its_own_reader(self):
        # Older watchers kept one event across a move. Current watchers start a new identity.
        for end in ('low rooms | Rooms 12', 'top rooms | Rooms 18', 'low rooms | Rooms 18'):
            with self.subTest(end=end):
                words = (INN.format(100) + 'MISSING 160 old top 10 90 rooms | Rooms 12\n'
                         + f'GONE 100 240 {end}\n')
                code, printed = self.run_list(words)
                self.assertEqual(code, 1, printed)
                self.assertIn('NOT CHECKED  route: 1 GONE without matching MISSING', printed)
                self.assertIn('NOT CHECKED  route: 1 MISSING record(s) without GONE', printed)
                self.assertNotIn('.png', printed)

    def test_same_identity_can_restart_after_its_own_completion(self):
        words = (INN.format(100) + rooms_missing(100, 220) + INN.format(300)
                 + rooms_missing(300, 420))
        code, printed = self.run_list(words)
        self.assertEqual(code, 0, printed)
        self.assertNotIn('NOT CHECKED', printed)
        self.assertIn('2 explained by the allow list', printed)
        _, findings = list_findings.read_route(self.folder / 'route.txt.gz', {})
        self.assertEqual([f.saved_picture for f in findings], ['missing-160', 'missing-360'])

    def test_a_route_that_was_not_read_is_no_success(self):
        code, printed = self.run_list('')
        self.assertEqual(code, 1)
        self.assertIn('NOT CHECKED  route: no picture was read', printed)

    def test_a_route_that_broke_off_is_no_success(self):
        (self.folder / 'route.json').write_text('{"language": "English", "last": 500, "end": 900}', encoding='utf-8')
        code, printed = self.run_list(INN.format(100))
        self.assertEqual(code, 1)
        self.assertIn('NOT CHECKED  route: the game stopped at picture 500 of 900', printed)

    def test_nothing_is_played_without_the_watcher(self):
        command = ['play_jobs.py', '--game', 'game', '--watcher', str(self.folder / 'watcher.so'), '--work', 'work',
                   'jobs.json']
        with patch.object(sys, 'argv', command), self.assertRaisesRegex(SystemExit, 'watcher.so is not there'):
            play_jobs.main()

    def test_an_entry_without_a_reason_is_refused(self):
        self.allowed.write_text('[Rooms]\npage = Inn\nmissing = Rooms\n', encoding='utf-8')
        with self.assertRaisesRegex(SystemExit, 'has no reason'):
            self.run_list(INN.format(100))

    def test_the_list_in_the_repository_can_be_read(self):
        self.assertTrue(list_findings.read_allowed(REPO / 'tools/word_check/allowed.txt'))


class UnitInfoFindings(unittest.TestCase):
    """Use the complete list in order so a broader rule cannot silently take over."""

    def setUp(self):
        self.rules = list_findings.read_allowed(REPO / 'tools/word_check/allowed.txt')

    def reasons(self, word, lines, screen, x, y):
        duration = 100
        finding = list_findings.Finding(word, screen, x, y, 0, duration, 'example')
        moment = list_findings.Moment(0, [*lines, word])
        moment.places[word].append((screen, x, y))
        return set(list_findings.split_by_reason(finding, [moment], self.rules))

    def test_battle_portrait_labels_are_reported(self):
        for word in ('GUEST', 'MARK', 'AUTONOME', 'ALIAD', 'ALIADO'):
            with self.subTest(word=word):
                self.assertEqual(self.reasons(word, ['View Equipment'], 'low', 36, 140), {None})

    def test_unit_info_reports_short_names_and_numbers_with_help_open(self):
        for word in ('Cid', 'Rod', 'Es i e', 'At fi i o', '7', '32'):
            with self.subTest(word=word):
                self.assertEqual(self.reasons(word, ['EQUIPMENT', 'Help'], 'top', 85, 110), {None})

    def test_battle_and_fitting_room_report_missing_plates(self):
        headers = ['EQUIPMENT', 'EXP', 'ABILITIES', 'IT?M']
        comparison = headers + ['Item Info', 'Edged Weapons', 'TOTAL']
        closing = headers + ['in']
        for page in (['EQUIPMENT', 'View Equipment'], comparison, closing, ['Caract', 'Armes']):
            for plate in ('MVP', 'AS'):
                with self.subTest(page=page, plate=plate):
                    self.assertEqual(self.reasons(plate, page, 'top', 100, 177), {None})

    def test_item_list_still_allows_abilities_and_stats_without_values(self):
        ability_rule = 'Abilities of the marked item in the Item List'
        self.assertEqual(self.reasons('First Aid', ['Item Info', 'Edged Weapons'], 'top', 100, 177), {ability_rule})
        self.assertEqual(self.reasons('Es i e', ['Caract'], 'top', 32, 110), {'Names of stats without a value'})


if __name__ == '__main__':
    unittest.main()
