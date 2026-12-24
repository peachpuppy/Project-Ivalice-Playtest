"""Extract actual public fetch helpers for the authored C test."""
from pathlib import Path
import sys


def function(source,signature):
    """The one definition that starts with this text at the start of a line, up to its closing brace."""
    if source.count('\n'+signature)!=1:raise SystemExit('Fetch helper not found exactly once: '+signature)
    start=source.index('\n'+signature)+1;depth=0
    for at in range(source.index('{',start),len(source)):
        depth+=(source[at]=='{')-(source[at]=='}')
        if not depth:return source[start:at+1]+'\n'
    raise SystemExit('Fetch helper has no end: '+signature)


# Other code may stand between them; the order in the source is kept because each uses the ones before.
source=Path(sys.argv[1]).read_text(encoding='utf-8')
signatures=('static uint8_t* locate_physical(','static uint8_t* locate(','static uint8_t* view(','static int valid_bytes(')
blocks=[function(source,x) for x in signatures]
places=[source.index(x) for x in blocks]
if places!=sorted(places):raise SystemExit('Fetch helper order changed')
output=Path(sys.argv[2]);output.parent.mkdir(parents=True,exist_ok=True)
text='/* Generated from runtime/ivalice_dev_boot.c; do not edit. */\n'+''.join(blocks)
if not output.exists() or output.read_text(encoding='utf-8')!=text:output.write_text(text,encoding='utf-8')
