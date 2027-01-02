"""Puts the results of play_jobs.py together: which missing words are not on the allow list?

usage: list_findings.py OUT-FOLDER [--lettering FILE] [--allowed FILE] [--show-allowed]

Ends with 1 when there is something new or a route was not checked, otherwise with 0. allowed.txt explains the allow
list. An entry holds for its own page only: a word that stays missing on another page too is still listed. --lettering
is a private text file with one letter and its shape in each row, so that headings (pictures in the game) can be
listed as words.
"""
import argparse
import configparser
import gzip
import json
import re
import sys
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from pathlib import Path


@dataclass
class Moment:
    """What the DS screens show from this picture on."""
    picture: int
    lines: list = field(default_factory=list)
    places: dict = field(default_factory=lambda: defaultdict(list))  # line -> (screen, x, y) of each time it is there


@dataclass
class Finding:
    text: str  # the line that the word stands in, or the letters of a heading
    screen: str
    x: int  # its place on that DS screen (256 x 192)
    y: int
    first: int
    last: int
    saved_picture: str


@dataclass
class Allowed:
    name: str
    page: list
    without: re.Pattern
    missing: re.Pattern
    reason: str
    screen: str
    area: tuple
    is_open: bool

    def covers(self, screen, x, y):
        left, top, right, bottom = self.area
        return self.screen in ('', screen) and left <= x <= right and top <= y <= bottom

    def explains(self, finding, moment):
        if not self.missing.fullmatch(finding.text):
            return False
        # A word can move between screens. Use its saved position only when this sample has none.
        places = moment.places.get(finding.text) or [(finding.screen, finding.x, finding.y)]
        if not all(self.covers(*place) for place in places):
            return False
        if self.without and any(self.without.search(line) for line in moment.lines):
            return False
        return all(any(words.search(line) for line in moment.lines) for words in self.page)


def in_one_line(pattern):
    """A long pattern may go on in the next line of the file."""
    return pattern.replace('\n', '')


def read_allowed(path):
    entries = configparser.ConfigParser(interpolation=None, delimiters=('=',), comment_prefixes=('#',), strict=True)
    entries.optionxform = str
    entries.read_string(path.read_text(encoding='utf-8'), str(path))
    allowed = []
    for name in entries.sections():
        entry = entries[name]
        for wanted in ('page', 'missing', 'reason'):
            if not entry.get(wanted, '').strip():
                raise SystemExit(f'{path}: "{name}" has no {wanted}')
        page = [re.compile(words.strip()) for words in in_one_line(entry['page']).split(' & ')]
        area = tuple(int(number) for number in entry.get('area', '0 0 255 191').split())
        without = re.compile(in_one_line(entry['without'])) if 'without' in entry else None
        missing = re.compile(in_one_line(entry['missing']))
        reason = ' '.join(entry['reason'].split())
        allowed.append(Allowed(name, page, without, missing, reason, entry.get('screen', ''), area,
                               entry.getboolean('open', False)))
    return allowed


def read_lettering(path):
    """Shape -> letter."""
    rows = [row.split() for row in path.read_text(encoding='utf-8').splitlines() if row.strip()]
    return {shape: letter for letter, shape in rows}


def heading(key, letters):
    """The word that a row of shapes spells, or nothing when most of them are no known letters (part of a picture)."""
    word = ''.join(letters.get(shape.strip('/'), '?') for shape in key.split('|') if shape)
    return word if word.count('?') * 2 < len(word) else ''


def read_route(path, letters, *, problems=None):
    """The moments of one route and the words that stayed missing."""
    moments, findings, saved = [], [], {}
    errors = Counter()
    with gzip.open(path, 'rt', encoding='utf-8', errors='replace') as lines:
        for line in lines:
            head, _, text = line.rstrip('\n').partition(' | ')
            words = head.split()
            if not words:
                continue
            if words[0] == 'SAMPLE':
                moments.append(Moment(int(words[1])))
            elif words[0] == 'TEXT' and words[1] != 'wide' and moments:
                *place, _, _, _, line_text = line.rstrip('\n').split(' ', 7)[1:]
                moments[-1].lines.append(line_text)
                moments[-1].places[line_text].append((place[0], int(place[1]), int(place[2])))
            elif words[0] == 'HEADING' and moments:
                moments[-1].lines.append(heading(words[2], letters))
            elif words[0] == 'MISSING':
                identity = (words[3], words[6], text)
                if identity in saved:
                    errors['duplicate outstanding MISSING'] += 1
                    saved[identity] = None  # Neither picture can be matched reliably.
                else:
                    saved[identity] = (words[2], int(words[4]), int(words[5]))
            elif words[0] == 'GONE':
                identity = (words[3], words[4], text)
                if identity not in saved:
                    errors['GONE without matching MISSING'] += 1
                    continue
                location = saved.pop(identity)
                if location is None:
                    continue
                picture, x, y = location
                if text.startswith('(lettering'):
                    text = heading(words[4], letters)
                findings.append(Finding(text, words[3], x, y, int(words[1]), int(words[2]), picture))
    if saved:
        errors['MISSING record(s) without GONE'] = len(saved)
    for kind, count in errors.items():
        issue = f'{count} {kind}'
        if problems is None:
            raise ValueError(f'{path.name}: {issue}')
        problems.append(issue)
    return moments, findings


def not_checked(route, moments):
    """Why the result of a route says nothing. Empty when the route was read to its end."""
    if not moments:
        return 'no picture was read'
    about = json.loads(route.read_text()) if route.exists() else {}
    if about.get('last', 0) < about.get('end', 0):
        return f"the game stopped at picture {about['last']} of {about['end']}"
    return ''


def split_by_reason(finding, moments, allowed):
    """For how many pictures each entry of the allow list explains the missing word. None: not explained."""
    pictures = Counter()
    for number, moment in enumerate(moments):
        end = moments[number + 1].picture if number + 1 < len(moments) else finding.last
        length = min(end, finding.last) - max(moment.picture, finding.first)
        if length > 0:
            entry = next((entry.name for entry in allowed if entry.explains(finding, moment)), None)
            pictures[entry] += length
    return pictures


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('out', type=Path)
    parser.add_argument('--lettering', type=Path)
    parser.add_argument('--allowed', type=Path, default=Path(__file__).with_name('allowed.txt'))
    parser.add_argument('--show-allowed', action='store_true')
    parser.add_argument('--min', type=int, default=60, help='fewest pictures that a word must be away')
    arguments = parser.parse_args()
    allowed = read_allowed(arguments.allowed)
    letters = read_lettering(arguments.lettering) if arguments.lettering else {}
    new, explained, unknown, unread = defaultdict(list), Counter(), 0, []
    routes = sorted(arguments.out.glob('*.txt.gz'))
    for path in routes:
        name = path.name[:-len('.txt.gz')]
        problems = []
        moments, findings = read_route(path, letters, problems=problems)
        unread.extend(f'NOT CHECKED  {name}: {issue}' for issue in problems)
        reason = not_checked(arguments.out / f'{name}.json', moments)
        if reason:
            unread.append(f'NOT CHECKED  {name}: {reason}')
        for finding in findings:
            if not finding.text:
                unknown += 1
                continue
            pictures = split_by_reason(finding, moments, allowed)
            unexplained = pictures.pop(None, 0)
            explained.update(pictures.keys())
            if unexplained >= arguments.min:
                new[finding.text].append((unexplained, name, finding))
    print_new(new, arguments.out)
    print(*unread, sep='\n', end='\n' if unread else '')
    print(f'{len(routes)} routes, {len(new)} new words or lines, {sum(explained.values())} explained by the '
          f'allow list, {unknown} pieces of pictures left out')
    for entry in allowed:
        if arguments.show_allowed or (entry.is_open and explained[entry.name]):
            mark = 'STILL OPEN  ' if entry.is_open else ''
            print(f'    {explained[entry.name]:4} times  {mark}{entry.name}: {entry.reason}')
    return 1 if new or unread or not routes else 0


def print_new(new, out):
    """Each text once, at the route where it stayed away longest. Texts that share a saved picture stand together."""
    groups = defaultdict(list)
    for text, found in new.items():
        length, route, finding = max(found, key=lambda entry: entry[0])
        route_count = len({entry[1] for entry in found})
        groups[(route, finding.saved_picture)].append((finding.screen, text, length, route_count))
    for (route, picture), entries in sorted(groups.items()):
        about = out / f'{route}.json'
        language = json.loads(about.read_text())['language'] if about.exists() else ''
        print(f'{route}-{picture}.png  {language}')
        for screen, text, length, routes in sorted(entries):
            print(f'    {screen}  {text[:90]}  ({length} pictures, {routes} route{"s" if routes > 1 else ""})')


if __name__ == '__main__':
    sys.exit(main())
