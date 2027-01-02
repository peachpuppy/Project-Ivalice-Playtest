# SPDX-License-Identifier: GPL-3.0-or-later AND MIT
# The names quoted below belong to recompiler/armv4t/runtime_arm.h of ndsrecomp at
# 54967a4e26bcd6ad46445d51bab3214decc3fd59, Copyright (c) 2026 Matthew Stanley, MIT License (upstream LICENSE-MIT;
# full text in docs/THIRD_PARTY_NOTICES.md). The header is not copied into this repository.
"""Write the header for the game's single instructions into the build folder.

Who calls it: tools/build_game_portable.py (Windows Setup) and cmake/DevBoot.cmake (Linux, developers).

The translator writes one C function for each instruction of the game, over 570,000 of them. They are about two
thirds of all compiling. Every one holds its own copy of the same small helpers: read or write memory, count the
time, look whether to stop. The staged header is the pinned one, except that these helpers are functions which are
called. They do the same work in the same order, and the compiler has about half as much to do.

It is only for those single instructions. The busiest parts of the game, where nearly all instructions run, are
joined into regions (tools/prepare_region_blocks.py); the regions and our own code keep the pinned header.
"""
import argparse
import hashlib
from pathlib import Path
import re

SOURCE = Path('recompiler/armv4t/runtime_arm.h')
STAGED = Path('dev-row-source/runtime_arm.h')
SOURCE_LF_SHA256 = '1e5f48ad22c287bd5b2aa9ba58ce3061400891caed2e5ef5a6f07d7a91e98032'
STAGED_SHA256 = 'cfac037e41aa89dee8408b5345d8b27592105b3804e50e95f2d26202efdeea96'

SHARED_HELPERS = ('bus_read_u32', 'bus_read_u16', 'bus_read_u8', 'bus_write_u32', 'bus_write_u16', 'bus_write_u8',
                  'nds_code_numc', 'runtime_tick', 'runtime_should_yield')
COPIED_INTO_EACH_CALLER = r'(?:NDS_MACHINERY_INLINE|NDS_HOT_INLINE|static inline)'
# A file without a memory access does not use them all; "unused" keeps the compiler quiet about that.
CALLED = 'static __attribute__((noinline, unused))'


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def call_helpers(text):
    """The header's text with the shared helpers as functions that are called."""
    for name in SHARED_HELPERS:
        definition = re.compile(r'^' + COPIED_INTO_EACH_CALLER + r' (\w+ ' + name + r'\()', re.MULTILINE)
        text, found = definition.subn(CALLED + r' \1', text)
        if found != 1:
            raise ValueError('expected one definition of %s in the pinned header, found %d' % (name, found))
    return text


def prepare(upstream, build):
    source = (upstream / SOURCE).read_bytes().replace(b'\r\n', b'\n')
    if sha256(source) != SOURCE_LF_SHA256:
        raise ValueError('pinned runtime header differs')
    staged = call_helpers(source.decode('utf-8')).encode('utf-8')
    if sha256(staged) != STAGED_SHA256:
        raise ValueError('adjusted runtime header differs from its reviewed identity')
    destination = build / STAGED
    if destination.is_symlink():
        raise ValueError('a separate header in the build folder is required')
    if destination.is_file() and destination.read_bytes() == staged:
        return  # an unchanged time stamp lets a later build keep its object files
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = destination.with_suffix('.tmp')
    temporary.write_bytes(staged)
    temporary.replace(destination)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('upstream', type=Path)
    parser.add_argument('build', type=Path)
    arguments = parser.parse_args()
    prepare(arguments.upstream, arguments.build)
