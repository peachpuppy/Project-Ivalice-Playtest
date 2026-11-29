"""Extract actual public fetch helpers for the authored C test."""
from pathlib import Path
import sys
source=Path(sys.argv[1]).read_text(encoding='utf-8')
begin='static uint8_t* locate_physical('
end='uint32_t dev_boot_peek_ram('
if source.count(begin)!=1 or source.count(end)!=1:raise SystemExit('Fetch helper extraction anchors changed')
start=source.index(begin);stop=source.index(end)
if stop<=start:raise SystemExit('Fetch helper extraction order changed')
block=source[start:stop]
signatures=('static uint8_t* locate_physical(','static uint8_t* locate(','static uint8_t* view(','static int valid_bytes(')
if any(block.count(x)!=1 for x in signatures) or block.count('\nstatic ')!=3:raise SystemExit('Fetch helper structure changed')
output=Path(sys.argv[2]);output.parent.mkdir(parents=True,exist_ok=True)
text='/* Generated from runtime/ivalice_dev_boot.c; do not edit. */\n'+block
if not output.exists() or output.read_text(encoding='utf-8')!=text:output.write_text(text,encoding='utf-8')
