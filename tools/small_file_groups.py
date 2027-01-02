"""Compile the many small files of the generated game code in groups.

Who calls it: tools/build_game_portable.py (Windows Setup).

The translator writes three files for each of its 359 banks, and most of them are tiny. Starting a compiler for each
one and reading the common header costs more than the files themselves: about a minute at the end of Setup on a
laptop. A group is one source that includes its members, so the compiler sees the same text. Names are unique over
all banks, so the files do not disturb each other. Only files with the same compiler options share a group.
"""
from pathlib import Path
import re

GENERATED_SOURCE = re.compile(r'\{package\}/(?:(?:copy|wram|authored|regions)_)?cpu[01]\w*\.c')
SMALL_FILE = 400 * 1000  # bytes; larger files are compiled on their own
GROUP_SIZE = 3 * 1000 * 1000
FILE_OVERHEAD = 2000  # bytes counted for each file, so that the nearly empty ones are spread over the groups too


def fill_groups(jobs, sizes, count):
    """Spread the jobs over `count` groups of about the same size, largest first."""
    groups = [[0, []] for _ in range(count)]
    for job in sorted(jobs, key=lambda job: -sizes[job['src']]):
        group = min(groups, key=lambda group: group[0])
        group[0] += sizes[job['src']] + FILE_OVERHEAD
        group[1].append(job)
    return [members for _, members in groups if members]


def group_job(number, members):
    """One compile step for several files, with the options they share."""
    command = members[0]['argv']
    options = command[:command.index('-o')]
    source = '{build}/groups/small_%04d.c' % number
    out = '{build}/obj/groups/small_%04d.c.obj' % number
    return {'src': source, 'out': out, 'includes': [job['src'] for job in members],
            'argv': [*options, '-iquote', '{package}', '-o', out, '-c', source]}


def group_small_files(plan, size):
    """-> the plan with its small generated files in groups. size(source) tells how large a file of the plan is."""
    sizes, by_options, steps = {}, {}, []
    for job in plan['compile']:
        if not GENERATED_SOURCE.fullmatch(job['src']) or size(job['src']) >= SMALL_FILE:
            steps.append(job)
            continue
        sizes[job['src']] = size(job['src'])
        by_options.setdefault(tuple(job['argv'][:job['argv'].index('-o')]), []).append(job)

    instead = {}  # object of a small file -> the object of its group for the first member, None for the others
    for jobs in by_options.values():
        count = -(-sum(sizes[job['src']] for job in jobs) // GROUP_SIZE)
        for members in fill_groups(jobs, sizes, max(1, count)):
            group = group_job(len(steps), members)
            steps.append(group)
            instead.update({job['out']: None for job in members})
            instead[members[0]['out']] = group['out']

    def linked(objects):
        return [instead.get(name, name) for name in objects if instead.get(name, name)]
    return {**plan, 'compile': steps, 'link': {**plan['link'], 'rsp': linked(plan['link']['rsp'])},
            'archive': [{**library, 'members': linked(library['members'])} for library in plan['archive']]}


def members(job):
    """The files a compile step reads: its source, or the small files of its group."""
    return job.get('includes', [job['src']])


def write_groups(jobs, path):
    """Write the sources that only include the files of their group. path(name) finds a file of the plan."""
    for job in jobs:
        if 'includes' not in job:
            continue
        source = path(job['src'])
        source.parent.mkdir(parents=True, exist_ok=True)
        source.write_text(''.join('#include "%s"\n' % Path(name).name for name in job['includes']), encoding='utf-8')
