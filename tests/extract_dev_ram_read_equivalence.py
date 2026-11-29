"""Extract the production mapping and RAM-read prefixes for comparison."""
from pathlib import Path
import sys

source = Path(sys.argv[1]).read_text(encoding='utf-8')
mapping_start = 'static uint8_t* locate_physical('
mapping_stop = '/* Optional developer RAM tools'  # developer RAM tools sit between locate() and view()
view_start = 'static uint8_t* view('
view_stop = 'static int valid_bytes('
read_start = 'static uint32_t read_bus_core(uint32_t a,unsigned n){'
read_stop = '    if(!active && a>=0xffff0000u)dev_fail("BIOS memory unavailable");'
fast_start = '    /* Valid TCM windows and RAM mirrors have 4 KiB-aligned boundaries.'
slow_start = '    uint8_t* bytes[4];unsigned mapped=0;'
for anchor in (mapping_start, mapping_stop, view_start, view_stop, read_start, read_stop, fast_start):
    if source.count(anchor) != 1:
        raise SystemExit('RAM-read extraction anchor changed: ' + anchor)
mapping = source[source.index(mapping_start):source.index(mapping_stop)]
mapping += source[source.index(view_start):source.index(view_stop)]
prefix = source[source.index(read_start):source.index(read_stop)]
start, stop = prefix.index(fast_start), prefix.index(slow_start)
if stop <= start:
    raise SystemExit('RAM-read fast path order changed')
old = (prefix[:start] + prefix[stop:]).replace('read_bus_core(', 'read_old(')
old += '    return 0xdecafbad;\n}\n'
check = '''
#ifndef RAM_READ_BENCHMARK
            ++fast_hits;
            for (unsigned k = 0; k < n; ++k) assert(data + k == view(active, a + k, DEV_DATA_READ));
#endif
'''
needle = '            uint32_t value = 0;'
if prefix.count(needle) != 1:
    raise SystemExit('RAM-read pointer assertion anchor changed')
new = prefix.replace('read_bus_core(', 'read_new(').replace(needle, check + needle)
new += '    return 0xdecafbad;\n}\n'
text = '/* Generated from public runtime only. */\n' + mapping + old + new
output = Path(sys.argv[2])
output.parent.mkdir(parents=True, exist_ok=True)
if not output.exists() or output.read_text(encoding='utf-8') != text:
    output.write_text(text, encoding='utf-8')
