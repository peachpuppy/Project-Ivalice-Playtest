"""Fixed synthetic status route. No private input, evaluation or original codegen."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

import prepare_authored_cpu_banks as banks
from native_arm_admission import metadata
from reference_source_guard import capture

BASE = 0x1000
ROOT = Path(__file__).resolve().parents[1]


def branch(pc, target, condition=14, link=False):
    if (target - pc - 8) % 4:
        raise ValueError('aligned authored branch required')
    return condition << 28 | 0x0a000000 | int(link) << 24 | ((target-pc-8)//4 & 0xffffff)


def fixture():
    # Independent public oracle layout; this is NOT the private register mapping.
    blocks = [
        ('caller', 0x1000, [0xe59f1010, 0xe3a00002, 0xe3a02000, branch(0x100c, 0x2000, link=True)]),
        ('veneer', 0x2000, [0xe59fc004, 0xe3a03000, 0xe12fff1c]),
        ('body', 0x3000, [0xe92d41f0, 0xe1a08000, 0xe1a07001, 0xe1a06002,
                           0xe1a05003, branch(0x3014, 0x4000, link=True)]),
        ('nested', 0x4000, [0xe92d43f8, 0xe1a04000, 0xe1a05001, 0xe1a07002,
                             0xe1b06003, branch(0x4014, 0x4100, 0)]),
        ('zero', 0x4100, [branch(0x4100, 0x5000, link=True)]),
        ('status', 0x5000, [0xe10f0000, 0xe3801080, 0xe121f001]),
    ]
    image = bytearray(0x5004)
    entries = []
    for name, pc, words in blocks:
        struct.pack_into('<%dI' % len(words), image, pc-BASE, *words)
        entries.append((name, pc, 'arm', 4*len(words)))
    for pc in (0x1010, 0x3018, 0x4104, 0x500c):
        struct.pack_into('<I', image, pc-BASE, 0xe1a00000)
    struct.pack_into('<I', image, 0x1018-BASE, 0x24681000)
    struct.pack_into('<I', image, 0x200c-BASE, 0x3000)
    # Existing generator requires its one unused authored Thumb service entry.
    struct.pack_into('<2H', image, 0x6000-BASE, 0xdf03, 0x4770)
    entries.append(('unused_delay', 0x6000, 'thumb', 4))
    return image, entries, blocks


def check_emitted_status(text):
    marker = '/* 00005008 '
    if text.count(marker) != 1:
        raise ValueError('one authored MSR body required')
    body = text.split(marker)[1].split('runtime_tick(', 1)[0]
    start = 'uint32_t _msrv_00005008;'
    if body.count(start) != 1:
        raise ValueError('one authored status assignment required')
    expected = '''uint32_t _msrv_00005008;
_msrv_00005008 = g_cpu.R[1];
if ((g_cpu.cpsr & 0x1Fu) != 0x10u && ((g_cpu.cpsr ^ _msrv_00005008) & 0x1Fu) == 0u) {
g_cpu.cpsr = (g_cpu.cpsr & ~0x000000FFu) | (_msrv_00005008 & 0x000000FFu);
} else { runtime_msr_cpsr(_msrv_00005008, 1u); }
g_cpu.R[15] = 0x0000500Cu;'''
    if re.sub(r'\s+', '', body[body.index(start):]) != re.sub(r'\s+', '', expected):
        raise ValueError('unfamiliar authored MSR emission; exact inline mask/guard required')
    return 255


def main(source, out):
    # Check current non-Python input even when generated outputs already exist.
    oracle = ROOT/'tests/fixtures/status-route-v1/vectors.json'
    raw = oracle.read_bytes()
    if hashlib.sha256(raw).hexdigest() != '123d9b7bef73df8ccdb51a924836d4a7e4f35f5b77a0c152a24a2a6ee8669956':
        raise ValueError('independent authored oracle identity differs')
    roots = ('tools/prepare_authored_status_route.py',)
    before = capture(ROOT, roots)
    image, entries, blocks = fixture()
    # The reused generator's original fixed base is rebound only in this authored
    # process; its source/default callers remain unchanged. Bind this recipe.
    banks.BASE = BASE
    banks.prepare(source, out, (image, entries), Path(__file__))
    manifest = out/'status-route-manifest.json'
    if manifest.exists():
        saved = json.loads(manifest.read_text(encoding='utf-8'))
        if saved['sources'] != before or any(banks.digest(out/n) != h for n, h in saved['files'].items()):
            raise ValueError('fresh authored status output required')
        return
    for cpu in (0, 1):
        check_emitted_status((out/('authored_cpu%d.c' % cpu)).read_text())
    kinds = dict(data='DATA', call='CALL', tail='TAIL', branch='BRANCH', load='LOAD',
                 save_block='SAVE_BLOCK', mrs='MRS', msr='MSR')
    records = []
    for _, pc, words in blocks:
        for i, word in enumerate(words):
            m = metadata(word)
            records.append('{0x%xu,0x%08xu,%du,%du,%du,IVNA_%s,%du,0x%xu},' %
                           (pc+4*i, word, m['reads'], m['writes'], m['flags_required'],
                            kinds[m['kind']], m['register_list'], pc))
    (out/'status_route_metadata.inc').write_text('\n'.join(records)+'\n')
    (out/'status_route_emission.h').write_text('#define STATUS_ROUTE_EFFECTIVE_MASK 255u\n')
    data = json.loads(raw)
    cases = ',\n'.join('{%su,%su}' % (row[1], row[2]) for row in data['cases'])
    stack = ','.join(str(b) for b in bytes.fromhex(data['stack']['little_endian_hex']))
    registers = ','.join('0u' if v == '$final_cpsr' else v+'u' for v in data['final_gpr'])
    (out/'status_route_oracle.inc').write_text(
        'static const uint32_t oracle_cases[32][2]={\n'+cases+'\n};\n'+
        'static const uint8_t oracle_stack[56]={'+stack+'};\n'+
        'static const uint32_t oracle_registers[16]={'+registers+'};\n')
    files = {p.name: banks.digest(p) for p in out.iterdir() if p.is_file()}
    if capture(ROOT, roots) != before:
        raise ValueError('authored source closure drift')
    manifest.write_text(json.dumps({'authored_only': True, 'sources': before, 'files': files,
                                   'facts': 23, 'effective_msr_mask': 255,
                                   'fallback_selector': 1, 'fallback_must_be_unreachable': True}, indent=2)+'\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    main(args.source.resolve(), args.out.resolve())
