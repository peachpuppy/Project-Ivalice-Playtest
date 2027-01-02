"""Grouping small generated files must compile the same text, with the same options, and link every object once."""
import json
from pathlib import Path
import re
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import build_game_portable  # noqa: E402
import small_file_groups as groups  # noqa: E402


def step(source, *options):
    out = '{build}/obj/' + source.rsplit('/', 1)[-1] + '.obj'
    return {'src': source, 'out': out, 'argv': ['clang', *options, '-o', out, '-c', source]}


def plan_of(steps, library=()):
    linked = [job['out'] for job in steps if job['out'] not in library]
    return {'format': 1, 'compile': steps, 'link': {'argv': [], 'rsp': ['-o', 'game'] + linked},
            'archive': [{'lib': 'a.lib', 'members': list(library)}]}


class Grouping(unittest.TestCase):
    def test_only_small_generated_files_with_equal_options_share_a_group(self):
        large = step('{package}/copy_cpu0_1.c', '-O2')
        own = step('{repo}/runtime/a.c', '-O2')
        main = step('{package}/private_main.c', '-O2')
        small = [step('{package}/copy_cpu0_1_identity.c', '-O2'), step('{package}/copy_cpu0_2_dispatch.c', '-O2')]
        other = step('{package}/copy_cpu1_3.c', '-O1')
        plan = groups.group_small_files(plan_of([large, own, main, *small, other]),
                                        lambda source: groups.SMALL_FILE if source == large['src'] else 10)
        self.assertEqual(plan['compile'][:3], [large, own, main])
        self.assertEqual([sorted(job['includes']) for job in plan['compile'][3:]],
                         [sorted(job['src'] for job in small), [other['src']]])
        self.assertEqual([job['argv'][1] for job in plan['compile'][3:]], ['-O2', '-O1'])
        self.assertEqual(plan['link']['rsp'], ['-o', 'game'] + [job['out'] for job in plan['compile']])

    def test_library_members_are_replaced_too(self):
        small = [step('{package}/copy_cpu0_%d_identity.c' % number) for number in range(3)]
        plan = groups.group_small_files(plan_of(small, [job['out'] for job in small]), lambda source: 10)
        self.assertEqual(plan['archive'][0]['members'], [plan['compile'][0]['out']])

    def test_checked_in_plan_keeps_every_file_and_links_every_object_once(self):
        released = json.loads((ROOT / 'release' / 'build-plan-966.json').read_text(encoding='utf-8'))
        untouched = json.dumps(released)
        plan = groups.group_small_files(
            released, lambda source: 1000 if re.search('_(identity|dispatch)', source) else 10**6)
        self.assertEqual(json.dumps(released), untouched)
        self.assertLess(len(plan['compile']), len(released['compile']) - 600)
        self.assertEqual(sorted(name for job in plan['compile'] for name in groups.members(job)),
                         sorted(job['src'] for job in released['compile']))
        linked = plan['link']['rsp'] + [name for library in plan['archive'] for name in library['members']]
        self.assertEqual([job['out'] for job in plan['compile'] if linked.count(job['out']) != 1], [])
        written = {job['out'] for job in plan['compile']}
        self.assertEqual([name for name in linked if '/obj/' in name and name not in written], [])

    def test_group_source_includes_its_members(self):
        with tempfile.TemporaryDirectory() as folder:
            job = groups.group_job(7, [step('{package}/copy_cpu0_1.c', '-O2'), step('{package}/copy_cpu0_2.c', '-O2')])
            groups.write_groups([step('{repo}/a.c'), job], lambda name: Path(name.replace('{build}', folder)))
            written = [path for path in Path(folder).rglob('*') if path.is_file()]
            self.assertEqual([path.name for path in written], ['small_0007.c'])
            self.assertEqual(written[0].read_text(), '#include "copy_cpu0_1.c"\n#include "copy_cpu0_2.c"\n')


class Effort(unittest.TestCase):
    def test_the_window_source_starts_before_generated_files_of_many_times_its_size(self):
        sizes = {'{repo}/runtime/dev_window_win32.cpp': 125_000, '{package}/copy_cpu0_9.c': 2_000_000}
        jobs = [{'src': name} for name in sizes]
        order = build_game_portable.compile_order(
            jobs, lambda job: build_game_portable.compile_effort(job['src'], sizes[job['src']]), 'nt', 8)
        self.assertEqual(order[0]['src'], '{repo}/runtime/dev_window_win32.cpp')


if __name__ == '__main__':
    unittest.main()
