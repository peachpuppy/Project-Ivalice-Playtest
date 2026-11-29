"""Read-only source/path and emitted-byte checks; no native execution."""
import re
from pathlib import Path
from arm9_memory_probe import private_paths
from probe_arm9_translation import inside,digest

def scoped_digest(path,expected,public_repo,private_root,public=False):
    path=Path(path).resolve();repo=Path(public_repo).resolve()
    if public:
        if not inside(path,repo):raise ValueError('public source escapes repository')
    else:private_paths(private_root,[path])
    actual=digest(path)
    if actual!=expected:raise ValueError('sealed input/source changed')
    return actual

def dispatch_words(text,expected):
    arrays={name:bytes(int(v,16) for v in re.findall(r'0x([0-9a-fA-F]{2})u',data))
        for name,data in re.findall(r'static const uint8_t (\w+)_bytes\[\] = \{(.*?)\};',text,re.S)}
    entries=re.findall(r'static const NdsStaticValidation (\w+) = \{0x([0-9a-fA-F]+)u, (\d+)u,',text)
    if len(entries)!=len(expected) or {int(pc,16) for _,pc,_ in entries}!=set(expected):
        raise ValueError('emitted instruction coverage differs')
    for name,pc,size in entries:
        if int(size)!=4 or arrays.get(name)!=expected[int(pc,16)].to_bytes(4,'little'):
            raise ValueError('emitted instruction bytes differ')
