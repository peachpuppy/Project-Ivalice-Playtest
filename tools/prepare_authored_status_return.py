"""Synthetic25-word IRQ-return fixture and immutable bindings, no private inputs."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

import prepare_authored_cpu_banks as banks
from prepare_authored_status_route import fixture as prefix_fixture
from status_return_profile import derive, package_c, check_status_emission
from reference_source_guard import capture

ROOT = Path(__file__).resolve().parents[1]
ORACLE_SHA = '5222d2e59a08cce389d2d2466dd56df10ee507de6f3134c0693cdc0e5af2a259'


def fixture():
    image, _, blocks = prefix_fixture()
    rows = [{'pc': pc+4*i, 'raw': word} for _, pc, words in blocks for i, word in enumerate(words)]
    rows += [{'pc': 0x500c, 'raw': 0xe2000080}, {'pc': 0x5010, 'raw': 0xe12fff1e}]
    struct.pack_into('<2I', image, 0x400c, 0xe2000080, 0xe12fff1e)
    struct.pack_into('<I', image, 0x3104, 0xe1a05000)  # exact unexecuted caller MOV
    literals = [{'address': 0x1018, 'source_word': 0x24681000}, {'address': 0x200c, 'source_word': 0x3000}]
    stops = {0x1010: 0xe1a00000, 0x3018: 0xe1a00000, 0x4104: 0xe1a05000}
    profile = derive(rows, literals, stops, 0x6000)
    entries = [('instruction_%08x' % r['pc'], r['pc'], 'arm', 4) for r in rows]
    entries.append(('unused_delay', 0x6000, 'thumb', 4))
    return image, entries, profile


def main(source, out):
    raw = (ROOT/'tests/fixtures/status-return-v1/vectors.json').read_bytes()
    if hashlib.sha256(raw).hexdigest() != ORACLE_SHA: raise ValueError('independent return oracle differs')
    sources = capture(ROOT, ('tools/prepare_authored_status_return.py',))
    image, entries, p = fixture(); banks.BASE = 0x1000
    banks.prepare(source, out, (image, entries), Path(__file__))
    manifest = out/'status-return-manifest.json'
    if manifest.exists():
        saved = json.loads(manifest.read_text())
        if saved['sources'] != sources or any(banks.digest(out/n) != h for n, h in saved['files'].items()):
            raise ValueError('fresh authored return output required')
        return
    for cpu in (0, 1): check_status_emission((out/('authored_cpu%d.c'%cpu)).read_text(), 0x5008)
    origin = [[0, pc, 0, 31] for pc in p['pc'][:23]+p['stop']+[0x500c]]+[[1, 0x6000, 1, 31], [1, 0x6002, 1, 31]]
    # The old synthetic route contains500c as a stop and now as an executed site.
    origin = list(dict.fromkeys(tuple(row) for row in origin))
    (out/'status_return_package.c').write_text(package_c(p, origin, 'authored_cpu0_authored_cpu0',
        'authored_cpu0_static', 'authored_cpu1_static', 'authored_status_return_package'))
    (out/'status_return_origin.inc').write_text(',\n'.join('{'+','.join(str(v)+'u' for v in row)+'}' for row in origin)+'\n')
    (out/'status_return_origin.h').write_text('#define STATUS_RETURN_ORIGIN_COUNT %du\n'%len(origin))
    oracle = json.loads(raw)
    rows = ',\n'.join('{%su,%su}' % (r[1], r[2]) for r in oracle['cases'])
    gpr = ','.join('0u' if x == '$final_cpsr' else x+'u' for x in oracle['final_gpr'])
    stack = ','.join(str(x) for x in bytes.fromhex(oracle['stack_reference']['little_endian_hex']))
    (out/'status_return_oracle.inc').write_text('static const uint32_t oracle_cases[32][2]={'+rows+'};\n'+
        'static const uint32_t oracle_registers[16]={'+gpr+'};\nstatic const uint8_t oracle_stack[56]={'+stack+'};\n')
    if capture(ROOT, ('tools/prepare_authored_status_return.py',)) != sources: raise ValueError('authored source drift')
    files = {f.name: banks.digest(f) for f in out.iterdir() if f.is_file()}
    manifest.write_text(json.dumps({'authored_only': True, 'sources': sources, 'files': files,
                                   'oracle_sha256': ORACLE_SHA, 'facts': 25}, indent=2)+'\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True); parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args(); main(args.source.resolve(), args.out.resolve())
