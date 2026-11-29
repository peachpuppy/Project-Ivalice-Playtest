"""Require the exact authored connected matrix; never accept original markers."""
import re
import subprocess
import sys


def validate(output, mode):
    if type(mode) is not int or mode not in (1, 2, 4, 5):
        raise ValueError('known authored mode required')
    lines = output.splitlines()
    if len(lines) != 146:
        raise ValueError('complete connected matrix transcript required')
    wanted = {(c, f, q, x) for c in (0, 1) for f in (0, 1) for q in (1, 2, 4) for x in range(4)}
    seen = set()
    requests = {(0, 1):86, (0, 2):87, (0, 4):89, (1, 1):85, (1, 2):85, (1, 4):85}
    for i in range(48):
        row = lines[3*i:3*i+3]
        key = None
        for j, line in enumerate(row[:2]):
            name = 'CASE' if j else 'OLD_CHECKPOINT'
            full = ' cpu0=128 cpu1=21 io=4' if j else ''
            pattern = r'AUTHORED_EXMEM_'+name+r'_PASS case=([01]) first=([01]) quantum=([124]) fixture=([0-3]) steps=(\d+)'+full+r' history=(\d+) now=(\d+) deadline=(\d+) pending=1'
            match = re.fullmatch(pattern, line)
            if not match: raise ValueError('full parent checkpoint required')
            current = tuple(map(int, match.groups()[:4]))
            if key is not None and current != key: raise ValueError('parent ordering differs')
            key = current
            history = (501 if not j else 505) if mode == 4 else (6 if not j else 10)
            target = (149 if j else 141, history, 1151 if j else 1143, 2026+requests[key[1], key[2]])
            if tuple(map(int, match.groups()[4:])) != target: raise ValueError('parent payload differs')
        if key in seen: raise ValueError('duplicate authored key')
        seen.add(key)
        count, data, events, helpers = (8, 14, 3, 0) if mode == 2 else (32, 16, 7, 2)
        target = 'RECORD_CLEAR_CASE case=%u first=%u quantum=%u fixture=%u retired=%u data=%u events=%u helpers=%u pending=1 mode=%u' % (*key, count, data, events, helpers, mode)
        if row[2] != target: raise ValueError('continuation payload/order differs')
    if seen != wanted or lines[-2] != 'AUTHORED_EXMEM_HANDOFF_PASS cases=48 root_unchanged=1 unknown_not_inputs=1' or lines[-1] != 'AUTHORED_RECORD_CLEAR_PASS cases=48 mode=%u original_execution=0' % mode:
        raise ValueError('exact authored completion required')
    return seen


if __name__ == '__main__':
    if len(sys.argv) != 3: raise SystemExit('authored executable and mode required')
    mode = int(sys.argv[2])
    argument = {1:'--record-clear', 2:'--record-clear-mismatch', 4:'--record-clear-lifetime', 5:'--record-clear-exact'}[mode]
    result = subprocess.run([sys.argv[1], argument], capture_output=True, text=True, timeout=20)
    if result.returncode or result.stderr:
        sys.stderr.write(result.stderr)
        raise SystemExit(result.returncode or 2)
    validate(result.stdout, mode)
    sys.stdout.write(result.stdout)
