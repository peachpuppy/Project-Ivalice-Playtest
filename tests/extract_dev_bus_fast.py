"""Extract the production memory lookup and the memory part of the bus for tests/dev_bus_fast_test.c.

usage: extract_dev_bus_fast.py runtime/ivalice_dev_boot.c OUTPUT.inc

The output contains, verbatim from the runtime: locate_physical/locate, view, the
read_bus/write_bus wrappers (with the fast-path hooks) and read_bus_core/write_bus_core
up to the point where they turn to devices. The device part is replaced by
dev_fail("device ..."). dev_bus_fast.inc is included where the runtime includes it.
Public source only; no game data.
"""
from pathlib import Path
import sys

source = Path(sys.argv[1]).read_text(encoding='utf-8')


def cut(start, stop):
    for anchor in (start, stop):
        if source.count(anchor) != 1:
            raise SystemExit('bus fast-path extraction anchor changed: ' + anchor)
    first, last = source.index(start), source.index(stop)
    if last <= first:
        raise SystemExit('bus fast-path extraction order changed: ' + start)
    return source[first:last]


mapping = cut('static uint8_t* locate_physical(', '/* Optional developer RAM tools')
view = cut('static uint8_t* view(', 'static int valid_bytes(')
wrappers = cut('static uint32_t read_bus(uint32_t a,unsigned n){', 'static uint32_t read_bus_core(uint32_t a,unsigned n){')
read_core = cut('static uint32_t read_bus_core(uint32_t a,unsigned n){',
                '    ivalice_region_lean_v1.ok=0; /* lean region boundary')
write_core = cut('static void write_bus_core(uint32_t a,uint32_t v,unsigned n){',
                 '    /* An otherwise unmapped write inside the ARM7')
include = '#include "dev_bus_fast.inc"\n'
if source.count(include) != 1 or source.index(include) > source.index('static uint32_t read_bus(uint32_t a,unsigned n){'):
    raise SystemExit('dev_bus_fast.inc include moved')
text = ('/* Generated from public runtime source only (tests/extract_dev_bus_fast.py). */\n' + mapping + view +
        'static uint32_t read_bus_core(uint32_t,unsigned);\nstatic void write_bus_core(uint32_t,uint32_t,unsigned);\n' +
        include + wrappers +
        read_core + '    dev_fail("device read");\n}\n' +
        write_core + '    dev_fail("device write");\n}\n')
output = Path(sys.argv[2])
output.parent.mkdir(parents=True, exist_ok=True)
if not output.exists() or output.read_text(encoding='utf-8') != text:
    output.write_text(text, encoding='utf-8')
